#pragma once

#include <QString>
#include <functional>
#include <memory>

class Access {
public:
    enum class Status { Unavailable, Protected, ReadOnly, Editable, Terminal };

    explicit Access(std::function<void()> focusChanged);
    ~Access();

    // Pin one target for the entire operation, including any asynchronous paste.
    Status focus(bool search = true, int konsolePid = 0);
    int terminalPid() const;
    struct TerminalPrefix {
        int caret = -1;
        QString line;
        int selectionStart = -1, selectionEnd = -1; // Half-open, relative to line.
        bool operator==(const TerminalPrefix &) const = default;
    };
    TerminalPrefix terminalPrefix(int columns, bool withSelection = false);
    bool stillFocused();
    bool canReplace() const;
    QString repeatKey() const;
    QString resultKey(const QString &replacement) const;
    QString program() const;
    bool available() const;
    void watchEdit(bool enable);

    // Pass the QString::size() of the suffix returned from before().
    QString before(int maxChars);
    bool selectBefore(int chars);
    bool beforeUnchanged();
    bool suffixSelected(int chars);
    QString selected();
    void forgetText();

    // Requires the selection recorded by selected() or selectBefore(). A failed
    // request may already have reached the application. Never retry by pasting.
    bool replace(const QString &text, bool reselect);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
