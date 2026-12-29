#include "gesture.h"
#include <QSocketNotifier>
#include <QTimer>
#include <X11/Xlib.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XInput2.h>

struct ShiftMonitor::Impl {
    Display *display = XOpenDisplay(nullptr);
    std::unique_ptr<QSocketNotifier> poll;
    int opcode = 0;
    int left = 0, right = 0;
    ShiftPair pair;
    bool controlHeld = false;
    Window firstFocus = 0;

    ~Impl() {
        poll.reset();
        if (display)
            XCloseDisplay(display);
    }
    void read(const std::function<void()> &callback, const std::function<void()> &moved,
              const std::function<void()> &clicked, bool shellNavigation, bool cancelOnTyping) {
        while (XPending(display)) {
            XEvent e;
            XNextEvent(display, &e);
            if (e.type != GenericEvent || e.xcookie.extension != opcode ||
                !XGetEventData(display, &e.xcookie))
                continue;
            const auto *event = static_cast<XIRawEvent *>(e.xcookie.data);
            const int type = e.xcookie.evtype;
            const int key = type == XI_RawButtonPress ? 0 : event->detail;
            XFreeEventData(display, &e.xcookie);
            if (type == XI_RawButtonPress && clicked)
                clicked();
            if (key == 0 || (key != left && key != right)) {
                if (moved) {
                    const KeySym sym = key ? XkbKeycodeToKeysym(display, key, 0, 0) : NoSymbol;
                    if (shellNavigation && (sym == XK_Control_L || sym == XK_Control_R))
                        controlHeld = type == XI_RawKeyPress;
                    // Readline also moves the caret with Ctrl+A/E/B/F.
                    const bool readline = shellNavigation && controlHeld &&
                        (sym == XK_a || sym == XK_e || sym == XK_b || sym == XK_f ||
                         sym == XK_u || sym == XK_k || sym == XK_w || sym == XK_c);
                    const bool typed = cancelOnTyping && sym >= XK_space && sym <= XK_asciitilde;
                    if (type != XI_RawKeyRelease && (typed || readline || !key || (sym >= XK_Home && sym <= XK_Begin) ||
                        (sym >= XK_KP_Home && sym <= XK_KP_Delete) ||
                        sym == XK_Tab || sym == XK_Return || sym == XK_BackSpace ||
                        sym == XK_Delete || sym == XK_Escape || sym == XK_KP_Enter))
                        moved();
                }
                pair.clear();
                firstFocus = 0;
                continue;
            }
            if (!callback)
                continue;
            Window focus;
            int revert;
            XGetInputFocus(display, &focus, &revert);
            if (focus != firstFocus)
                pair.clear();
            firstFocus = focus;
            if (pair.event(key, type == XI_RawKeyPress) && focus > PointerRoot) {
                // Check modifiers after release, then leave the X event handler.
                Window root, child;
                int x, y, wx, wy;
                unsigned mask;
                if (XQueryPointer(display, DefaultRootWindow(display), &root, &child,
                                  &x, &y, &wx, &wy, &mask) &&
                    !(mask & (ShiftMask | ControlMask | Mod1Mask | Mod4Mask | Mod5Mask)))
                    QTimer::singleShot(0, poll.get(), [this, focus, callback] {
                        Window current;
                        int mode;
                        XGetInputFocus(display, &current, &mode);
                        if (current == focus && callback)
                            callback();
                    });
            }
        }
    }
};

ShiftMonitor::ShiftMonitor() = default;
ShiftMonitor::~ShiftMonitor() = default;
bool ShiftMonitor::enable(bool active)
{
    if (!active) {
        d.reset();
        return true;
    }
    if (d)
        return true;
    auto p = std::make_unique<Impl>();
    auto *display = p->display;
    int event, error, major = 2, minor = 1;
    if (!display || !XQueryExtension(display, "XInputExtension", &p->opcode, &event, &error)
        || XIQueryVersion(display, &major, &minor) != Success)
        return false;
    p->left = XKeysymToKeycode(display, XK_Shift_L);
    p->right = XKeysymToKeycode(display, XK_Shift_R);
    unsigned char bits[XIMaskLen(XI_LASTEVENT)]{};
    XISetMask(bits, XI_RawKeyPress);
    XISetMask(bits, XI_RawKeyRelease);
    XISetMask(bits, XI_RawButtonPress);
    XIEventMask mask{XIAllMasterDevices, int(sizeof bits), bits};
    if (XISelectEvents(display, DefaultRootWindow(display), &mask, 1) != Success)
        return false;
    XFlush(display);
    p->poll = std::make_unique<QSocketNotifier>(ConnectionNumber(display), QSocketNotifier::Read);
    QObject::connect(p->poll.get(), &QSocketNotifier::activated, p->poll.get(), [this] {
        d->read(tapped, moved, clicked, shellNavigation, cancelOnTyping);
    });
    d = std::move(p);
    return true;
}
