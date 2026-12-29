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
    Language current() const;
    QList<int> typingGroups() const;
    bool switchTo(Language target);
    std::function<void(Command)> trigger;
    Repeat repeat;
    void watchNavigation(bool watch);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    ShiftMonitor navigation;
};
Language filterLayout();
bool switchFilterLayout(Language target);
