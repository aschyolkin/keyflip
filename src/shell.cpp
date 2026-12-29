#include "shell.h"
#include "desktop.h"
#include "access.h"

#include <QDBusInterface>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QElapsedTimer>
#include <QThread>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {
// Konsole may share a process between windows. Never guess which window is active.
struct Session {
    QString service, path;
    int shell = -1, foreground = -1;
    bool operator==(const Session &) const = default;
};

Session currentSession(int pid)
{
    QString service = "org.kde.konsole-" + QString::number(pid);
    auto *bus = QDBusConnection::sessionBus().interface();
    if (!bus)
        return {};
    if (bus->servicePid(service).value() != uint(pid)) {
        service = "org.kde.konsole";
        if (bus->servicePid(service).value() != uint(pid))
            return {};
    }
    QDBusInterface windows(service, "/Windows", "org.freedesktop.DBus.Introspectable");
    QDBusReply<QString> xml = windows.call("Introspect");
    if (!xml.isValid())
        return {};
    QXmlStreamReader reader(xml.value());
    QString id;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("node")) {
            const QString name = reader.attributes().value("name").toString();
            if (name.toInt() <= 0)
                continue;
            if (!id.isEmpty())
                return {};
            id = name;
        }
    }
    if (id.isEmpty())
        return {};
    QDBusInterface window(service, "/Windows/" + id, "org.kde.konsole.Window");
    QDBusReply<int> tab = window.call("currentSession");
    if (!tab.isValid() || tab.value() <= 0)
        return {};
    const auto path = "/Sessions/" + QString::number(tab.value());
    QDBusInterface session(service, path, "org.kde.konsole.Session");
    QDBusReply<int> process = session.call("processId");
    QDBusReply<int> foreground = session.call("foregroundProcessId");
    if (!process.isValid() || process.value() <= 0 || !foreground.isValid())
        return {};
    return {service, path, process.value(), foreground.value()};
}

// Check the local tty only. SSH uses raw mode even during a remote password prompt.
int clientColumns(int pid)
{
    const auto path = QFile::encodeName("/proc/" + QString::number(pid) + "/fd/0");
    const int fd = open(path.constData(), O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return 0;
    termios mode{};
    winsize size{};
    const bool ok = tcgetattr(fd, &mode) == 0 && !(mode.c_lflag & (ICANON | ECHO))
        && ioctl(fd, TIOCGWINSZ, &size) == 0;
    close(fd);
    return ok ? size.ws_col : 0;
}

QString clientMarker(int pid)
{
    const auto proc = "/proc/" + QString::number(pid);
    const auto exe = QFile::symLinkTarget(proc + "/exe");
    QFile comm(proc + "/comm");
    if (!comm.open(QIODevice::ReadOnly))
        return {};
    const auto name = comm.readLine().trimmed();
    if (name == "codex" && exe.endsWith("/codex"))
        return QStringLiteral("› ");
    if (name == "opencode" && exe.endsWith("/opencode"))
        return QStringLiteral("┃  ");
    if (name == "claude" && (exe.endsWith("/claude") || exe.contains("/claude/versions/")))
        return QStringLiteral("❯\u00a0");
    return {};
}

bool terminalClient(int pid)
{
    if (pid <= 0)
        return false;
    const auto path = QFile::symLinkTarget("/proc/" + QString::number(pid) + "/exe");
    const auto name = QFileInfo(path).fileName();
    return name == "bash" || name == "ssh" || name == "docker" || name == "kubectl" || name == "tmux";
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
    QByteArray token = command == Command::LetterCase && !options.cycle ? "invert" : commandName(command);
    token += options.switchLayout ? " switch" : " keep";
    token += options.reselect ? " select" : " collapse";
    token += current == Language::RU ? " ru" : " us";
    token += options.undoSelection && selectionOnly(command) ? " undo\n" : "\n";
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

QString sendToKonsole(int terminal, const std::function<bool()> &focused, Command command,
                      const Options &options, const Transform &transform, Access &access, Desktop &desktop)
{
    if (terminal <= 0 || !focused())
        return {};
    const auto session = currentSession(terminal);
    const auto active = [&] { return focused() && currentSession(terminal) == session; };
    const int pid = session.foreground;
    const auto marker = pid > 0 ? clientMarker(pid) : QString();
    const bool shell = marker.isEmpty();
    if (shell) {
        if ((pid <= 0 || pid == session.shell)
            && writeZle(session.shell, active, command, options, desktop.current()))
            return {};
        if (!options.terminalMode || !terminalClient(pid)) {
            if (pid <= 0 || pid == session.shell)
                return "В активной вкладке нет обработчика KeyFlip. Проверьте настройки Konsole в KeyFlip.";
            return "KeyFlip не поддерживает активную программу в Konsole.";
        }
    }
    if (selectionOnly(command))
        return "В строке запроса используйте исправление слова без выделения.";
    if (access.terminalPid() != terminal)
        access.focus(true, terminal);
    const auto unavailable = QStringLiteral("Не удалось проверить строку запроса в Konsole. Проверьте фокус и положение курсора.");
    if (access.terminalPid() != terminal)
        return unavailable;
    const int columns = clientColumns(pid);
    const auto prefix = access.terminalPrefix(columns);
    const auto &line = prefix.second;
    QString word;
    if (shell) {
        word = Transform::terminalWord(line);
    } else {
        int start = 0;
        while (start < line.size() && line.at(start) == ' ')
            ++start;
        if (!line.mid(start).startsWith(marker))
            return unavailable;
        word = Transform::lastWord(line.mid(start + marker.size()));
    }
    if (word.isEmpty())
        return {};
    // One DEL per cell. Reject control codes, combining marks and wide glyphs.
    if (word.size() > 256)
        return unavailable;
    for (QChar c : word)
        if (!(c >= ' ' && c <= '~') && !(c >= u'А' && c <= u'я') && c != u'Ё' && c != u'ё'
            && !(shell && c == u'№'))
            return unavailable;
    auto key = QStringLiteral("konsole:%1:%2:%3:%4")
        .arg(pid).arg(session.path).arg(prefix.first).arg(line.size());
    if (shell)
        key += QStringLiteral(":%1:%2").arg(terminal).arg(qHash(line.left(line.size() - word.size())));
    const auto change = command == Command::LetterCase
        ? Change{Transform::letterCase(word, options.cycle)}
        : desktop.repeat.next(transform, key, word, desktop.current(), options.punctuation);
    if (change.text == word)
        return {};

    QDBusInterface tab(session.service, session.path, "org.kde.konsole.Session");
    if (!tab.isValid() || !active() || clientColumns(pid) != columns ||
        (shell && !terminalClient(pid)) || access.terminalPrefix(columns) != prefix)
        return unavailable;
    // A single message to the pinned tab, without Enter or the system clipboard.
    // Shell line editors may not have enabled bracketed paste.
    const auto keys = QString(word.size(), QChar(0x7f)) +
        (shell ? change.text : "\x1b[200~" + change.text + "\x1b[201~");
    QDBusReply<void> sent = tab.call("sendText", keys);
    // A read-only tab can acknowledge sendText without changing the draft.
    // Wait for the client's redraw before switching layouts or handling repeats.
    const auto expected = line.left(line.size() - word.size()) + change.text;
    QElapsedTimer timer;
    timer.start();
    while (sent.isValid() && timer.elapsed() < (shell ? 1200 : 450)) {
        QThread::msleep(15);
        const auto result = access.terminalPrefix(columns);
        if (result.first != prefix.first || result.second != expected)
            continue;
        if (shell && (!active() || !access.stillFocused()))
            return unavailable;
        if (command == Command::Word) {
            // Only retain a terminal pair when navigation and focus are observable.
            if (!shell)
                desktop.repeat.remember(key, word, change);
            else if (isNativeX11() && access.available())
                desktop.repeat.remember(key, word, change, Repeat::Scope::Terminal);
        }
        if (options.switchLayout && change.target != Language::Unknown && active() && access.stillFocused()
            && !desktop.switchTo(change.target))
            return "Не удалось сменить раскладку. Проверьте US и RU в KDE.";
        return {};
    }
    return "Не удалось подтвердить замену. Проверьте текст в Konsole.";
}

int terminalCommand(const QStringList &arguments)
{
    if (arguments.size() != 4 && arguments.size() != 5)
        return 2;
    const auto command = parseCommand(arguments.at(2));
    const int pid = arguments.at(3).toInt();
    if (pid <= 0 || !command)
        return 2;
    const auto options = readOptions();
    if (Transform::excluded(options.excluded, arguments.value(4, "code")))
        return 0;
    const auto isShell = [pid] {
        QFile comm("/proc/" + QString::number(pid) + "/comm");
        return comm.open(QIODevice::ReadOnly) && comm.readLine().trimmed() == "zsh";
    };
    return writeZle(pid, isShell, *command, options, filterLayout()) ? 0 : 1;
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
        const auto language = editor ? filterLayout() : hint;
        if (op == "word") {
            const bool punctuation = editor ? options.punctuation : readOptions().punctuation;
            change = Transform().word(text, language, punctuation);
        } else {
            change = Transform().layout(text, language);
        }
    } else if (op == "translit")
        change.text = Transform::transliterate(text);
    else if (op == "case" || op == "invert")
        change.text = Transform::letterCase(text, editor ? options.cycle : op == "case");
    else
        return 2;
    if (editor) {
        const auto bytes = QJsonDocument(QJsonObject{
            {"text", change.text},
            {"target", change.target == Language::RU ? "ru" : "us"},
            {"switchLayout", options.switchLayout && change.target != Language::Unknown},
            {"reselect", options.reselect},
            {"undoSelection", options.undoSelection},
            {"excluded", QJsonArray::fromStringList(options.excluded)}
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
