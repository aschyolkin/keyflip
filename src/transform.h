#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <chrono>
#include <optional>

enum class Command { Word, Selection, LetterCase, Translit };
inline bool selectionOnly(Command c) { return c == Command::Selection || c == Command::Translit; }
const char *commandName(Command command);
std::optional<Command> parseCommand(const QString &action);

enum class Language { Unknown, US, RU };

struct Change {
    QString text;
    Language target = Language::Unknown;
};

class Transform {
public:
    Transform();
    Change layout(const QString &input, Language hint = Language::Unknown) const;
    Change word(const QString &input, Language hint, bool punctuation = true) const;
    static QString letterCase(const QString &input, bool cycle);
    static QString transliterate(const QString &input);
    static bool excluded(const QStringList &names, const QString &program);
    // Includes horizontal spacing after the word, never crosses a line break.
    static QString lastWord(const QString &prefix);
    // Only a short visible word after a recognizable shell prompt.
    static QString terminalWord(const QString &prefix);

private:
    QHash<QChar, QChar> toRu, toUs;
};

// Keep only a confirmed edit. A second conversion is not necessarily its inverse.
class Repeat {
public:
    enum class Scope { Normal, Terminal };
    Change next(const Transform &transform, const QString &context, const QString &input,
                Language hint, bool punctuation);
    void remember(const QString &context, const QString &input, const Change &change,
                  Scope scope = Scope::Normal);
    bool terminal() const { return scope == Scope::Terminal; }
    int remainingMs() const;
    bool matchesContext(const QString &context) const { return !key.isEmpty() && context == key; }
    void clear() { *this = {}; }
private:
    QString key, before, after;
    Language target = Language::Unknown;
    Scope scope = Scope::Normal;
    std::chrono::steady_clock::time_point expires;
};
