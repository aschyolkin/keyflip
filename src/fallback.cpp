#include "fallback.h"
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QGuiApplication>

namespace {
const auto service = QStringLiteral("org.keyflip.Input");
const auto path = QStringLiteral("/Input");
auto request(const QString &method) {
    auto message = QDBusMessage::createMethodCall(service, path, service, method);
    message.setAutoStartService(false);
    return message;
}
}

InputBridge::InputBridge(Desktop &desktop) : desktop(desktop),
    watcher(service, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForRegistration)
{
    connect(&watcher, &QDBusServiceWatcher::serviceRegistered, this, &InputBridge::arm);
    QDBusConnection::sessionBus().connect(service, path, service, "DoubleShift",
                                          this, SLOT(onDoubleShift()));
}

void InputBridge::configure(const Options &options, bool enabled)
{
    tracking = enabled && options.fcitx && options.tracking;
    undoSelection = enabled && options.undoSelection;
    excluded = options.excluded;
    listen = enabled && options.doubleShift && (QGuiApplication::platformName() != "xcb" ||
        qEnvironmentVariable("XDG_SESSION_TYPE") == "wayland");
    arm();
}

void InputBridge::arm()
{
    auto config = request("Configure");
    config << tracking << undoSelection << excluded;
    QDBusConnection::sessionBus().asyncCall(config, 500);
    auto message = request("Listen");
    message << listen;
    QDBusConnection::sessionBus().asyncCall(message, 500);
}

QString InputBridge::program() const
{
    QDBusReply<QString> reply = QDBusConnection::sessionBus().call(request("Program"), QDBus::Block, 180);
    return reply.isValid() ? reply.value() : QString();
}

QString InputBridge::status() const
{
    QDBusReply<int> version = QDBusConnection::sessionBus().call(request("Version"), QDBus::Block, 300);
    if (!version.isValid()) {
        if (version.error().type() == QDBusError::UnknownMethod)
            return QStringLiteral("старая версия модуля, перезапустите Fcitx5");
        return QStringLiteral("модуль не отвечает");
    }
    return version.value() == 4 ? QStringLiteral("модуль подключён") :
        QStringLiteral("версия модуля несовместима");
}

void InputBridge::onDoubleShift()
{
    if (listen && desktop.trigger)
        desktop.trigger(Command::Word);
}

std::optional<QString> InputBridge::edit(Command command, const Options &options)
{
    if (!options.fcitx)
        return std::nullopt;
    auto message = request("Edit");
    message << (command == Command::Word ? QStringLiteral("word") :
                command == Command::Selection ? QStringLiteral("selection") :
                command == Command::Translit ? QStringLiteral("translit") : QStringLiteral("case"))
            << (desktop.current() == Language::RU) << options.punctuation << options.cycle;
    QDBusReply<QString> reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 700);
    if (!reply.isValid()) {
        if (reply.error().type() == QDBusError::ServiceUnknown ||
            reply.error().name() == "org.freedesktop.DBus.Error.NameHasNoOwner")
            return QStringLiteral("Модуль KeyFlip для Fcitx5 не запущен.");
        return QStringLiteral("Нет подтверждения от Fcitx5. Проверьте текст.");
    }
    const auto result = reply.value();
    if (result == "unsafe")
        return QStringLiteral("Не удалось подтвердить выделение целиком. Выделите меньший фрагмент.");
    if (result == "unavailable")
        return QStringLiteral("Fcitx5 не получил текст для безопасной замены.");
    if (options.switchLayout && (result == "ru" || result == "us") &&
        !desktop.switchTo(result == "ru" ? Language::RU : Language::US))
        return QStringLiteral("Проверьте раскладки US и RU в KDE.");
    return QString();
}
