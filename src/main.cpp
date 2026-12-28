#include "access.h"
#include "desktop.h"
#include "shell.h"
#include "xedit.h"
#include "transform.h"
#include "ui.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDebug>
#include <QKeySequenceEdit>
#include <QScopedValueRollback>
#include <csignal>

class CodeBridge : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.keyflip.Code")
public:
    std::function<void(Command)> handle;
public Q_SLOTS:
    void Field(const QString &action)
    {
        if (action == "word" || action == "selection" || action == "case")
            handle(action == "word" ? Command::Word :
                   action == "selection" ? Command::Selection : Command::LetterCase);
    }
};

namespace {
QString runCommand(Command command, const Options &options, const Transform &transform,
                   Access &access, Desktop &desktop)
{
    if (auto result = dispatchIntegrated(desktop, command, options))
        return *result;
    // Looking for a missing AT-SPI tree on every press stalls the global
    // shortcut queue. Keep known accessibility focus (especially passwords)
    // but let an identified X11 Konsole use its own active-session API.
    const int konsole = desktop.focusedKonsole();
    const auto status = access.focus(konsole <= 0);
    const int terminal = status == Access::Status::Terminal ? access.terminalPid()
        : status == Access::Status::Unavailable ? konsole : -1;
    if (terminal > 0) {
        const auto focused = [&] {
            return status == Access::Status::Terminal ? access.stillFocused()
                                                      : desktop.focusedKonsole() == terminal;
        };
        if (sendToZsh(terminal, focused, command, options, desktop.current()))
            return {};
        return "В активной вкладке нет обработчика KeyFlip. После подключения keyflip.zsh откройте новую вкладку zsh.";
    }
    switch (status) {
    case Access::Status::Protected:
        return {};
    case Access::Status::Terminal:
        return "Не удалось определить процесс терминала.";
    case Access::Status::ReadOnly:
    case Access::Status::Unavailable:
        if (auto result = xedit(desktop, nullptr, command, transform, options, {},
                                status == Access::Status::ReadOnly))
            return *result;
        return "Не удалось получить редактируемое поле через AT-SPI.";
    case Access::Status::Editable:
        break;
    }
    QString input = access.selected();
    const bool hasSelection = !input.isEmpty();
    if ((command == Command::Selection && !hasSelection) || (command == Command::Word && hasSelection))
        return {};
    if (!access.canReplace()) {
        if (auto result = xedit(desktop, &access, command, transform, options, input))
            return *result;
        return "Для этого поля недоступна безопасная замена текста.";
    }
    if (!hasSelection) {
        constexpr int limit = 4096;
        input = Transform::lastWord(access.before(limit));
        if (input.isEmpty() || input.size() >= limit)
            return {};
    }
    Change change;
    if (command == Command::LetterCase)
        change.text = Transform::letterCase(input, options.cycle);
    else
        change = transform.layout(input, desktop.current());
    if (change.text == input)
        return {};
    if (!hasSelection && !access.selectBefore(input.size()))
        return "Не удалось выделить слово. Проверьте положение курсора.";
    if (!access.replace(change.text, hasSelection && options.reselect))
        return "Не удалось подтвердить замену. Проверьте текст в приложении.";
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
    Access access;
    Transform transform;
    bool enabled = true, busy = false;
    desktop.trigger = [&](Command command) {
        if (!enabled || busy || app.activeWindow())
            return;
        QScopedValueRollback<bool> lock(busy, true);
        auto error = runCommand(command, ui.options(), transform, access, desktop);
        access.forgetText();
        if (!error.isEmpty()) {
            qWarning().noquote() << error;
            ui.notify(error);
        }
    };
    CodeBridge bridge;
    bridge.handle = [&](Command command) {
        if (!enabled || busy || app.activeWindow())
            return;
        QScopedValueRollback<bool> lock(busy, true);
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
    auto bind = [&] {
        const auto error = desktop.bind(ui.options());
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
        else
            desktop.release();
    };
    ui.apply = [&](const Options &next) { return enabled ? desktop.bind(next) : QString(); };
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
