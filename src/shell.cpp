#include "shell.h"
#include "desktop.h"

#include <QDBusInterface>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
// Konsole may share a process between windows. Never guess which window is active.
int currentShell(int pid)
{
    QString service = "org.kde.konsole-" + QString::number(pid);
    auto *bus = QDBusConnection::sessionBus().interface();
    if (!bus)
        return -1;
    if (bus->servicePid(service).value() != uint(pid)) {
        service = "org.kde.konsole";
        if (bus->servicePid(service).value() != uint(pid))
            return -1;
    }
    QDBusInterface windows(service, "/Windows", "org.freedesktop.DBus.Introspectable");
    QDBusReply<QString> xml = windows.call("Introspect");
    if (!xml.isValid())
        return -1;
    QXmlStreamReader reader(xml.value());
    QString id;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("node")) {
            const QString name = reader.attributes().value("name").toString();
            if (name.toInt() <= 0)
                continue;
            if (!id.isEmpty())
                return -1;
            id = name;
        }
    }
    if (id.isEmpty())
        return -1;
    QDBusInterface window(service, "/Windows/" + id, "org.kde.konsole.Window");
    QDBusReply<int> tab = window.call("currentSession");
    if (!tab.isValid() || tab.value() <= 0)
        return -1;
    QDBusInterface session(service, "/Sessions/" + QString::number(tab.value()), "org.kde.konsole.Session");
    QDBusReply<int> process = session.call("processId");
    QDBusReply<int> foreground = session.call("foregroundProcessId");
    if (!process.isValid() || !foreground.isValid()
        || (foreground.value() > 0 && foreground.value() != process.value()))
        return -1;
    return process.value();
}

bool writeZle(int pid, const std::function<bool()> &focused, Command command,
              const Options &options, Language current, int lens = 0)
{
    if (pid <= 0)
        return false;
    const auto dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        return false;
    const auto prefix = lens > 0 ? "/keyflip-lens-" + QString::number(lens) + "-" : QString("/keyflip-zle-");
    const auto name = QFile::encodeName(dir + prefix + QString::number(pid));
    const int fd = open(name.constData(), O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return false;
    struct stat info{};
    QByteArray token = command == Command::Selection ? "selection" : "word";
    if (command == Command::LetterCase)
        token = options.cycle ? "case" : "invert";
    token += options.switchLayout ? " switch" : " keep";
    token += options.reselect ? " select" : " collapse";
    token += current == Language::RU ? " ru\n" : " us\n";
    const bool ok = fstat(fd, &info) == 0 && S_ISFIFO(info.st_mode) && info.st_uid == getuid()
        && !(info.st_mode & 0077) && focused()
        && write(fd, token.constData(), token.size()) == token.size();
    close(fd);
    return ok;
}

} // namespace

std::optional<bool> sendToLensZsh(int parent, const std::function<bool()> &focused,
                                   Command command, const Options &options, Language current)
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (parent <= 0 || runtime.isEmpty())
        return std::nullopt;
    const auto prefix = "keyflip-lens-" + QString::number(parent) + "-";
    const auto names = QDir(runtime).entryList({prefix + "*"}, QDir::System | QDir::NoSymLinks);
    int target = 0;
    for (const auto &name : names) {
        const int pid = name.mid(prefix.size()).toInt();
        if (pid <= 0)
            continue;
        QFile status("/proc/" + QString::number(pid) + "/status");
        if (!status.open(QIODevice::ReadOnly))
            continue;
        const auto lines = status.readAll().split('\n');
        if (!lines.contains("Name:\tzsh") || !lines.contains("PPid:\t" + QByteArray::number(parent)))
            continue;
        if (target)
            return false;
        target = pid;
    }
    if (!target)
        return std::nullopt;
    return writeZle(target, focused, command, options, current, parent);
}

bool sendToZsh(int terminal, const std::function<bool()> &focused, Command command,
               const Options &options, Language current)
{
    if (terminal <= 0 || !focused())
        return false;
    const auto pid = currentShell(terminal);
    return writeZle(pid, [&] { return focused() && currentShell(terminal) == pid; },
                    command, options, current);
}

int terminalCommand(const QStringList &arguments)
{
    if (arguments.size() != 4)
        return 2;
    const auto op = arguments.at(2);
    const int pid = arguments.at(3).toInt();
    if (pid <= 0 || (op != "word" && op != "selection" && op != "case"))
        return 2;
    const auto command = op == "word" ? Command::Word :
        op == "selection" ? Command::Selection : Command::LetterCase;
    const auto isShell = [pid] {
        QFile comm("/proc/" + QString::number(pid) + "/comm");
        return comm.open(QIODevice::ReadOnly) && comm.readLine().trimmed() == "zsh";
    };
    return writeZle(pid, isShell, command, readOptions(), filterLayout()) ? 0 : 1;
}

// Input and output use pipes so command contents never appear in argv.
int filterText(const QStringList &arguments)
{
    if (arguments.size() < 3)
        return 2;
    const auto op = arguments.at(2);
    const bool editor = arguments.at(1) == "--editor";
    const auto options = editor ? readOptions() : Options{};
    QFile input, output;
    if (!input.open(stdin, QIODevice::ReadOnly) || !output.open(stdout, QIODevice::WriteOnly))
        return 1;
    const auto raw = input.readAll();
    const auto text = QString::fromUtf8(raw);
    if (text.toUtf8() != raw || text.contains(QChar::Null))
        return 1;
    Change change;
    if (op == "word" || op == "selection") {
        const auto hint = arguments.contains("--ru") ? Language::RU : Language::US;
        change = Transform().layout(text, editor ? filterLayout() : hint);
    } else if (op == "case" || op == "invert")
        change.text = Transform::letterCase(text, editor ? options.cycle : op == "case");
    else
        return 2;
    if (editor) {
        const auto bytes = QJsonDocument(QJsonObject{
            {"text", change.text},
            {"target", change.target == Language::RU ? "ru" : "us"},
            {"switchLayout", options.switchLayout && change.target != Language::Unknown},
            {"reselect", options.reselect}
        }).toJson(QJsonDocument::Compact);
        return output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
    }
    auto bytes = change.text.toUtf8();
    // The ZLE widget needs the actual target to restore the previous layout
    // even if the next press was queued before this one finished switching.
    if (op == "word" && arguments.contains("--report-layout"))
        bytes.prepend(change.target == Language::RU ? "ru" : "us");
    if (output.write(bytes) != bytes.size() || !output.flush())
        return 1;
    if (change.text != text && change.target != Language::Unknown && arguments.value(3) == "--switch")
        return switchFilterLayout(change.target) ? 0 : 3;
    return 0;
}
