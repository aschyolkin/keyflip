#include "access.h"
#include "desktop.h"
#include "shell.h"
#include "xedit.h"
#include "transform.h"
#include "ui.h"
#include "gesture.h"
#include "fallback.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDebug>
#include <QKeySequenceEdit>
#include <QScopedValueRollback>
#include <QTimer>
#include <csignal>

class CodeBridge : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.keyflip.Code")
public:
    std::function<void(Command)> handle;
public Q_SLOTS:
    void Field(const QString &action)
    {
        if (const auto command = parseCommand(action))
            handle(*command);
    }
};

namespace {
QString runCommand(Command command, const Options &options, const Transform &transform,
                   Access &access, Desktop &desktop, InputBridge &bridge)
{
    if (command != Command::Word)
        desktop.repeat.clear();
    if (command != desktop.selection.action || !options.undoSelection)
        desktop.selection = {};
    if (auto result = dispatchIntegrated(desktop, command, options))
        return *result;
    // Looking for a missing AT-SPI tree on every press stalls the global
    // shortcut queue. Keep known accessibility focus (especially passwords)
    // but let an identified X11 Konsole use its own active-session API.
    const int konsole = desktop.focusedKonsole();
    const auto status = access.focus(konsole <= 0);
    if (!options.excluded.isEmpty()) {
        const auto id = desktop.focusedProgram();
        if (Transform::excluded(options.excluded, id) ||
            (status != Access::Status::Unavailable &&
             Transform::excluded(options.excluded, access.program()))) {
            desktop.forget();
            return {};
        }
    }
    int terminal = -1;
    if (status == Access::Status::Terminal)
        terminal = access.terminalPid();
    else if (status == Access::Status::Unavailable)
        terminal = konsole;
    if (terminal > 0) {
        const auto focused = [&] {
            return status == Access::Status::Terminal ? access.stillFocused()
                                                      : desktop.focusedKonsole() == terminal;
        };
        return sendToKonsole(terminal, focused, command, options, transform, access, desktop);
    }
    switch (status) {
    case Access::Status::Protected:
        desktop.forget();
        return {};
    case Access::Status::Terminal:
        return "Не удалось определить процесс терминала.";
    case Access::Status::ReadOnly:
    case Access::Status::Unavailable:
        if (auto result = xedit(desktop, nullptr, command, transform, options, {},
                                status == Access::Status::ReadOnly))
            return *result;
        if (status == Access::Status::Unavailable)
            if (auto result = bridge.edit(command, options))
                return *result;
        return "Не удалось получить редактируемое поле через AT-SPI.";
    case Access::Status::Editable:
        break;
    }
    QString input = access.selected();
    auto &saved = desktop.selection;
    if (input.isEmpty() && selectionOnly(command) && !saved.key.isEmpty()) {
        const auto prefix = access.before(saved.result.size());
        if (access.repeatKey() == saved.key && prefix.endsWith(saved.result)
            && access.selectBefore(saved.result.size()))
            input = saved.result;
        else
            saved = {};
    }
    const bool hasSelection = !input.isEmpty();
    if (command == Command::Word && hasSelection)
        return {};
    if (!access.canReplace()) {
        if (auto result = xedit(desktop, &access, command, transform, options, input))
            return *result;
        if (auto result = bridge.edit(command, options))
            return *result;
        return "Для этого поля недоступна безопасная замена текста.";
    }
    if (!hasSelection && selectionOnly(command))
        return {};
    if (!hasSelection) {
        constexpr int limit = 4096;
        input = Transform::lastWord(access.before(limit));
        if (input.isEmpty() || input.size() >= limit)
            return {};
    }
    const auto key = access.repeatKey();
    Change change;
    const auto selectionLayout = command == Command::Selection ? desktop.current() : Language::Unknown;
    if (selectionOnly(command) && !key.isEmpty() && saved.key == key && saved.result == input)
        change = {saved.original, saved.layout};
    else if (command == Command::Translit)
        change.text = Transform::transliterate(input);
    else if (command == Command::LetterCase)
        change.text = Transform::letterCase(input, options.cycle);
    else if (!hasSelection)
        change = desktop.repeat.next(transform, key, input, desktop.current(), options.punctuation);
    else
        change = transform.layout(input, selectionLayout);
    saved = {};
    if (change.text == input)
        return {};
    if (!hasSelection && !access.selectBefore(input.size()))
        return "Не удалось выделить слово. Проверьте положение курсора.";
    const auto resultKey = access.resultKey(change.text);
    if (!access.replace(change.text, hasSelection && options.reselect))
        return "Не удалось подтвердить замену. Проверьте текст в приложении.";
    if (selectionOnly(command) && options.undoSelection && !resultKey.isEmpty()
        && input.size() <= 4096 && change.text.size() <= 4096) {
        saved = {resultKey, input, change.text, selectionLayout, command};
        desktop.watchNavigation(true);
    }
    if (command == Command::Word)
        desktop.repeat.remember(key, input, change);
    if (options.switchLayout && change.target != Language::Unknown && access.stillFocused()
        && !desktop.switchTo(change.target))
        return "Текст исправлен, но сменить раскладку не удалось. Проверьте US и RU в KDE.";
    return {};
}
}

int main(int argc, char **argv)
{
    if (argc == 3 && QByteArray(argv[1]) == "--layout") {
        QCoreApplication cli(argc, argv);
        const QByteArray id(argv[2]);
        if (id != "us" && id != "ru")
            return 2;
        return switchFilterLayout(id == "ru" ? Language::RU : Language::US) ? 0 : 3;
    }
    std::signal(SIGPIPE, SIG_IGN);
    const QByteArray mode = argc > 1 ? argv[1] : "";
    if (mode == "--code-field" && argc == 3) {
        QCoreApplication cli(argc, argv);
        auto msg = QDBusMessage::createMethodCall("org.keyflip.KeyFlip", "/Code",
                                                   "org.keyflip.Code", "Field");
        msg << cli.arguments().at(2);
        return QDBusConnection::sessionBus().call(msg).type() == QDBusMessage::ReplyMessage ? 0 : 1;
    }
    if (mode == "--filter" || mode == "--editor" || mode == "--terminal") {
        QCoreApplication cli(argc, argv);
        return mode == "--terminal" ? terminalCommand(cli.arguments()) : filterText(cli.arguments());
    }
    QApplication app(argc, argv);
    app.setApplicationName("keyflip");
    app.setApplicationVersion(KEYFLIP_VERSION);
    app.setApplicationDisplayName("KeyFlip");
    app.setDesktopFileName("org.keyflip.KeyFlip");
    const auto service = QStringLiteral("org.keyflip.KeyFlip");
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical("KeyFlip: session D-Bus unavailable");
        return 1;
    }
    if (!bus.registerService(service)) {
        auto msg = QDBusMessage::createMethodCall(service, "/StatusNotifierItem",
                                                 "org.kde.StatusNotifierItem", "ContextMenu");
        msg << 0 << 0;
        return bus.call(msg).type() == QDBusMessage::ReplyMessage ? 0 : 1;
    }
    Ui ui;
    Desktop desktop;
    Access access([&] {
        desktop.forgetTerminalSelection();
        if (desktop.repeat.terminal())
            desktop.repeat.clear();
    });
    Transform transform;
    InputBridge inputBridge(desktop);
    ShiftMonitor shift;
    QTimer watch, expiry;
    const auto needsEditWatch = [&] {
        return !desktop.selection.key.isEmpty() || desktop.repeat.matchesContext(access.repeatKey());
    };
    watch.setSingleShot(true);
    QObject::connect(&watch, &QTimer::timeout, &desktop, [&] {
        if (needsEditWatch())
            access.watchEdit(true);
    });
    expiry.setSingleShot(true);
    expiry.setTimerType(Qt::PreciseTimer);
    QObject::connect(&expiry, &QTimer::timeout, &desktop, [&] {
        desktop.forget();
        access.watchEdit(false);
    });
    const auto startEdit = [&] {
        watch.stop();
        desktop.watchNavigation(false);
        access.watchEdit(false);
        expiry.start(60000);
    };
    bool enabled = true, busy = false;
    shift.tapped = [&] {
        if (ui.options().doubleShift)
            desktop.trigger(Command::Word);
    };
    shift.clicked = [&] {
        if (enabled && ui.options().tracking && ui.options().fcitx)
            inputBridge.configure(ui.options(), true); // Discard the unconfirmed word on a click.
    };
    ui.program = [&] {
        auto name = desktop.focusedProgram();
        if (name.isEmpty() && ui.options().fcitx)
            name = inputBridge.program();
        if (name.isEmpty())
            name = access.program();
        return name;
    };
    auto excluded = [&] {
        if (ui.options().excluded.isEmpty())
            return false;
        const auto program = ui.program();
        if (!program.isEmpty() && !Transform::excluded(ui.options().excluded, program))
            return false;
        desktop.forget();
        if (program.isEmpty())
            ui.notify(QStringLiteral("Не удалось проверить исключения. Программа не определена."));
        return true;
    };
    ui.diagnostics = [&] {
        const auto layout = desktop.current();
        return QStringLiteral("KeyFlip %1  ·  Qt %2  ·  %3\nГорячие клавиши KDE: %4\n"
            "Раскладка: %5\nAT-SPI: %6\nFcitx5: %7\nРезерв Fcitx5 в настройках: %8")
            .arg(QCoreApplication::applicationVersion(), QString::fromLatin1(qVersion()),
                 isNativeX11() ? "X11" : "Wayland", enabled ? "включены" : "пауза",
                 layout == Language::US ? "US" : layout == Language::RU ? "RU" : "не определена",
                 access.available() ? "подключён" : "недоступен", inputBridge.status(),
                 ui.options().fcitx ? "включён" : "выключен");
    };
    desktop.trigger = [&](Command command) {
        if (!enabled || busy || app.activeWindow() || excluded())
            return;
        QScopedValueRollback<bool> lock(busy, true);
        startEdit();
        auto error = runCommand(command, ui.options(), transform, access, desktop, inputBridge);
        desktop.forgetTerminalSelection();
        if (desktop.repeat.terminal()) {
            // An ignored command must not extend the lifetime of a previous word.
            expiry.start(desktop.repeat.remainingMs());
            desktop.watchNavigation(true);
        }
        // Let AT-SPI dispatch our own queued edit before watching for new input.
        if (needsEditWatch())
            watch.start(1);
        access.forgetText();
        if (!error.isEmpty()) {
            qWarning().noquote() << error;
            ui.notify(error);
        }
    };
    CodeBridge bridge;
    bridge.handle = [&](Command command) {
        if (!enabled || busy || app.activeWindow() || excluded())
            return;
        QScopedValueRollback<bool> lock(busy, true);
        if (desktop.repeat.terminal())
            desktop.repeat.clear();
        startEdit();
        const auto status = access.focus(false);
        if (status == Access::Status::Protected || status == Access::Status::Terminal)
            return;
        const auto error = xedit(desktop, nullptr, command, transform, ui.options(), {}, false, true);
        if (error && !error->isEmpty()) {
            qWarning().noquote() << *error;
            ui.notify(*error);
        }
    };
    if (!bus.registerObject("/Code", &bridge, QDBusConnection::ExportAllSlots))
        qWarning("KeyFlip: could not export editor bridge");
    auto configure = [&](const Options &options) {
        desktop.forget();
        access.watchEdit(false);
        const auto error = desktop.bind(options);
        if (!error.isEmpty())
            return error;
        const bool monitor = options.doubleShift || (options.tracking && options.fcitx);
        if (!shift.enable(monitor && isNativeX11())) {
            desktop.bind(ui.options());
            return QStringLiteral("Не удалось подключить XInput2 для двойного Shift или сброса слова при клике.");
        }
        inputBridge.configure(options, true);
        return QString();
    };
    auto bind = [&] {
        const auto error = configure(ui.options());
        if (!error.isEmpty()) {
            qWarning().noquote() << error;
            ui.notify(error);
            ui.showSettings();
        }
    };
    ui.toggle = [&](bool active) {
        enabled = active;
        if (active)
            bind();
        else {
            shift.enable(false);
            desktop.forget();
            access.watchEdit(false);
            inputBridge.configure(ui.options(), false);
            desktop.release();
        }
    };
    ui.apply = [&](const Options &next) { return enabled ? configure(next) : QString(); };
    QObject::connect(&app, &QApplication::focusChanged, &desktop, [&](QWidget *, QWidget *now) {
        if (!enabled)
            return;
        if (now && (qobject_cast<QKeySequenceEdit *>(now) ||
                    qobject_cast<QKeySequenceEdit *>(now->parentWidget())))
            desktop.release();
        else
            bind();
    });
    bind();
    if (app.arguments().contains("--settings"))
        ui.showSettings();
    return app.exec();
}

#include "main.moc"
