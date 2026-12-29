#include "transform.h"
#include <QFile>
#include <xkbcommon/xkbcommon.h>
#include <memory>
#include <stdexcept>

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
    const bool match = !key.isEmpty() && context == key && input == after &&
        std::chrono::steady_clock::now() - saved < std::chrono::minutes(1);
    const auto result = match ? Change{before, target == Language::RU ? Language::US : Language::RU}
                              : transform.word(input, hint, punctuation);
    clear();
    return result;
}

void Repeat::remember(const QString &context, const QString &input, const Change &change)
{
    clear();
    if (context.isEmpty() || input.size() > 4096 || change.text == input || change.target == Language::Unknown)
        return;
    key = context;
    before = input;
    after = change.text;
    target = change.target;
    saved = std::chrono::steady_clock::now();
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
    if (input == lower)
        return upper;
    if (input == upper)
        return sentence == upper ? lower : sentence;
    if (input == sentence)
        return title == sentence ? lower : title;
    if (input == title)
        return lower;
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
