#include "desktop.h"
#include "xedit.h"
#include <QClipboard>
#include <QTimer>
#include <QFile>

#include <KGlobalAccel>
#include <QAction>
#include <QApplication>
#include <QDBusArgument>
#include <QDBusInterface>
#include <QDBusReply>
#include <QThread>
#include <array>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>

namespace {
using Shortcuts = std::array<QKeySequence, 4>;
const char service[] = "org.kde.keyboard";
const char path[] = "/Layouts";
const char interface[] = "org.kde.KeyboardLayouts";

struct Layouts {
    QList<QByteArray> ids;
    int group = -1;
    Language current() const
    {
        const auto id = ids.value(group);
        if (id == "us")
            return Language::US;
        if (id == "ru")
            return Language::RU;
        return Language::Unknown;
    }
};

Layouts layouts(Display *display)
{
    if (display) {
        const Atom rules = XInternAtom(display, "_XKB_RULES_NAMES", True);
        if (!rules)
            return {};
        Atom type;
        int format;
        unsigned long length, remaining;
        unsigned char *data = nullptr;
        const int result = XGetWindowProperty(display, DefaultRootWindow(display), rules, 0,
            1024, False, XA_STRING, &type, &format, &length, &remaining, &data);
        QByteArray names;
        if (result == Success && format == 8 && data)
            names = QByteArray(reinterpret_cast<char *>(data), int(length));
        if (data)
            XFree(data);
        XkbStateRec state{};
        if (XkbGetState(display, XkbUseCoreKbd, &state) == Success)
            return {names.split('\0').value(2).split(','), state.group};
        return {};
    }
    QDBusInterface keyboard(service, path, interface);
    QDBusReply<uint> current = keyboard.call("getLayout");
    const auto reply = keyboard.call("getLayoutsList");
    if (!current.isValid() || reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    const auto array = reply.arguments().first().value<QDBusArgument>();
    if (array.currentSignature() != "a(sss)")
        return {};
    Layouts result;
    result.group = int(current.value());
    array.beginArray();
    while (!array.atEnd()) {
        QString id, name, label;
        array.beginStructure();
        array >> id >> name >> label;
        array.endStructure();
        result.ids.append(id.toLatin1());
    }
    array.endArray();
    return result;
}
}

bool isNativeX11()
{
    // The xcb platform can also run under XWayland.
    return QGuiApplication::platformName() == "xcb" && qEnvironmentVariable("XDG_SESSION_TYPE") != "wayland";
}

struct Desktop::Impl {
    Display *display = isNativeX11() ? XOpenDisplay(nullptr) : nullptr;
    std::array<QAction *, 4> actions{};
    Shortcuts bound{};
    ShiftMonitor selectionWatch;
    QTimer selectionExpiry;
    int primaryPid = -1;
    ~Impl() { if (display) XCloseDisplay(display); }
};

Desktop::Desktop() : d(std::make_unique<Impl>())
{
    if (d->display) {
        d->selectionExpiry.setSingleShot(true);
        connect(&d->selectionExpiry, &QTimer::timeout, this, &Desktop::forgetTerminalSelection);
        d->selectionWatch.moved = [this] { d->primaryPid = -1; };
        // Track ownership only. Read PRIMARY on demand after checking the foreground client.
        connect(QApplication::clipboard(), &QClipboard::selectionChanged, this, [this] {
            forgetTerminalSelection();
            const auto &shortcut = d->bound[static_cast<size_t>(Command::Selection)];
            if (shortcut.isEmpty() || focusedKonsole() <= 0)
                return;
            const int pid = x11PrimaryPid();
            if (pid <= 0 || !QFile::symLinkTarget("/proc/" + QString::number(pid) + "/exe").endsWith("/codex"))
                return;
            // A printable custom shortcut must not invalidate itself.
            d->selectionWatch.cancelOnTyping = shortcut.toString().endsWith("Pause");
            if (d->selectionWatch.enable(true)) {
                d->primaryPid = pid;
                d->selectionExpiry.start(10000);
            }
        });
    }
    const char *texts[] = {"Исправить слово", "Исправить выделение", "Сменить регистр",
                           "Транслитерировать выделение"};
    for (size_t i = 0; i < d->actions.size(); ++i) {
        auto *action = d->actions[i] = new QAction(QString::fromUtf8(texts[i]), this);
        const auto command = static_cast<Command>(i);
        action->setObjectName(commandName(command));
        action->setAutoRepeat(false);
        connect(action, &QAction::triggered, this, [this, command] {
            if (trigger)
                trigger(command);
        });
    }
}
Desktop::~Desktop() = default;

void Desktop::forgetTerminalSelection()
{
    d->primaryPid = -1;
    d->selectionExpiry.stop();
    d->selectionWatch.enable(false);
}

QString Desktop::takeTerminalSelection(int pid)
{
    const bool fresh = d->primaryPid == pid && d->selectionExpiry.isActive();
    forgetTerminalSelection();
    if (!fresh || x11PrimaryPid() != pid)
        return {};
    return QApplication::clipboard()->text(QClipboard::Selection);
}

void Desktop::watchNavigation(bool watch)
{
    if (!d->display)
        return;
    // Discard the pair on navigation even within the same X window.
    navigation.shellNavigation = repeat.terminal();
    navigation.moved = [this] { repeat.clear(); selection = {}; };
    if (!navigation.enable(watch))
        repeat.clear();
}

void Desktop::release()
{
    forgetTerminalSelection();
    for (auto *action : d->actions)
        if (KGlobalAccel::self()->hasShortcut(action))
            KGlobalAccel::self()->removeAllShortcuts(action);
    d->bound = {};
}

QString Desktop::bind(const Options &options)
{
    const Shortcuts next{options.word, options.selection, options.letterCase, options.translit};
    auto *manager = KGlobalAccel::self();
    if (d->bound == next)
        return {};
    auto install = [&](const Shortcuts &keys) -> QString {
        for (size_t i = 0; i < keys.size(); ++i) {
            if (keys[i].isEmpty())
                continue;
            auto *action = d->actions[i];
            if (!manager->setShortcut(action, {keys[i]}, KGlobalAccel::NoAutoloading)
                || !manager->shortcut(action).contains(keys[i]))
                return "Не удалось назначить " + keys[i].toString() + ". Проверьте сочетания клавиш KDE.";
        }
        d->bound = keys;
        return {};
    };
    const auto old = d->bound;
    release();
    QString error = install(next);
    if (!error.isEmpty()) {
        release();
        if (!install(old).isEmpty()) {
            release();
            error += " Не удалось вернуть предыдущие клавиши.";
        }
    }
    return error;
}

QString Desktop::focusedProgram() const
{
    auto *display = d->display;
    if (!display)
        return {};
    Window window{};
    int revert;
    XGetInputFocus(display, &window, &revert);
    XClassHint hint{};
    if (window <= PointerRoot || !XGetClassHint(display, window, &hint))
        return {};
    const auto id = QString::fromLocal8Bit(hint.res_class ? hint.res_class : hint.res_name);
    XFree(hint.res_class);
    XFree(hint.res_name);
    return id;
}

// A Konsole started before AT-SPI activation may have no accessible tree.
// Only accept its focused top-level window. D-Bus verifies the PID and active tab.
int Desktop::focusedKonsole() const
{
    Display *display = d->display;
    if (!display)
        return -1;
    Window window{};
    int revert;
    XGetInputFocus(display, &window, &revert);
    if (window <= PointerRoot)
        return -1;
    XClassHint hint{};
    if (!XGetClassHint(display, window, &hint))
        return -1;
    const QByteArray id = QByteArray(hint.res_class).toLower();
    XFree(hint.res_class);
    XFree(hint.res_name);
    Window parent{};
    if ((id != "konsole" && id != "org.kde.konsole")
        || XGetTransientForHint(display, window, &parent))
        return -1;
    const Atom property = XInternAtom(display, "_NET_WM_PID", True);
    if (!property)
        return -1;
    Atom type;
    int format;
    unsigned long count, remaining;
    unsigned char *data = nullptr;
    const int result = XGetWindowProperty(display, window, property, 0, 1, False, XA_CARDINAL,
                                          &type, &format, &count, &remaining, &data);
    int pid = -1;
    if (result == Success && type == XA_CARDINAL && format == 32 && count == 1 && data)
        pid = static_cast<int>(*reinterpret_cast<unsigned long *>(data));
    XFree(data);
    return pid;
}

Language Desktop::current() const
{
    return layouts(d->display).current();
}

QList<int> Desktop::typingGroups() const
{
    const auto state = layouts(d->display);
    QList<int> groups;
    for (const auto &id : {"us", "ru"}) {
        const int group = state.ids.indexOf(id);
        if (group == state.group && group >= 0)
            groups.prepend(group);
        else if (group >= 0)
            groups.append(group);
    }
    return groups;
}

static bool switchGroup(Display *display, Language target)
{
    if (target == Language::Unknown)
        return false;
    const auto state = layouts(display);
    if (state.current() == target)
        return true;
    const int group = state.ids.indexOf(target == Language::RU ? "ru" : "us");
    if (group < 0)
        return false;
    if (display) {
        // A new global shortcut can grab the keyboard while the ZLE helper
        // switches groups. Retry only an absolute group request, never text.
        auto focus = [display] {
            Window id = None;
            int revert;
            XGetInputFocus(display, &id, &revert);
            return id;
        };
        const auto initial = focus();
        for (int delay : {0, 3, 7, 13, 23, 37}) {
            if (delay) {
                QThread::msleep(delay);
                if (focus() != initial)
                    return false;
                const auto now = layouts(display);
                if (now.current() == target)
                    return true;
                if (now.ids != state.ids || now.group != state.group)
                    return false;
            }
            if (!XkbLockGroup(display, XkbUseCoreKbd, group))
                return false;
            XSync(display, False);
            if (layouts(display).current() == target)
                return true;
        }
        return false;
    }
    QDBusInterface keyboard(service, path, interface);
    keyboard.call("setLayout", uint(group));
    return layouts(display).current() == target;
}

bool Desktop::switchTo(Language target)
{
    return switchGroup(d->display, target);
}

Language filterLayout()
{
    Display *display = qEnvironmentVariable("XDG_SESSION_TYPE") == "wayland" ? nullptr : XOpenDisplay(nullptr);
    const auto language = layouts(display).current();
    if (display)
        XCloseDisplay(display);
    return language;
}

bool switchFilterLayout(Language target)
{
    Display *display = qEnvironmentVariable("XDG_SESSION_TYPE") == "wayland" ? nullptr : XOpenDisplay(nullptr);
    const bool success = switchGroup(display, target);
    if (display)
        XCloseDisplay(display);
    return success;
}
