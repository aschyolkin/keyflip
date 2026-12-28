#pragma once

#include <QHash>
#include <QString>

enum class Command { Word, Selection, LetterCase };
enum class Language { Unknown, US, RU };

struct Change {
    QString text;
    Language target = Language::Unknown;
};

class Transform {
public:
    Transform();
    Change layout(const QString &input, Language hint = Language::Unknown) const;
    static QString letterCase(const QString &input, bool cycle);
    // Includes horizontal spacing after the word, never crosses a line break.
    static QString lastWord(const QString &prefix);

private:
    QHash<QChar, QChar> toRu, toUs;
};
