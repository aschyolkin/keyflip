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
    QString program() const;
    QString status() const;
private Q_SLOTS:
    void arm();
    void onDoubleShift();
private:
    Desktop &desktop;
    QDBusServiceWatcher watcher;
    bool listen = false;
    bool tracking = false, undoSelection = true;
    QStringList excluded;
};
