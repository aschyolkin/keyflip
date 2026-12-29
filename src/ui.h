#pragma once

#include <QKeySequence>
#include <QObject>

#include <functional>
#include <memory>

class QDialog;

struct Options {
    QKeySequence word{QStringLiteral("Pause")};
    QKeySequence selection{QStringLiteral("Ctrl+Pause")};
    QKeySequence letterCase{QStringLiteral("Shift+Pause")};
    bool cycle = true;
    bool switchLayout = true;
    bool reselect = true;
    bool autostart = false;
    bool extraX11 = false;
    bool punctuation = true;
    bool doubleShift = false;
    bool fcitx = false;
};

Options readOptions();

class Ui : public QObject {
public:
    Ui();
    ~Ui() override;
    const Options &options() const { return current; }
    void showSettings();
    void notify(const QString &message);

    std::function<QString(const Options &)> apply;
    std::function<void(bool)> toggle;

private:
    Options current;
    std::unique_ptr<QDialog> dialog;
    QString save(const Options &next);
};
