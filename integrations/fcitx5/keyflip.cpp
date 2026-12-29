#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx-utils/dbus/bus.h>
#include <fcitx-utils/dbus/objectvtable.h>
#include <fcitx-utils/dbus/servicewatcher.h>
#include <fcitx-utils/event.h>
#include <QCryptographicHash>
#include <algorithm>
#include <linux/input-event-codes.h>
#include <vector>
#include "gesture.h"
#include "transform.h"

// The focused client's text stays inside Fcitx. The controller may query the
// application name, configure the module and request a manual edit.
namespace {
using namespace fcitx;
constexpr size_t maxBytes = 1024 * 1024;
constexpr size_t waylandLimit = 4000;
constexpr uint64_t lifetime = 10 * 1000 * 1000; // microseconds

QByteArray digest(const std::string &text)
{
    return QCryptographicHash::hash(QByteArray::fromRawData(text.data(), int(text.size())),
                                    QCryptographicHash::Sha256);
}

struct Selection {
    ICUUID field{};
    QByteArray expected;
    unsigned cursor = 0, length = 0;
    Change restore;

    bool matches(InputContext *ic) const
    {
        const auto &s = ic->surroundingText();
        return !expected.isEmpty() && field == ic->uuid() && s.isValid() &&
               cursor == s.cursor() && cursor == s.anchor() && s.text().size() <= maxBytes &&
               expected == digest(s.text());
    }
};

std::string status(const Change &change)
{
    return change.target == Language::RU ? "ru" : change.target == Language::US ? "us" : "case";
}

class Input final : public AddonInstance, public dbus::ObjectVTable<Input> {
    Instance &instance;
    dbus::Bus connection{dbus::BusType::Session};
    dbus::ServiceWatcher watcher{connection};
    std::unique_ptr<dbus::ServiceWatcherEntry> ownerWatch;
    std::vector<std::unique_ptr<HandlerTableEntry<EventHandler>>> handlers;
    std::unique_ptr<EventSourceTime> expiry;
    std::unique_ptr<Transform> transform;
    std::string destination;
    QStringList excluded;
    bool listening = false, tracking = false, undoSelection = false;
    ShiftPair pair;
    Repeat repeat;
    Selection undo;
    ICUUID freshField{}, typedField{};
    uint64_t updated = 0, expires = 0, cursorDeadline = 0;
    QString typed;
    bool pending = false, incompleteWord = false;

    bool authorized()
    {
        const auto owner = connection.serviceOwner("org.keyflip.KeyFlip", 100000);
        return !owner.empty() && owner == currentMessage()->sender();
    }

    bool allowed(InputContext *ic) const
    {
        return ic && ic->hasFocus() && ic == instance.lastFocusedInputContext() &&
               !ic->capabilityFlags().testAny(CapabilityFlags{CapabilityFlag::PasswordOrSensitive,
                   CapabilityFlag::Terminal, CapabilityFlag::Disable}) &&
               ic->inputPanel().preedit().empty() && ic->inputPanel().clientPreedit().empty() &&
               (excluded.isEmpty() || (!ic->program().empty() &&
                   !Transform::excluded(excluded, QString::fromStdString(ic->program()))));
    }

    void forget()
    {
        typed.clear();
        pending = incompleteWord = false;
        repeat.clear();
        undo = {};
        expires = 0;
        cursorDeadline = 0;
    }

    void reset()
    {
        pair.clear();
        updated = 0;
        forget();
    }

    void expireLater()
    {
        expires = now(CLOCK_MONOTONIC) + lifetime;
        expiry->setTime(expires);
        expiry->setOneShot();
    }

    int32_t version() { return 4; }
    FCITX_OBJECT_VTABLE_METHOD(version, "Version", "", "i");

    std::string program()
    {
        if (!authorized())
            return {};
        auto *ic = instance.lastFocusedInputContext();
        return ic && ic->hasFocus() ? ic->program() : std::string{};
    }
    FCITX_OBJECT_VTABLE_METHOD(program, "Program", "", "s");

    void configure(bool track, bool reverse, const std::vector<std::string> &names)
    {
        if (!authorized())
            return;
        forget();
        destination = currentMessage()->sender();
        tracking = track;
        undoSelection = reverse;
        excluded.clear();
        for (const auto &name : names)
            excluded.append(QString::fromStdString(name));
    }
    FCITX_OBJECT_VTABLE_METHOD(configure, "Configure", "bbas", "");

    void listen(bool enabled)
    {
        if (!authorized())
            return;
        pair.clear();
        destination = currentMessage()->sender();
        listening = enabled;
    }
    FCITX_OBJECT_VTABLE_METHOD(listen, "Listen", "b", "");
    FCITX_OBJECT_VTABLE_SIGNAL(doubleShift, "DoubleShift", "");

    void beforeKey(KeyEvent &e)
    {
        if (!tracking && !listening && !updated && !expires)
            return;
        if (pending) // A previous press was filtered before the post-IM handler.
            forget();
        const auto key = e.rawKey();
        const auto sym = key.sym();
        const KeyStates blocked{KeyState::Ctrl, KeyState::Alt, KeyState::Super, KeyState::Super2,
            KeyState::Hyper, KeyState::Hyper2, KeyState::Meta, KeyState::Mod5,
            KeyState::MousePressed, KeyState::Repeat};
        const bool shift = sym == FcitxKey_Shift_L || sym == FcitxKey_Shift_R;
        if (!listening || !shift || (key.states() & blocked) || !allowed(e.inputContext()))
            pair.clear();
        else if (pair.event(int(sym), !e.isRelease()))
            doubleShiftTo(destination);

        if (e.isRelease())
            return;
        const bool control = sym == FcitxKey_Control_L || sym == FcitxKey_Control_R;
        const bool altOrSuper = sym == FcitxKey_Alt_L || sym == FcitxKey_Alt_R ||
            sym == FcitxKey_Super_L || sym == FcitxKey_Super_R ||
            sym == FcitxKey_Meta_L || sym == FcitxKey_Meta_R;
        // A forwarded BackSpace with a physically held modifier may delete
        // a whole word. Ctrl itself is harmless for a confirmed selection.
        if (tracking && (control || altOrSuper || (key.states() & blocked))) {
            typed.clear();
            incompleteWord = false;
        }
        if (shift || control || altOrSuper || sym == FcitxKey_Pause)
            return;
        updated = 0;
        repeat.clear();
        undo = {};
        auto *ic = e.inputContext();
        if (!tracking || ic->capabilityFlags().test(CapabilityFlag::SurroundingText))
            return;
        if ((key.states() & blocked) || !allowed(ic)) {
            forget();
            return;
        }
        pending = true;
    }

    void afterKey(KeyEvent &e)
    {
        if (!pending)
            return;
        pending = false;
        auto *ic = e.inputContext();
        if (e.accepted() || e.isRelease() || !allowed(ic)) {
            forget();
            return;
        }
        if (typedField != ic->uuid())
            forget();
        if (expires && now(CLOCK_MONOTONIC) >= expires)
            expire();
        const auto code = Key::keySymToUnicode(e.rawKey().sym());
        // One BackSpace must correspond to one simple character. Never take
        // a suffix of an oversized word or keep input across a navigation key.
        if (e.rawKey().sym() == FcitxKey_BackSpace) {
            if (typed.isEmpty())
                incompleteWord = true;
            else
                typed.chop(1);
        } else if (code == ' ') {
            if (typed.isEmpty() || typed.size() >= 64)
                forget();
            else
                typed += ' ';
        } else if (!code || code < ' ') {
            forget();
            return;
        } else {
            if (typed.endsWith(' '))
                typed.clear();
            if (typed.size() >= 64 || !(code <= '~' || (code >= 0x410 && code <= 0x44f) ||
                                        code == 0x401 || code == 0x451)) {
                typed.clear();
                incompleteWord = true;
            }
            if (!incompleteWord)
                typed += QChar(ushort(code));
        }
        typedField = ic->uuid();
        // A text key may advance the caret once. Other cursor reports can
        // indicate a click, a scroll or a client-side edit without a key.
        cursorDeadline = now(CLOCK_MONOTONIC) + 100000;
        expireLater();
    }

    void expire()
    {
        const bool incomplete = incompleteWord || (!typed.isEmpty() && !typed.endsWith(' '));
        forget();
        incompleteWord = incomplete;
    }

    std::string editTyped(InputContext *ic, const std::string &op, Language hint, bool punctuation)
    {
        if (op != "word" || !tracking || pending || typed.isEmpty() ||
            typedField != ic->uuid() || now(CLOCK_MONOTONIC) >= expires)
            return "unavailable";
        const auto input = typed;
        forget();
        const auto change = transform->word(input, hint, punctuation);
        if (change.text == input)
            return "skip";
        const auto output = change.text.toStdString();
        if (output.empty() || !allowed(ic) || ic->capabilityFlags().test(CapabilityFlag::SurroundingText))
            return "unavailable";
        const Key backspace(FcitxKey_BackSpace, KeyStates{}, KEY_BACKSPACE + 8); // evdev to XKB
        for (int i = 0; i < input.size(); ++i) {
            ic->forwardKey(backspace);
            ic->forwardKey(backspace, true);
        }
        ic->commitString(output);
        return status(change);
    }

    void surroundingUpdated(InputContext *ic)
    {
        if (!allowed(ic) || !ic->capabilityFlags().test(CapabilityFlag::SurroundingText)) {
            reset();
            return;
        }
        if (!undo.matches(ic))
            undo = {};
        freshField = ic->uuid();
        updated = now(CLOCK_MONOTONIC);
    }

    std::string edit(const std::string &op, bool ru, bool punctuation, bool cycle)
    {
        if (!authorized() || (op != "word" && op != "selection" && op != "case" && op != "translit"))
            return "unavailable";
        auto *ic = instance.lastFocusedInputContext();
        if (!allowed(ic)) {
            reset();
            return "unavailable";
        }
        if (!transform) {
            try {
                transform = std::make_unique<Transform>();
            } catch (...) {
                return "unavailable";
            }
        }
        const auto hint = ru ? Language::RU : Language::US;
        if (!ic->capabilityFlags().test(CapabilityFlag::SurroundingText))
            return editTyped(ic, op, hint, punctuation);
        const auto &s = ic->surroundingText();
        if (!s.isValid() || !updated || freshField != ic->uuid())
            return "unavailable";
        const unsigned start = std::min(s.anchor(), s.cursor()), end = std::max(s.anchor(), s.cursor());
        const bool selected = start != end;
        const bool reverse = (op == "selection" || op == "translit") && !selected;
        if (op == "word" && selected)
            return "skip";
        if (reverse && (!undoSelection || !undo.matches(ic) || now(CLOCK_MONOTONIC) >= expires ||
                        (op == "translit") != (undo.restore.target == Language::Unknown)))
            return "skip";

        const auto size = s.text().size();
        const bool direct = ic->frontendName() == "dbus";
        if (size > maxBytes || (!direct && size > waylandLimit))
            return "unsafe";
        const auto text = QString::fromStdString(s.text());
        const auto codes = text.toUcs4();
        if (end > unsigned(codes.size()) || text.contains(QChar::Null) || text.toStdString() != s.text())
            return "unsafe";
        // Wayland may clip both ends to UTF-8 boundaries. An edge selection
        // in a full buffer cannot be distinguished from a partial selection.
        const bool atLimit = size >= waylandLimit - 6 && size <= waylandLimit;
        if (selected && (now(CLOCK_MONOTONIC) - updated >= lifetime ||
            (atLimit && (!start || end == unsigned(codes.size())))))
            return "unsafe";

        const auto input = selected ? QString::fromUcs4(codes.constData() + start, end - start)
            : reverse ? QString::fromUcs4(codes.constData() + end - undo.length, undo.length)
                      : Transform::lastWord(QString::fromUcs4(codes.constData(), end));
        if (input.isEmpty() || (!selected && !reverse && input.size() > 4096))
            return "unavailable";
        const int count = input.toUcs4().size();
        if (!selected && atLimit && unsigned(count) == end)
            return "unsafe";
        const auto key = QString::number(quintptr(ic)) + ":" + QString::number(end);
        if (op != "word")
            repeat.clear();
        const auto change = reverse ? undo.restore
            : op == "case" ? Change{Transform::letterCase(input, cycle)}
            : op == "translit" ? Change{Transform::transliterate(input)}
            : selected ? transform->layout(input, hint)
                       : repeat.next(*transform, key, input, hint, punctuation);
        if (input == change.text)
            return "skip";

        const auto output = change.text.toStdString();
        if (output.empty() || output.size() > maxBytes || (!direct && output.size() > waylandLimit))
            return "unsafe";
        // Allocate and validate all chunks before any deletion. Only the direct
        // D-Bus frontend can deliver multiple independent commits in order.
        std::vector<std::string> chunks;
        for (size_t pos = 0; pos < output.size();) {
            size_t next = output.size() - pos > waylandLimit ? pos + 3900 : output.size();
            while (next < output.size() && (output[next] & 0xc0) == 0x80)
                --next;
            chunks.push_back(output.substr(pos, next - pos));
            pos = next;
        }
        Selection saved;
        if (selected && (op == "selection" || op == "translit") && undoSelection) {
            const auto length = unsigned(change.text.toUcs4().size());
            const auto expected = QString::fromUcs4(codes.constData(), start) + change.text +
                QString::fromUcs4(codes.constData() + end, codes.size() - end);
            saved = {ic->uuid(), digest(expected.toStdString()), start + length, length,
                     {input, op == "translit" ? Language::Unknown : hint}};
        }
        if (!allowed(ic) || !updated || !s.isValid() || s.text() != text.toStdString() ||
            start != std::min(s.anchor(), s.cursor()) || end != std::max(s.anchor(), s.cursor()))
            return "unavailable";
        reset(); // Never apply another command to this cached client snapshot.
        if (!selected)
            ic->deleteSurroundingText(-count, count);
        for (const auto &chunk : chunks)
            ic->commitString(chunk);
        if (op == "word")
            repeat.remember(key, input, change);
        undo = std::move(saved);
        if (!undo.expected.isEmpty() || op == "word")
            expireLater();
        return status(change);
    }
    FCITX_OBJECT_VTABLE_METHOD(edit, "Edit", "sbbb", "s");

public:
    explicit Input(Instance &instance) : instance(instance)
    {
        if (!connection.isOpen())
            return;
        connection.attachEventLoop(&instance.eventLoop());
        ownerWatch = watcher.watchService("org.keyflip.KeyFlip", [this](const auto &, const auto &, const auto &owner) {
            if (owner != destination) {
                reset();
                destination.clear();
                listening = tracking = undoSelection = false;
                excluded.clear();
            }
        });
        if (!connection.addObjectVTable("/Input", "org.keyflip.Input", *this) ||
            !connection.requestName("org.keyflip.Input", dbus::RequestNameFlag::None))
            return;
        expiry = instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC, 0, 0,
            [this](EventSourceTime *, uint64_t) { expire(); return true; });
        expiry->setEnabled(false);
        for (auto type : {EventType::InputContextFocusIn, EventType::InputContextFocusOut,
                          EventType::InputContextReset, EventType::InputContextCapabilityChanged,
                          EventType::InputContextSwitchInputMethod, EventType::InputContextCommitString,
                          EventType::InputContextDeleteSurroundingText, EventType::InputContextForwardKey,
                          EventType::InputContextUpdatePreedit})
            handlers.push_back(instance.watchEvent(type, EventWatcherPhase::Default,
                [this](Event &) { reset(); }));
        handlers.push_back(instance.watchEvent(EventType::InputContextCursorRectChanged,
            EventWatcherPhase::Default, [this](Event &e) {
                if (!tracking || typed.isEmpty())
                    return;
                auto *ic = static_cast<InputContextEvent &>(e).inputContext();
                if (ic->uuid() != typedField || now(CLOCK_MONOTONIC) > cursorDeadline)
                    forget();
                cursorDeadline = 0;
            }));
        handlers.push_back(instance.watchEvent(EventType::InputContextSurroundingTextUpdated,
            EventWatcherPhase::Default, [this](Event &e) {
                surroundingUpdated(static_cast<InputContextEvent &>(e).inputContext());
            }));
        handlers.push_back(instance.watchEvent(EventType::InputContextKeyEvent,
            EventWatcherPhase::PreInputMethod, [this](Event &e) { beforeKey(static_cast<KeyEvent &>(e)); }));
        handlers.push_back(instance.watchEvent(EventType::InputContextKeyEvent,
            EventWatcherPhase::PostInputMethod, [this](Event &e) { afterKey(static_cast<KeyEvent &>(e)); }));
    }
    ~Input() override { releaseSlot(); }
};

class Factory final : public AddonFactory {
public:
    AddonInstance *create(AddonManager *manager) override {
        return new Input(*manager->instance());
    }
};
}
FCITX_ADDON_FACTORY(Factory)
