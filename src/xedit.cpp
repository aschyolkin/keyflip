#include "xedit.h"
#include "desktop.h"
#include "shell.h"
#include "access.h"

#include <QApplication>
#include <QAbstractNativeEventFilter>
#include <xcb/xcb.h>
#include <QClipboard>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QMimeData>
#include <QPointer>
#include <QThread>
#include <QSet>
#include <xkbcommon/xkbcommon.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/XRes.h>

namespace {

// A field callback is valid only for a recent global shortcut in this window.
struct CodeRequest {
    Window window = 0;
    Command command = Command::Word;
    QElapsedTimer age;
} pending;

class Target {
public:
    Display *display = XOpenDisplay(nullptr);
    Window window = display ? focus() : 0;
    QClipboard *clipboard = QApplication::clipboard();
    unsigned int mask = 0;
    Target()
    {
        auto *connection = xcb_connect(nullptr, nullptr);
        if (!xcb_connection_has_error(connection))
            mask = xcb_get_setup(connection)->resource_id_mask;
        xcb_disconnect(connection);
    }
    // A program can use a separate X connection for clipboard operations.
    // Ask the X server for both PIDs instead of trusting a window property.
    pid_t clientPid(Window id) const
    {
        XResClientIdSpec spec{id, XRES_CLIENT_ID_PID_MASK};
        XResClientIdValue *values = nullptr;
        long count = 0;
        XResQueryClientIds(display, 1, &spec, &count, &values);
        const pid_t pid = count == 1 && values ? XResGetClientPid(values) : -1;
        if (values)
            XResClientIdsDestroy(count, values);
        return pid;
    }

    bool sameClient(Window id) const
    {
        if (!id || !mask || window <= PointerRoot)
            return false;
        if ((id & ~mask) == (window & ~mask))
            return true;
        int major = 0, minor = 0;
        if (!XResQueryVersion(display, &major, &minor) || major < 1 || (major == 1 && minor < 2))
            return false;
        const pid_t pid = clientPid(window);
        return pid > 0 && pid == clientPid(id);
    }

    ~Target() { if (display) XCloseDisplay(display); }

    Window focus() const
    {
        Window id{};
        int revert;
        XGetInputFocus(display, &id, &revert);
        return id;
    }

    bool active() const { return focus() == window && !QApplication::activeWindow(); }

    QByteArray windowClass() const
    {
        XClassHint hint{};
        if (window <= PointerRoot || !XGetClassHint(display, window, &hint))
            return {};
        const QByteArray id = QByteArray(hint.res_class).toLower();
        XFree(hint.res_class);
        XFree(hint.res_name);
        return id;
    }

    bool appletPopup() const
    {
        Atom type;
        int format;
        unsigned long count, remaining;
        unsigned char *data = nullptr;
        const auto property = XInternAtom(display, "_NET_WM_WINDOW_TYPE", False);
        const auto popup = XInternAtom(display, "_KDE_NET_WM_WINDOW_TYPE_APPLET_POPUP", False);
        const bool matches = XGetWindowProperty(display, window, property, 0, 1, False, XA_ATOM,
                                                &type, &format, &count, &remaining, &data) == Success
            && type == XA_ATOM && format == 32 && count == 1 && data
            && *reinterpret_cast<Atom *>(data) == popup;
        XFree(data);
        return matches;
    }

    bool plasmaPopup = false;
    bool verifyPrimary = false;
    bool supported(bool readOnly, bool editable, bool extraX11)
    {
        int event, error, major, minor;
        if (!display || !mask || !XTestQueryExtension(display, &event, &error, &major, &minor))
            return false;
        const auto id = windowClass();
        // Qt Quick can provide a fresh copy without publishing PRIMARY.
        // Limit this exception to Plasma applet popups on X11.
        plasmaPopup = id == "plasmashell" && appletPopup();
        // An editable target confirmed through AT-SPI needs no application rule.
        if (editable)
            return true;
        // Kate's custom editor sometimes appears as a read-only container.
        if (readOnly)
            return id == "kate" || id == "kwrite";
        const static QSet<QByteArray> editors{"kate", "kwrite",
            "google-chrome", "google-chrome-beta", "google-chrome-unstable", "chromium",
            "chromium-browser", "firefox", "firefox-esr", "org.mozilla.firefox", "brave-browser",
            "vivaldi-stable", "microsoft-edge", "opera", "yandex-browser", "yandex-browser-stable",
            "telegramdesktop", "org.telegram.desktop", "libreoffice-writer", "freelens", "test-field"};
        if (plasmaPopup || editors.contains(id) || id.startsWith("jetbrains-"))
            return true;
        if (!extraX11 || id.isEmpty() || id.contains("konsole")
            || id.contains("term") || id.contains("alacritty") || id.contains("kitty")
            || id.contains("ghostty") || id.contains("tilix") || id.contains("yakuake")
            || id.contains("keepass") || id.contains("bitwarden") || id.contains("1password"))
            return false;
        verifyPrimary = true;
        return true;
    }

    template<class Predicate>
    bool until(Predicate condition, int timeout = 450) const
    {
        QElapsedTimer elapsed;
        elapsed.start();
        while (active()) {
            if (condition())
                return true;
            if (elapsed.elapsed() > timeout)
                break;
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 5);
            QThread::msleep(2);
        }
        return false;
    }

    QString primary() const
    {
        const auto owner = XGetSelectionOwner(display, XA_PRIMARY);
        if (!sameClient(owner))
            return {};
        const auto text = clipboard->text(QClipboard::Selection);
        return active() && XGetSelectionOwner(display, XA_PRIMARY) == owner ? text : QString();
    }

    // A browser can retain PRIMARY after deselection. Only trust a fresh
    // response to our own selection gesture from the focused X11 client.
    QString extendPrimary(KeySym key) const
    {
        bool changed = false;
        QObject scope;
        QObject::connect(clipboard, &QClipboard::selectionChanged, &scope, [&] { changed = true; });
        if (!press(key, XK_Shift_L) || !until([&] { return changed; }, 250))
            return {};
        return primary();
    }

    bool released() const
    {
        char keys[32]{};
        XQueryKeymap(display, keys);
        for (auto byte : keys)
            if (byte)
                return false;
        return true;
    }

    bool press(KeySym key, KeySym modifier = 0, int count = 1) const
    {
        const auto code = XKeysymToKeycode(display, key);
        const auto mod = modifier ? XKeysymToKeycode(display, modifier) : 0;
        if (!code || (modifier && !mod) || !active() || !released())
            return false;
        if (mod)
            XTestFakeKeyEvent(display, mod, True, 0);
        bool complete = true;
        for (int i = 0; i < count; ++i) {
            // Some editors coalesce identical key events in one X timestamp.
            if (i && !active()) {
                complete = false;
                break;
            }
            XTestFakeKeyEvent(display, code, True, i ? 3 : 0);
            XTestFakeKeyEvent(display, code, False, 0);
        }
        if (mod)
            XTestFakeKeyEvent(display, mod, False, 0);
        XFlush(display);
        return complete;
    }
};

// Do not retry after emitting any keys. Only unsupported strings, detected
// before typing, can use the regular paste path in a known editor.
enum class Typing { Unsupported, Interrupted, Complete };

Typing typeSelection(Target &t, const QString &replacement, const QList<int> &groups)
{
    if (replacement.isEmpty() || replacement.size() > 256)
        return Typing::Unsupported;
    XkbStateRec state{};
    if (XkbGetState(t.display, XkbUseCoreKbd, &state) != Success ||
        state.group != state.locked_group || state.mods & (ControlMask | Mod1Mask | Mod4Mask))
        return Typing::Interrupted;
    int first, last;
    XDisplayKeycodes(t.display, &first, &last);
    struct Stroke { int code; bool shift; unsigned group; };
    QHash<QChar, Stroke> keys;
    const auto shift = XKeysymToKeycode(t.display, XK_Shift_L);
    if (!shift)
        return Typing::Interrupted;
    // Resolve the complete string before changing any text. Prefer the
    // current group for shared symbols, accounting for locked Caps Lock.
    for (unsigned group : groups) {
        for (int code = first; code <= last; ++code) {
            for (bool shifted : {false, true}) {
                unsigned consumed = 0;
                KeySym symbol = 0;
                const auto mods = state.mods | (shifted ? ShiftMask : 0);
                if (!XkbLookupKeySym(t.display, code, XkbBuildCoreState(mods, group), &consumed, &symbol)
                    || IsKeypadKey(symbol))
                    continue;
                const auto value = xkb_keysym_to_utf32(symbol);
                if (!value || value > 0xffff)
                    continue;
                const QChar ch{ushort(value)};
                if (ch.isPrint() && !keys.contains(ch))
                    keys.insert(ch, Stroke{code, shifted, group});
            }
        }
    }
    for (auto ch : replacement)
        if (!keys.contains(ch))
            return Typing::Unsupported;
    unsigned current = state.group;
    bool ok = true;
    for (auto ch : replacement) {
        const auto stroke = keys.value(ch);
        if (!t.active() || !t.released()) {
            ok = false;
            break;
        }
        if (current != stroke.group) {
            current = stroke.group;
            XkbLockGroup(t.display, XkbUseCoreKbd, current);
            XkbStateRec check{};
            if (XkbGetState(t.display, XkbUseCoreKbd, &check) != Success || check.group != current) {
                ok = false;
                break;
            }
        }
        if (stroke.shift)
            XTestFakeKeyEvent(t.display, shift, True, 0);
        XTestFakeKeyEvent(t.display, stroke.code, True, 0);
        XTestFakeKeyEvent(t.display, stroke.code, False, 0);
        if (stroke.shift)
            XTestFakeKeyEvent(t.display, shift, False, 0);
    }
    if (current != state.group)
        XkbLockGroup(t.display, XkbUseCoreKbd, state.group);
    XSync(t.display, False);
    return ok ? Typing::Complete : Typing::Interrupted;
}

// A clipboard manager can fetch our data before the editor does. Wait for
// a text request from the focused X client before restoring the old clipboard.
class Transfer : public QAbstractNativeEventFilter {
public:
    explicit Transfer(Target &target) : t(target)
    {
        clipboard = XInternAtom(t.display, "CLIPBOARD", False);
        for (auto *type : {"UTF8_STRING", "STRING", "TEXT", "COMPOUND_TEXT",
                           "text/plain", "text/plain;charset=utf-8"})
            formats.insert(XInternAtom(t.display, type, False));
        qApp->installNativeEventFilter(this);
    }
    ~Transfer() override { qApp->removeNativeEventFilter(this); }
    bool transferred = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    bool nativeEventFilter(const QByteArray &type, void *event, qintptr *) override
#else
    bool nativeEventFilter(const QByteArray &type, void *event, long *) override
#endif
    {
        if (type == "xcb_generic_event_t") {
            const auto *request = static_cast<xcb_selection_request_event_t *>(event);
            if ((request->response_type & 0x7f) == XCB_SELECTION_REQUEST &&
                request->selection == clipboard && formats.contains(request->target)
                && t.sameClient(request->requestor))
                transferred = true;
        }
        return false;
    }
private:
    Target &t;
    Atom clipboard;
    QSet<Atom> formats;
};

class ClipboardBackup {
public:
    explicit ClipboardBackup(Target &target) : t(target) {}
    bool save()
    {
        const auto *mime = t.clipboard->mimeData();
        if (!mime)
            return true;
        // Save ordinary text and its web/RTF representations together.
        // Leave files, password-manager formats and unknown binary data alone.
        constexpr int limit = 4 * 1024 * 1024;
        int remaining = limit;
        for (const auto &format : mime->formats()) {
            if (format == "text/html" || format == "text/rtf" || format == "application/rtf"
                || format == "text/richtext" || format == "application/x-kde-onlyReplaceEmpty"
                || format == "chromium/x-internal-source-rfh-token" || format == "chromium/x-source-url"
                || (mime->hasText() && (format == "chromium/x-web-custom-data"
                    || format == "vscode-editor-data" || format == "application/vnd.code.copyMetadata"))
                || (mime->hasText() && format.startsWith("application/x-openoffice-"))) {
                const auto data = mime->data(format);
                if (data.size() > remaining)
                    return false;
                remaining -= data.size();
                saved->setData(format, data);
            } else if (!format.startsWith("text/plain") && format != "UTF8_STRING" && format != "UTF-8"
                       && format != "STRING" && format != "TEXT" && format != "COMPOUND_TEXT"
                       && format != "TARGETS" && format != "MULTIPLE" && format != "TIMESTAMP"
                       && format != "SAVE_TARGETS") {
                return false;
            }
        }
        if (mime->hasText()) {
            const auto text = mime->text();
            if (text.size() > remaining / 2)
                return false;
            saved->setText(text);
        }
        return true;
    }

    QString copy(int timeout = 450)
    {
        touched = true;
        t.clipboard->setText(QString());
        if (!t.press(XK_Insert, XK_Control_L) || !t.until([&] { return !t.clipboard->ownsClipboard(); }, timeout))
            return {};
        copied = XGetSelectionOwner(t.display, XInternAtom(t.display, "CLIPBOARD", False));
        if (!t.sameClient(copied)) {
            copied = 0;
            return {};
        }
        const auto *mime = t.clipboard->mimeData();
        if (!mime || mime->hasFormat("application/x-kate-line") ||
            mime->hasFormat("application/x-kate-whole-line"))
            return {};
        // Kate can copy the whole line when nothing is selected.
        // Never paste an ambiguous line capture into a possibly empty selection.
        const auto text = mime->text();
        return text.endsWith('\n') || text.endsWith('\r') ? QString{} : text;
    }

    void paste(QMimeData *data)
    {
        touched = true;
        // The intermediate copy no longer owns the clipboard. A new copy
        // during paste must win even if it reuses the same X window.
        copied = 0;
        t.clipboard->setMimeData(data);
    }

    ~ClipboardBackup()
    {
        if (!touched)
            return;
        if (!t.clipboard->ownsClipboard() &&
            (!copied || XGetSelectionOwner(t.display, XInternAtom(t.display, "CLIPBOARD", False)) != copied))
            return;
        if (saved->formats().isEmpty())
            t.clipboard->clear();
        else
            t.clipboard->setMimeData(saved.release());
    }
private:
    Target &t;
    std::unique_ptr<QMimeData> saved = std::make_unique<QMimeData>();
    Window copied = 0;
    bool touched = false;
};

} // namespace

// Let the host application resolve which editor or terminal has focus.
int x11PrimaryPid()
{
    if (!isNativeX11())
        return -1;
    Target t;
    int major = 0, minor = 0;
    if (!t.display || !XResQueryVersion(t.display, &major, &minor) ||
        major < 1 || (major == 1 && minor < 2))
        return -1;
    const auto owner = XGetSelectionOwner(t.display, XA_PRIMARY);
    return owner ? t.clientPid(owner) : -1;
}

std::optional<QString> dispatchIntegrated(Desktop &desktop, Command command, const Options &options)
{
    if (!isNativeX11())
        return std::nullopt;
    Target t;
    pending.window = 0;
    const auto id = t.windowClass();
    if (!options.excluded.isEmpty() && (id.isEmpty() ||
        Transform::excluded(options.excluded, QString::fromUtf8(id))))
        return QString();
    if (id == "freelens") {
        auto handled = sendToLensZsh(t.clientPid(t.window), [&] { return t.active(); },
                                     command, options, desktop.current());
        if (!handled)
            return std::nullopt;
        if (!*handled)
            return "Не удалось определить активную вкладку zsh FreeLens.";
        return QString();
    }
    static const QSet<QByteArray> classes{"code", "com.microsoft.vscode", "code-oss", "codium",
                                          "code-insiders", "com.microsoft.vscodeinsiders", "cursor"};
    if (!classes.contains(id))
        return std::nullopt;
    const auto key = command == Command::Translit ? "Alt+Insert" :
                     command == Command::Selection ? "Ctrl+Alt+Pause" :
                     command == Command::LetterCase ? "Shift+Alt+Pause" : "Alt+Pause";
    const QKeySequence binding(QString::fromLatin1(key));
    if (binding == options.word || binding == options.selection || binding == options.letterCase
        || binding == options.translit)
        return "Это сочетание зарезервировано для связи с расширением KeyFlip в VS Code и Cursor.";
    QElapsedTimer timer;
    timer.start();
    while (!t.released() && timer.elapsed() < 1000 && t.active())
        QThread::msleep(2);
    const auto alt = XKeysymToKeycode(t.display, XK_Alt_L);
    const auto action = XKeysymToKeycode(t.display, command == Command::Translit ? XK_Insert : XK_Pause);
    const auto mod = command == Command::Word || command == Command::Translit ? 0 :
        XKeysymToKeycode(t.display, command == Command::Selection ? XK_Control_L : XK_Shift_L);
    if (!alt || !action || (!mod && (command == Command::Selection || command == Command::LetterCase))
        || !t.released() || !t.active())
        return QString();
    pending.window = t.window;
    pending.command = command;
    pending.age.start();
    XTestFakeKeyEvent(t.display, alt, True, 0);
    if (mod)
        XTestFakeKeyEvent(t.display, mod, True, 0);
    XTestFakeKeyEvent(t.display, action, True, 0);
    XTestFakeKeyEvent(t.display, action, False, 0);
    if (mod)
        XTestFakeKeyEvent(t.display, mod, False, 0);
    XTestFakeKeyEvent(t.display, alt, False, 0);
    XSync(t.display, False);
    return QString();
}

std::optional<QString> xedit(Desktop &desktop, Access *access, Command command,
                             const Transform &transform, const Options &options,
                             const QString &knownSelection, bool readOnly, bool codeField)
{
    if (!isNativeX11())
        return std::nullopt;
    Target t;
    if (codeField) {
        if (!pending.window || t.window != pending.window || pending.command != command
            || pending.age.elapsed() > 750)
            return std::nullopt;
        pending.window = 0;
    }
    if (!t.supported(readOnly, access != nullptr || codeField, options.extraX11))
        return std::nullopt;
    if (!options.excluded.isEmpty()) {
        const auto id = t.windowClass();
        if (id.isEmpty() || Transform::excluded(options.excluded, QString::fromUtf8(id)))
            return QString();
    }
    const QString failed = "Не удалось подтвердить выделение. Проверьте текст и положение курсора.";
    if (!t.until([&] { return t.released(); }, 1200))
        return failed;

    const auto windowClass = t.windowClass();
    const bool writer = windowClass == "libreoffice-writer";
    const bool chromium = windowClass.startsWith("google-chrome") || windowClass.startsWith("chromium");
    ClipboardBackup backup(t);
    const bool noClipboard = !backup.save();
    if (noClipboard && !chromium)
        return "Не удалось сохранить форматы буфера обмена. Замена отменена.";
    QString input = knownSelection;
    if (noClipboard && !access) {
        const auto previous = t.primary();
        if (selectionOnly(command) && previous.isEmpty())
            return QString();
        auto probe = t.extendPrimary(XK_Left);
        KeySym restore = XK_Right;
        if (probe.isEmpty()) {
            // Undo a blind Shift+Left in a field that doesn't publish PRIMARY.
            // At column zero this can instead select the first character.
            probe = t.extendPrimary(XK_Right);
            restore = XK_Left;
            if (probe.toUcs4().size() == 1 && previous != probe && previous.size() != 2) {
                t.press(XK_Left);
                return QString();
            }
        }
        if (probe.isEmpty() || (restore == XK_Left && previous == probe))
            return QString();
        // A nonempty selection grows or shrinks by one cell. Restore it
        // before acting. Never use a stale previous PRIMARY as input.
        if (probe.toUcs4().size() != 1 || (previous.size() == 2 && previous.contains(probe))) {
            const auto restored = t.extendPrimary(restore);
            if (command == Command::Word || restored.isEmpty() || restored != previous)
                return QString();
            input = restored;
        } else if (selectionOnly(command)) {
            t.press(restore);
            return QString();
        }
    } else if (!access && (command != Command::Word || t.sameClient(XGetSelectionOwner(t.display, XA_PRIMARY)))) {
        // Chrome may retain PRIMARY after moving the cursor. An empty
        // selection never answers Copy, so keep this initial probe short.
        input = backup.copy(selectionOnly(command) ? 450 : 120);
        if (command == Command::Word && !input.isEmpty())
            return QString();
    }
    const bool selected = !input.isEmpty();
    if (!selected && selectionOnly(command))
        return QString();
    if (access && !access->stillFocused())
        return failed;
    if (access && !selected) {
        input = Transform::lastWord(access->before(4096));
        if (input.isEmpty() || input.size() >= 4096)
            return failed;
    }
    bool wordSelected = false;
    QString repeatKey;
    if (!access && !selected) {
        // Ctrl+Shift+Left can toggle the XKB group. Select the line prefix
        // and trim the selection from its active end when possible.
        const auto previousOwner = XGetSelectionOwner(t.display, XA_PRIMARY);
        QString prefix;
        if (noClipboard) {
            prefix = t.extendPrimary(XK_Home);
            if (prefix.isEmpty()) {
                t.press(XK_Right);
                return failed;
            }
        } else {
            if (!t.press(XK_Home, XK_Shift_L))
                return failed;
            prefix = backup.copy();
        }
        if (prefix.isEmpty()) {
            if (chromium) {
                // At the beginning of a normal field, Shift+Right selects
                // its first character. A masked field won't publish it.
                t.press(t.extendPrimary(XK_Right).isEmpty() ? XK_Right : XK_Left);
                return QString();
            }
            // Only collapse a new selection if copying failed. At column zero
            // Shift+Home selects nothing and Right would move the caret.
            const auto owner = XGetSelectionOwner(t.display, XA_PRIMARY);
            if ((owner != previousOwner || t.verifyPrimary) && t.sameClient(owner)
                && !t.clipboard->text(QClipboard::Selection).isEmpty()) {
                t.press(XK_Right);
                return failed;
            }
            return QString();
        }
        input = Transform::lastWord(prefix);
        if (input.isEmpty() || input.size() > 256 || input.toUcs4().size() != input.size()) {
            t.press(XK_Right);
            return input.isEmpty() ? QString() : failed;
        }
        const int trim = prefix.size() - input.size();
        repeatKey = QStringLiteral("x11:%1:%2:%3").arg(qulonglong(t.window))
            .arg(trim).arg(qHash(prefix.left(trim)));
        if (!noClipboard && trim <= 256 && prefix.toUcs4().size() == prefix.size()) {
            if (trim && !t.press(XK_Right, XK_Shift_L, trim))
                return failed;
            wordSelected = true;
        } else if (!t.press(XK_Right)) {
            return failed;
        }
    }
    if (access && !selected)
        repeatKey = access->repeatKey();
    Change change;
    const auto layout = desktop.current();
    const auto selectionKey = selected && access ? access->repeatKey() : QString();
    auto &saved = desktop.selection;
    if (selectionOnly(command) && !selectionKey.isEmpty() && saved.key == selectionKey && saved.result == input)
        change = {saved.original, saved.layout};
    else if (command == Command::Translit)
        change.text = Transform::transliterate(input);
    else if (command == Command::LetterCase)
        change.text = Transform::letterCase(input, options.cycle);
    else if (!selected)
        change = desktop.repeat.next(transform, repeatKey, input, desktop.current(), options.punctuation);
    else
        change = transform.layout(input, layout);
    saved = {};
    if (change.text == input) {
        if (wordSelected)
            t.press(XK_Right);
        return QString();
    }
    if (!selected && !wordSelected) {
        if (access) {
            // Some Qt Quick fields expose text and selection through AT-SPI
            // but reject AddSelection. Verify both endpoints before typing.
            if (!access->selectBefore(input.size())) {
                const auto steps = input.toUcs4().size();
                if (!t.plasmaPopup || steps > 256 || !access->beforeUnchanged()
                    || !t.press(XK_Left, XK_Shift_L, steps)
                    || !t.until([&] { return access->suffixSelected(input.size()); }))
                    return failed;
            }
        } else if (!t.press(XK_Left, XK_Shift_L, input.size())) {
            return failed;
        }
    }
    if (access) {
        if (!access->stillFocused() || access->selected() != input)
            return failed;
    } else if (noClipboard) {
        if (!t.until([&] { return t.primary() == input; })) {
            if (!selected)
                t.press(XK_Right);
            return failed;
        }
    } else if (backup.copy() != input ||
               (t.verifyPrimary && (!t.sameClient(XGetSelectionOwner(t.display, XA_PRIMARY))
                 || t.clipboard->text(QClipboard::Selection) != input))) {
        if (!selected)
            t.press(XK_Right);
        return failed;
    }
    // A clipboard read may be an early format probe. For ordinary words
    // avoid a race with a clipboard manager restoring the previous text.
    Typing result = Typing::Unsupported;
    if (t.verifyPrimary || writer || chromium || codeField || windowClass == "freelens")
        result = typeSelection(t, change.text, desktop.typingGroups());
    if (result == Typing::Interrupted)
        return "Не удалось ввести весь текст. Проверьте содержимое поля.";
    if (result == Typing::Unsupported) {
        if (t.verifyPrimary || noClipboard) {
            if (noClipboard && !selected)
                t.press(XK_Right);
            return "Для этого приложения нужен текст до 256 печатных символов US/RU.";
        }
        Transfer transfer(t);
        QPointer<QMimeData> paste = new QMimeData;
        paste->setText(change.text);
        backup.paste(paste);
        if (!t.press(XK_v, XK_Control_L) || !t.until([&] { return paste && transfer.transferred; }))
            return "Не удалось подтвердить вставку. Повторная вставка отменена.";
        // Chromium verifies that the clipboard still has the same owner after
        // requesting the text. Keep serving requests while its paste completes.
        QElapsedTimer hold;
        hold.start();
        const int interval = writer ? 450 : 90;
        if (!t.until([&] { return hold.elapsed() >= interval; }, interval + 150) || !paste)
            return "Во время вставки изменилось окно или содержимое буфера.";
    }
    if (command == Command::Word && t.active()) {
        desktop.repeat.remember(repeatKey, input, change);
        if (!access)
            desktop.watchNavigation(true);
    }
    if (selected && options.reselect && change.text.size() <= 512
        && !change.text.contains('\n') && change.text.size() == change.text.toUcs4().size())
        t.press(XK_Left, XK_Shift_L, change.text.size());
    if (access && selectionOnly(command) && options.undoSelection && t.active()
        && input.size() <= 4096 && change.text.size() <= 4096) {
        saved = {access->resultKey(change.text), input, change.text,
                 command == Command::Selection ? layout : Language::Unknown, command};
        desktop.watchNavigation(true);
    }
    if (options.switchLayout && change.target != Language::Unknown && t.active()
        && !desktop.switchTo(change.target))
        return "Проверьте раскладки US и RU в KDE.";
    return QString();
}
