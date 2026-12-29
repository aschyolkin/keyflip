#pragma once

#include <QKeySequence>
#include <QObject>
#include <QStringList>

#include <functional>
#include <memory>

class QDialog;
class QPlainTextEdit;

struct Options {
    QKeySequence word{QStringLiteral("Pause")};
    QKeySequence selection{QStringLiteral("Ctrl+Pause")};
    QKeySequence letterCase{QStringLiteral("Shift+Pause")};
    bool cycle = true;
    bool switchLayout = true;
    bool reselect = true;
    bool autostart = false;
    bool extraX11 = false;
    bool terminalMode = false;
    bool punctuation = true;
    bool doubleShift = false;
    bool fcitx = false;
    QKeySequence translit;
    bool tracking = false;
    QStringList excluded;
    bool undoSelection = true;
};

Options readOptions();

class Ui : public QObject {
public:
    Ui();
    ~Ui() override;
    const Options &options() const { return current; }
    void showSettings();
    void showDiagnostics();
    void toggleExclusion(const QString &app);
    void notify(const QString &message);

    std::function<QString(const Options &)> apply;
    std::function<void(bool)> toggle;
    std::function<QString()> program;
    std::function<QString()> diagnostics;

private:
    Options current;
    std::unique_ptr<QDialog> dialog;
    QPlainTextEdit *exclusions = nullptr;
    QString save(const Options &next);
};
