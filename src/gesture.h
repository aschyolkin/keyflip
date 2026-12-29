#pragma once
#include <chrono>
#include <functional>
#include <memory>

class ShiftPair {
public:
    using Clock = std::chrono::steady_clock;
    // Fire only after two completed taps. Holding Shift, chords and clicks cancel.
    bool event(int shift, bool down, Clock::time_point now = Clock::now())
    {
        if (!shift || (down ? held != 0 : held != shift)) {
            clear();
            return false;
        }
        if (down) {
            if (!armed || now - first > std::chrono::milliseconds(400)) {
                armed = false;
                first = now;
            }
            held = shift;
            return false;
        }
        held = 0;
        if (now - first > std::chrono::milliseconds(400)) {
            clear();
            return false;
        }
        if (armed) {
            clear();
            return true;
        }
        armed = true;
        return false;
    }
    void clear() { held = 0; armed = false; }
private:
    int held = 0;
    bool armed = false;
    Clock::time_point first;
};

class ShiftMonitor {
public:
    ShiftMonitor();
    ~ShiftMonitor();
    bool enable(bool active);
    std::function<void()> tapped;
    std::function<void()> moved;
    std::function<void()> clicked;
    bool shellNavigation = false;
    bool cancelOnTyping = false;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
