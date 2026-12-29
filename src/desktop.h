#pragma once
#include "transform.h"
#include "ui.h"
#include "gesture.h"

class Desktop : public QObject {
public:
    Desktop();
    ~Desktop() override;
    QString bind(const Options &options);
    void release();
    int focusedKonsole() const;
    QString takeTerminalSelection(int pid);
    void forgetTerminalSelection();
    QString focusedProgram() const;
    Language current() const;
    QList<int> typingGroups() const;
    bool switchTo(Language target);
    std::function<void(Command)> trigger;
    Repeat repeat;
    struct Selection {
        QString key, original, result;
        Language layout = Language::Unknown;
        Command action = Command::Selection;
    } selection;
    void forget() { repeat.clear(); selection = {}; watchNavigation(false); }
    void watchNavigation(bool watch);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    ShiftMonitor navigation;
};
bool isNativeX11();
Language filterLayout();
bool switchFilterLayout(Language target);
