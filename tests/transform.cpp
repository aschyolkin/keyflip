#include "transform.h"
#include "gesture.h"
#include <QFile>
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
    const auto checkCommand = [&](Command command, const QString &name) {
        check(QString::fromLatin1(commandName(command)), name);
        if (parseCommand(name) != command)
            ++failures;
    };
    checkCommand(Command::Word, "word");
    checkCommand(Command::Selection, "selection");
    checkCommand(Command::LetterCase, "case");
    checkCommand(Command::Translit, "translit");
    // "invert" is only a filter/ZLE operation, never a global shortcut.
    if (parseCommand("invert") || parseCommand("") || parseCommand("Word"))
        ++failures;
    check(t.layout("Ghbdtn? rfr ltkf&").text, "Привет, как дела?");
    check(t.transliterate("Привет, мир! 👋"), "Privet, mir! 👋");
    check(t.transliterate("Privet, mir! 👋"), "Привет, мир! 👋");
    check(t.transliterate("Ёж, Щука, ШЁЛК"), "Yozh, Shchuka, SHYOLK");
    check(t.transliterate("Yozh, Shchuka, SHYOLK"), "Ёж, Щука, ШЁЛК");
    check(t.transliterate("Йога, юла, я, объект"), "Yoga, yula, ya, ob''ekt");
    check(t.transliterate("Moy syn"), "Мой сын");
    check(t.transliterate("J h sch Shch! 42"), "Й х щ Щ! 42");
    check(t.transliterate(""), "");
    check(t.transliterate("42 - 😃"), "42 - 😃");
    if (!Transform::excluded({"Kate"}, "org.kde.kate.desktop") ||
        !Transform::excluded({"/usr/bin/konsole"}, "Konsole") ||
        Transform::excluded({"App"}, "OtherApp") ||
        Transform::excluded({"org.test.App"}, "org.other.App") ||
        Transform::excluded({"kate"}, ""))
        ++failures;
    check(t.layout("Привет, как дела?").text, "Ghbdtn? rfr ltkf&");
    check(t.layout("руддщ\nцщкдв").text, "hello\nworld");
    check(t.layout("~\u0060[];',.").text, "Ёёхъжэбю");
    check(t.layout("Ghbdtn!  ").text, "Привет!  ");
    check(t.layout("ghbdtn руддщ 😀").text, "привет hello 😀");
    check(t.layout("?", Language::RU).text, "&");
    check(t.word("cj,frf", Language::US).text, "собака");
    check(t.word("rke,", Language::US).text, "клуб");
    check(t.word("k.,k.", Language::US).text, "люблю");
    check(t.word("ghbdtn,", Language::US, false).text, "приветб");
    if (QFile::exists("/usr/share/hunspell/ru_RU.dic")) {
        check(t.word("ghbdtn,  ", Language::US).text, "привет,  ");
        check(t.word("ghbdtn...", Language::US).text, "привет...");
        check(t.word("rke,.", Language::US).text, "клуб.");
    }
    Repeat repeat;
    QString word = "ghbdtnб ";
    for (int i = 0; i < 10; ++i) {
        const Change r = repeat.next(t, "a", word, i % 2 ? Language::RU : Language::US, true);
        check(r.text, i % 2 ? "ghbdtnб " : "привет, ");
        repeat.remember("a", word, r);
        word = r.text;
    }
    repeat.remember("a", "ghbdtnб", {"привет,", Language::RU});
    check(repeat.next(t, "b", "привет,", Language::RU, true).text, "ghbdtn?");
    ShiftPair pair;
    using namespace std::chrono_literals;
    const auto at = ShiftPair::Clock::now();
    auto key = [&](int code, bool down, int ms, bool want = false) {
        if (pair.event(code, down, at + ms * 1ms) != want) {
            qCritical() << "Shift event failed at" << ms;
            ++failures;
        }
    };
    key(1,true,0); key(1,false,25); key(2,true,300); key(2,false,400,true);
    key(1,true,500); key(0,true,501); key(1,false,502);
    key(1,true,600); key(1,false,650); key(1,true,980); key(1,false,1001);
    key(1,true,1200); key(1,true,1220); key(1,false,1250);
    key(1,true,1260); key(1,false,1300);
    check(t.lastWord("Ghbdtn rfr ltkf  "), "ltkf  ");
    check(t.lastWord("Ghbdtn\n   "), "");
    check(t.lastWord("   "), "");
    check(t.lastWord("ltkf"), "ltkf");
    check(t.terminalWord("andrey:work/ $ echo Ghbdtn  "), "Ghbdtn  ");
    check(t.terminalWord("user@host:~$ ghbdtn"), "ghbdtn");
    check(t.terminalWord("[user@host ~]# echo привет"), "привет");
    check(t.terminalWord("bash-5.2$ ghbdtn"), "ghbdtn");
    check(t.terminalWord("$ "), "");
    check(t.terminalWord("Password: "), "");
    check(t.terminalWord("[sudo] пароль для user: "), "");
    check(t.terminalWord("test$ Password: abc"), "");
    check(t.terminalWord("test$ TOKEN=abc"), "");
    check(t.terminalWord("test$ ••••"), "");
    check(t.terminalWord("test$ ab***"), "");
    check(t.terminalWord("test$ 123456"), "");
    check(t.terminalWord("wrapped ghbdtn"), "");
    check(t.terminalWord("$ " + QString(65, 'x')), "");
    repeat.remember("term", "ghbdtnб", {"привет,", Language::RU}, Repeat::Scope::Terminal);
    if (!repeat.terminal() || repeat.remainingMs() <= 0 || repeat.remainingMs() > 10000)
        ++failures;
    check(repeat.next(t, "term", "привет,", Language::RU, true).text, "ghbdtnб");
    if (repeat.terminal() || repeat.remainingMs() != 0)
        ++failures;
    check(t.letterCase("пРиВеТ Hi", false), "ПрИвЕт hI");
    check(t.letterCase("пРИВЕТ МИР", true), "Привет мир");
    check(t.letterCase("Привет", true), "привет");
    check(t.letterCase("123", true), "123");
    QString current = "привет мир";
    for (auto next : {"ПРИВЕТ МИР", "Привет мир", "Привет Мир", "привет мир"}) {
        current = t.letterCase(current, true);
        check(current, next);
    }
    // Title case can duplicate uppercase even when sentence case differs.
    current = "я и";
    for (auto next : {"Я И", "Я и", "я и"}) {
        current = t.letterCase(current, true);
        check(current, next);
    }
    check(t.letterCase("A", true), "a");
    check(t.letterCase("A B", false), "a b");
    return failures != 0;
}
