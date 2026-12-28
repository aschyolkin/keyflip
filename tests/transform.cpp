#include "transform.h"
#include <QCoreApplication>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Transform t;
    int failures = 0;
    auto check = [&](const QString &actual, const QString &expected) {
        if (actual != expected) {
            qCritical() << actual << "!=" << expected;
            ++failures;
        }
    };
    check(t.layout("Ghbdtn? rfr ltkf&").text, "Привет, как дела?");
    check(t.layout("Привет, как дела?").text, "Ghbdtn? rfr ltkf&");
    check(t.layout("руддщ\nцщкдв").text, "hello\nworld");
    check(t.layout("~\u0060[];',.").text, "Ёёхъжэбю");
    check(t.layout("Ghbdtn!  ").text, "Привет!  ");
    check(t.layout("ghbdtn руддщ 😀").text, "привет hello 😀");
    check(t.layout("?", Language::RU).text, "&");
    check(t.lastWord("Ghbdtn rfr ltkf  "), "ltkf  ");
    check(t.lastWord("Ghbdtn\n   "), "");
    check(t.lastWord("   "), "");
    check(t.lastWord("ltkf"), "ltkf");
    check(t.letterCase("пРиВеТ Hi", false), "ПрИвЕт hI");
    check(t.letterCase("пРИВЕТ МИР", true), "Привет мир");
    check(t.letterCase("Привет", true), "привет");
    check(t.letterCase("123", true), "123");
    QString current = "привет мир";
    for (auto next : {"ПРИВЕТ МИР", "Привет мир", "Привет Мир", "привет мир"}) {
        current = t.letterCase(current, true);
        check(current, next);
    }
    return failures != 0;
}
