#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <chrono>

enum class Command { Word, Selection, LetterCase, Translit };
inline bool selectionOnly(Command c) { return c == Command::Selection || c == Command::Translit; }
inline Command parseCommand(const QString &action) {
    if (action == "selection") return Command::Selection;
    if (action == "translit") return Command::Translit;
    return action == "case" ? Command::LetterCase : Command::Word;
}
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

private:
    QHash<QChar, QChar> toRu, toUs;
};

// Keep only a confirmed edit. A second conversion is not necessarily its inverse.
class Repeat {
public:
    Change next(const Transform &transform, const QString &context, const QString &input,
                Language hint, bool punctuation);
    void remember(const QString &context, const QString &input, const Change &change);
    void clear() { *this = {}; }
private:
    QString key, before, after;
    Language target = Language::Unknown;
    std::chrono::steady_clock::time_point saved;
};
