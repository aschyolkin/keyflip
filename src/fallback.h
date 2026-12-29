#pragma once
#include "desktop.h"
#include <QDBusServiceWatcher>
#include <optional>

class InputBridge final : public QObject {
    Q_OBJECT
public:
    explicit InputBridge(Desktop &desktop);
    void configure(const Options &options, bool enabled);
    std::optional<QString> edit(Command command, const Options &options);
private Q_SLOTS:
    void arm();
    void onDoubleShift();
private:
    Desktop &desktop;
    QDBusServiceWatcher watcher;
    bool listen = false;
};
