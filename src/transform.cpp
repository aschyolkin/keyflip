#include "transform.h"
#include <QFile>
#include <QRegularExpression>
#include <xkbcommon/xkbcommon.h>
#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>

namespace {
// Stable identifiers shared by KGlobalAccel, the editor, zsh and Fcitx5.
constexpr std::array commandNames{"word", "selection", "case", "translit"};
}

const char *commandName(Command command)
{
    return commandNames.at(static_cast<size_t>(command));
}

std::optional<Command> parseCommand(const QString &action)
{
    for (size_t i = 0; i < commandNames.size(); ++i)
        if (action == commandNames[i])
            return static_cast<Command>(i);
    return std::nullopt;
}

Transform::Transform()
{
    std::unique_ptr<xkb_context, decltype(&xkb_context_unref)> context(
        xkb_context_new(XKB_CONTEXT_NO_FLAGS), xkb_context_unref);
    xkb_rule_names rules{"evdev", "pc105", "us,ru", "", ""};
    std::unique_ptr<xkb_keymap, decltype(&xkb_keymap_unref)> map(
        context ? xkb_keymap_new_from_names(context.get(), &rules, XKB_KEYMAP_COMPILE_NO_FLAGS)
                : nullptr, xkb_keymap_unref);
    if (!map)
        throw std::runtime_error("XKB: us,ru");
    for (auto key = xkb_keymap_min_keycode(map.get()); key <= xkb_keymap_max_keycode(map.get()); ++key) {
        const QByteArray name = xkb_keymap_key_get_name(map.get(), key);
        if (!name.startsWith("A") && name != "TLDE" && name != "BKSL")
            continue;
        if (xkb_keymap_num_layouts_for_key(map.get(), key) < 2)
            continue;
        for (unsigned level : {0u, 1u}) {
            auto symbol = [&](unsigned group) -> QChar {
                const xkb_keysym_t *symbols = nullptr;
                if (xkb_keymap_key_get_syms_by_level(map.get(), key, group, level, &symbols) != 1)
                    return {};
                auto code = xkb_keysym_to_utf32(*symbols);
                return code <= 0xffff ? QChar(ushort(code)) : QChar();
            };
            const auto us = symbol(0), ru = symbol(1);
            if (us.isPrint() && ru.isPrint() && us != ru) {
                toRu.insert(us, ru);
                toUs.insert(ru, us);
            }
        }
    }
    if (toRu.value('g') != QChar(u'п'))
        throw std::runtime_error("XKB: invalid US/RU mapping");
}

Change Transform::layout(const QString &input, Language hint) const
{
    int latin = 0, russian = 0;
    for (const auto c : input) {
        latin += c.isLetter() && toRu.contains(c);
        russian += c.isLetter() && toUs.contains(c);
    }
    const bool fromRu = russian == latin ? hint == Language::RU : russian > latin;
    QString result;
    result.reserve(input.size());
    for (QChar c : input) {
        // Letters identify their own layout. Shared punctuation needs a direction.
        const bool ru = c.isLetter() ? toUs.contains(c) : fromRu;
        result += (ru ? toUs : toRu).value(c, c);
    }
    return {result, fromRu ? Language::US : Language::RU};
}

namespace {
// Only dictionary headwords are evidence. Do not guess missing inflections.
bool knownRussian(const QString &word)
{
    static const QByteArray dictionary = [] {
        for (auto path : {"/usr/share/hunspell/ru_RU.dic", "/usr/share/myspell/dicts/ru_RU.dic"}) {
            QFile file(QString::fromLatin1(path));
            if (file.open(QIODevice::ReadOnly) && file.size() <= 32 * 1024 * 1024)
                return file.readAll();
        }
        return QByteArray{};
    }();
    const auto token = '\n' + word.toLower().toUtf8();
    auto pos = dictionary.indexOf(token);
    while (pos >= 0) {
        const auto end = pos + token.size();
        if (end == dictionary.size() || QByteArray("/\r\n\t ").contains(dictionary.at(end)))
            return true;
        pos = dictionary.indexOf(token, end);
    }
    return false;
}
}

Change Transform::word(const QString &input, Language hint, bool punctuation) const
{
    auto change = layout(input, hint);
    if (!punctuation || change.target != Language::RU || input.size() > 256)
        return change;
    auto end = input.size();
    while (end && input.at(end - 1).isSpace())
        --end;
    auto start = end;
    while (start && (input.at(start - 1) == ',' || input.at(start - 1) == '.'))
        --start;
    if (start < 2 || start == end || end - start > 4)
        return change;
    // A final comma can be either punctuation or the Russian letter б.
    // Keep literal key mapping for unknown tokens (paths, commands, etc.).
    for (auto length = end; length >= start; --length) {
        if (knownRussian(change.text.left(length))) {
            change.text = change.text.left(length) + input.mid(length);
            break;
        }
    }
    return change;
}

Change Repeat::next(const Transform &transform, const QString &context, const QString &input,
                    Language hint, bool punctuation)
{
    const bool match = matchesContext(context) && input == after && remainingMs() > 0;
    const auto result = match ? Change{before, target == Language::RU ? Language::US : Language::RU}
                              : transform.word(input, hint, punctuation);
    clear();
    return result;
}

int Repeat::remainingMs() const
{
    const auto now = std::chrono::steady_clock::now();
    if (expires <= now)
        return 0;
    return int(std::chrono::duration_cast<std::chrono::milliseconds>(expires - now).count());
}

void Repeat::remember(const QString &context, const QString &input, const Change &change, Scope kind)
{
    clear();
    if (context.isEmpty() || input.size() > 4096 || change.text == input || change.target == Language::Unknown)
        return;
    key = context;
    before = input;
    after = change.text;
    target = change.target;
    scope = kind;
    expires = std::chrono::steady_clock::now() +
        (terminal() ? std::chrono::seconds(10) : std::chrono::minutes(1));
}

bool Transform::excluded(const QStringList &names, const QString &program)
{
    const auto normalize = [](QString name) {
        name = name.trimmed().section('/', -1).toLower();
        if (name.endsWith(".desktop"))
            name.chop(8);
        return name;
    };
    const auto id = normalize(program);
    if (id.isEmpty())
        return false;
    for (const auto &entry : names) {
        const auto candidate = normalize(entry);
        if (candidate == id)
            return true;
        // A short WM_CLASS may also be reported as a reverse-DNS desktop ID.
        if ((id.count('.') >= 2 && !candidate.contains('.') && id.section('.', -1) == candidate)
            || (candidate.count('.') >= 2 && !id.contains('.') && candidate.section('.', -1) == id))
            return true;
    }
    return false;
}

QString Transform::transliterate(const QString &input)
{
    // Choose a single direction for the selection, preserving the other script.
    static const QString letters = QStringLiteral("абвгдеёжзийклмнопрстуфхцчшщъыьэюя");
    static const QStringList latin = {
        "a","b","v","g","d","e","yo","zh","z","i","y","k","l","m","n","o","p",
        "r","s","t","u","f","kh","ts","ch","sh","shch","''","y","'","e","yu","ya"
    };
    int balance = 0;
    bool firstRussian = false, started = false;
    for (auto c : input) {
        const bool ru = letters.contains(c.toLower());
        if (!ru && !(c.toLower() >= 'a' && c.toLower() <= 'z'))
            continue;
        if (!started)
            firstRussian = ru;
        started = true;
        balance += ru ? 1 : -1;
    }
    if (!started)
        return input;
    const bool toLatin = balance > 0 || (balance == 0 && firstRussian);
    QString result;
    for (int i = 0; i < input.size();) {
        const auto c = input.at(i);
        if (toLatin) {
            const auto idx = letters.indexOf(c.toLower());
            if (idx < 0) {
                result += c;
            } else {
                auto piece = latin.at(idx);
                if (c.isUpper()) {
                    if ((i + 1 < input.size() && input.at(i + 1).isUpper()) ||
                        (i > 0 && input.at(i - 1).isUpper() &&
                         (i + 1 == input.size() || !input.at(i + 1).isLower())))
                        piece = piece.toUpper();
                    else
                        piece[0] = piece.at(0).toUpper();
                }
                result += piece;
            }
            ++i;
            continue;
        }
        // Longest match first. Apostrophes outside a word are punctuation.
        int consumed = 0;
        QChar replacement;
        for (int n = qMin(4, int(input.size()) - i); n > 0; --n) {
            const auto part = input.mid(i, n).toLower();
            if (part.startsWith('\'') && (i == 0 || !input.at(i - 1).isLetter()))
                continue;
            const auto idx = latin.indexOf(part);
            if (part == "y") {
                const bool afterVowel = i > 0 && QStringLiteral("aeiou").contains(input.at(i - 1).toLower());
                replacement = afterVowel ? QChar(u'й') : QChar(u'ы');
            } else if (part == "j")
                replacement = QChar(u'й');
            else if (part == "h")
                replacement = QChar(u'х');
            else if (part == "sch")
                replacement = QChar(u'щ');
            else if (idx >= 0)
                replacement = letters.at(idx);
            else
                continue;
            consumed = n;
            break;
        }
        if (consumed == 0) {
            result += c;
            ++i;
        } else {
            result += c.isUpper() ? replacement.toUpper() : replacement;
            i += consumed;
        }
    }
    return result;
}

QString Transform::letterCase(const QString &input, bool cycle)
{
    if (!cycle) {
        QString result;
        for (QChar c : input)
            result += c.isUpper() ? c.toLower() : c.toUpper();
        return result;
    }
    const auto lower = input.toLower(), upper = input.toUpper();
    if (lower == upper)
        return input;
    QString sentence = lower, title = lower;
    bool first = true, boundary = true;
    for (int i = 0; i < lower.size(); ++i) {
        const auto c = lower.at(i);
        if (c.isLetter()) {
            if (first)
                sentence[i] = c.toUpper();
            if (boundary)
                title[i] = c.toUpper();
            first = false;
        }
        boundary = !c.isLetterOrNumber() && !c.isMark();
    }
    // Non-adjacent forms can coincide, e.g. title and uppercase for "я и".
    QStringList forms{lower, upper, sentence, title};
    forms.removeDuplicates();
    const auto index = forms.indexOf(input);
    if (index >= 0)
        return forms.at((index + 1) % forms.size());
    // A word typed with an inverted Caps Lock starts in lower case.
    if (input == letterCase(sentence, false))
        return sentence;
    return lower;
}

QString Transform::lastWord(const QString &prefix)
{
    int start = prefix.size();
    while (start && (prefix.at(start - 1) == ' ' || prefix.at(start - 1) == '\t'))
        --start;
    const int end = start;
    while (start && !prefix.at(start - 1).isSpace())
        --start;
    return start == end ? QString() : prefix.mid(start);
}

QString Transform::terminalWord(const QString &prefix)
{
    // Match the prompt on this row only. Never treat a label, a wrapped
    // continuation or the prompt itself as input to erase.
    static const QRegularExpression prompt(QStringLiteral(
        R"(^ *(?:[\w@.:~/+\-]+|\[[^\]\r\n]{1,128}\])? *[$#%❯] +)"));
    static const QRegularExpression sensitive(QStringLiteral(
        R"((?:password|passphrase|passcode|парол|секрет|токен|\b(?:pin|otp|token|secret)\b|\*{2}|[•●]))"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = prompt.match(prefix);
    if (!match.hasMatch() || sensitive.match(prefix).hasMatch())
        return {};
    const auto word = lastWord(prefix.mid(match.capturedEnd()));
    if (word.size() > 64 || !std::any_of(word.cbegin(), word.cend(), [](QChar c) { return c.isLetter(); }))
        return {};
    return word;
}
