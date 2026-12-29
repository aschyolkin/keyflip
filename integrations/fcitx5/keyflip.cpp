#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx-utils/dbus/bus.h>
#include <fcitx-utils/dbus/objectvtable.h>
#include <fcitx-utils/dbus/servicewatcher.h>
#include "gesture.h"
#include "transform.h"

// The focused client's surrounding text stays inside Fcitx. Only commands and
// the resulting layout travel over the session bus.
namespace {
using namespace fcitx;
class Input final : public AddonInstance, public dbus::ObjectVTable<Input> {
    Instance &instance;
    dbus::Bus connection{dbus::BusType::Session};
    dbus::ServiceWatcher watcher{connection};
    std::unique_ptr<dbus::ServiceWatcherEntry> ownerWatch;
    std::unique_ptr<HandlerTableEntry<EventHandler>> keys, focusOut;
    ShiftPair pair;
    Repeat repeat;
    std::string destination;
    std::unique_ptr<Transform> transform;

    bool authorized()
    {
        const auto owner = connection.serviceOwner("org.keyflip.KeyFlip", 100000);
        return !owner.empty() && owner == currentMessage()->sender();
    }

    static bool allowed(InputContext *ic)
    {
        return ic && ic->hasFocus() &&
               !ic->capabilityFlags().testAny(CapabilityFlag::PasswordOrSensitive) &&
               ic->inputPanel().preedit().empty() && ic->inputPanel().clientPreedit().empty();
    }

    void listen(bool enabled)
    {
        if (!authorized())
            return;
        pair.clear();
        repeat.clear();
        keys.reset();
        if (!enabled)
            return;
        destination = currentMessage()->sender();
        keys = instance.watchEvent(EventType::InputContextKeyEvent, EventWatcherPhase::PreInputMethod,
            [this](Event &event) {
                auto &e = static_cast<KeyEvent &>(event);
                auto key = e.rawKey().sym();
                const Flags<KeyState> blocked{KeyState::Ctrl, KeyState::Alt, KeyState::Super,
                    KeyState::Super2, KeyState::Meta, KeyState::Mod5, KeyState::Repeat};
                if (!allowed(e.inputContext()) || (e.rawKey().states() & blocked) ||
                    (key != FcitxKey_Shift_L && key != FcitxKey_Shift_R)) {
                    pair.clear();
                    return;
                }
                if (pair.event(int(key), !e.isRelease()))
                    doubleShiftTo(destination);
            });
    }
    FCITX_OBJECT_VTABLE_METHOD(listen, "Listen", "b", "");
    FCITX_OBJECT_VTABLE_SIGNAL(doubleShift, "DoubleShift", "");

    std::string edit(const std::string &op, bool ru, bool punctuation, bool cycle)
    {
        if (!authorized() || (op != "word" && op != "selection" && op != "case"))
            return "unavailable";
        auto *ic = instance.lastFocusedInputContext();
        if (!allowed(ic) || !ic->capabilityFlags().test(CapabilityFlag::SurroundingText)
            || ic->capabilityFlags().test(CapabilityFlag::Terminal))
            return "unavailable";
        const auto &surround = ic->surroundingText();
        if (!surround.isValid() || surround.text().size() > 1024 * 1024)
            return "unavailable";
        const bool selected = surround.anchor() != surround.cursor();
        if ((op == "word" && selected) || (op == "selection" && !selected))
            return "skip";
        auto text = QString::fromStdString(surround.text());
        const auto codes = text.toUcs4();
        const auto end = int(surround.cursor());
        if (end < 0 || end > codes.size() || int(surround.anchor()) > codes.size())
            return "unavailable";
        const auto prefix = QString::fromUcs4(codes.constData(), end);
        const auto input = selected ? QString::fromStdString(surround.selectedText())
                                    : Transform::lastWord(prefix);
        if (input.isEmpty() || input.size() > 4096 || input.contains(QChar::Null))
            return "unavailable";
        const auto key = QString::number(quintptr(ic)) + ":" + QString::number(end);
        const auto hint = ru ? Language::RU : Language::US;
        if (!transform) {
            try {
                transform = std::make_unique<Transform>();
            } catch (...) {
                return "unavailable";
            }
        }
        if (op != "word")
            repeat.clear();
        const auto change = op == "case" ? Change{Transform::letterCase(input, cycle)}
            : selected ? transform->layout(input, hint)
                       : repeat.next(*transform, key, input, hint, punctuation);
        if (input == change.text)
            return "skip";
        if (!allowed(ic) || ic != instance.lastFocusedInputContext())
            return "unavailable";
        // When the client has a selection commitString replaces it directly.
        if (!selected) {
            const int count = input.toUcs4().size();
            ic->deleteSurroundingText(-count, count);
        }
        ic->commitString(change.text.toStdString());
        if (op == "word")
            repeat.remember(key, input, change);
        return change.target == Language::RU ? "ru" : change.target == Language::US ? "us" : "case";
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
                keys.reset();
                pair.clear();
                repeat.clear();
            }
        });
        if (!connection.addObjectVTable("/Input", "org.keyflip.Input", *this) ||
            !connection.requestName("org.keyflip.Input", dbus::RequestNameFlag::None))
            return;
        focusOut = instance.watchEvent(EventType::InputContextFocusOut, EventWatcherPhase::Default,
            [this](Event &) { pair.clear(); repeat.clear(); });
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
