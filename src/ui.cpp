#include "ui.h"

#include <KConfig>
#include <KConfigGroup>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusServiceWatcher>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QIcon>
#include <QKeySequenceEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace {

QString startupPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/autostart/keyflip.desktop");
}

bool setAutostart(bool enabled)
{
    KConfig file(startupPath(), KConfig::SimpleConfig);
    KConfigGroup entry(&file, "Desktop Entry");
    if (enabled) {
        // Quote one Desktop Entry Exec argument. KConfig handles the file's own escaping.
        QString exe = QCoreApplication::applicationFilePath();
        exe.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$")
            .replace("`", "\\`").replace("%", "%%");
        entry.writeEntry("Type", "Application");
        entry.writeEntry("Name", "KeyFlip");
        entry.writeEntry("Icon", "input-keyboard");
        entry.writeEntry("Exec", "\"" + exe + "\"");
    }
    entry.writeEntry("Hidden", !enabled);
    return file.sync();
}

} // namespace

Options readOptions()
{
    Options options;
    KConfig file("keyfliprc", KConfig::SimpleConfig);
    KConfigGroup group(&file, "General");
    auto readShortcut = [&group](const char *key, QKeySequence &sequence) {
        sequence = QKeySequence::fromString(group.readEntry(key, sequence.toString()));
    };
    readShortcut("Word", options.word);
    readShortcut("Selection", options.selection);
    readShortcut("LetterCase", options.letterCase);
    options.cycle = group.readEntry("Cycle", options.cycle);
    options.switchLayout = group.readEntry("SwitchLayout", options.switchLayout);
    options.reselect = group.readEntry("Reselect", options.reselect);

    options.extraX11 = group.readEntry("ExtraX11", options.extraX11);
    options.punctuation = group.readEntry("Punctuation", options.punctuation);
    options.doubleShift = group.readEntry("DoubleShift", options.doubleShift);
    options.fcitx = group.readEntry("Fcitx", options.fcitx);
    KConfig startup(startupPath(), KConfig::SimpleConfig);
    KConfigGroup entry(&startup, "Desktop Entry");
    options.autostart = entry.hasKey("Exec") && !entry.readEntry("Hidden", false);
    return options;
}

namespace {
bool writeOptions(const Options &options)
{
    KConfig file("keyfliprc", KConfig::SimpleConfig);
    KConfigGroup group(&file, "General");
    group.writeEntry("Word", options.word.toString());
    group.writeEntry("Selection", options.selection.toString());
    group.writeEntry("LetterCase", options.letterCase.toString());
    group.writeEntry("Cycle", options.cycle);
    group.writeEntry("SwitchLayout", options.switchLayout);
    group.writeEntry("Reselect", options.reselect);
    group.writeEntry("ExtraX11", options.extraX11);
    group.writeEntry("Punctuation", options.punctuation);
    group.writeEntry("DoubleShift", options.doubleShift);
    group.writeEntry("Fcitx", options.fcitx);
    return file.sync();
}

// Plasma dispatches right clicks to ContextMenu when there is no exported DBusMenu.
// KStatusNotifierItem binds that call to a QMenu, while KeyFlip opens a dialog.
class Tray final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Category READ category CONSTANT)
    Q_PROPERTY(QString Id READ id CONSTANT)
    Q_PROPERTY(QString Status READ status CONSTANT)
    Q_PROPERTY(QString Title READ title)
    Q_PROPERTY(QString IconName READ iconName)
    Q_PROPERTY(bool ItemIsMenu READ itemIsMenu CONSTANT)

public:
    explicit Tray(Ui *ui) : QObject(ui), owner(ui)
    {
        auto *pause = menu.addAction("Приостановить");
        pause->setCheckable(true);
        connect(pause, &QAction::toggled, this, [this](bool paused) {
            enabled = !paused;
            if (owner->toggle)
                owner->toggle(enabled);
            Q_EMIT NewIcon();
            Q_EMIT NewTitle();
        });
        menu.addAction(QIcon::fromTheme("configure"), "Настройки…", owner, &Ui::showSettings);
        menu.addSeparator();
        menu.addAction(QIcon::fromTheme("application-exit"), "Выход", qApp, &QCoreApplication::quit);

        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject("/StatusNotifierItem", this, QDBusConnection::ExportAllContents)) {
            qWarning("KeyFlip: could not export StatusNotifierItem");
            return;
        }
        const QString service = "org.kde.StatusNotifierWatcher";
        auto *watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForRegistration, this);
        auto registerItem = [service, bus] {
            auto msg = QDBusMessage::createMethodCall(service, "/StatusNotifierWatcher", service,
                                                      "RegisterStatusNotifierItem");
            msg << QStringLiteral("/StatusNotifierItem");
            bus.asyncCall(msg);
        };
        connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, registerItem);
        registerItem();
    }

    QString category() const { return "ApplicationStatus"; }
    QString id() const { return "keyflip"; }
    QString status() const { return "Active"; }
    QString title() const { return enabled ? "KeyFlip" : "KeyFlip (приостановлено)"; }
    QString iconName() const { return enabled ? "input-keyboard" : "media-playback-pause"; }
    bool itemIsMenu() const { return false; }

public Q_SLOTS:
    void Activate(int x, int y) { menu.popup(QPoint(x, y)); }
    void ContextMenu(int, int) { owner->showSettings(); }
    void SecondaryActivate(int, int) { owner->showSettings(); }

Q_SIGNALS:
    void NewTitle();
    void NewIcon();

private:
    Ui *owner;
    QMenu menu;
    bool enabled = true;
};

} // namespace

Ui::Ui() : current(readOptions())
{
    QApplication::setQuitOnLastWindowClosed(false);
    QApplication::setWindowIcon(QIcon::fromTheme("input-keyboard"));
    new Tray(this);
}

Ui::~Ui() = default;

void Ui::notify(const QString &message)
{
    auto msg = QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                              "org.freedesktop.Notifications", "Notify");
    msg << QStringLiteral("KeyFlip") << uint(0) << QStringLiteral("input-keyboard")
        << QStringLiteral("KeyFlip") << message.toHtmlEscaped() << QStringList() << QVariantMap() << -1;
    QDBusConnection::sessionBus().asyncCall(msg);
}

QString Ui::save(const Options &next)
{
    if (next.word.count() != 1 || next.selection.count() != 1 || next.letterCase.count() != 1)
        return "Задайте по одному сочетанию клавиш для каждого действия.";
    if (next.word == next.selection || next.word == next.letterCase || next.selection == next.letterCase)
        return "Для разных действий нужны разные сочетания клавиш.";

    if (apply) {
        const QString error = apply(next);
        if (!error.isEmpty())
            return error;
    }
    const bool changeStartup = next.autostart != current.autostart;
    QString error;
    if (changeStartup && !setAutostart(next.autostart)) {
        error = "Не удалось изменить параметры автозапуска.";
    } else if (!writeOptions(next)) {
        error = "Не удалось сохранить настройки в keyfliprc.";
        if (changeStartup && !setAutostart(current.autostart))
            error += "\nНе удалось вернуть прежние параметры автозапуска.";
    }
    if (!error.isEmpty()) {
        if (apply) {
            const QString rollback = apply(current);
            if (!rollback.isEmpty())
                error += "\nНе удалось вернуть прежние сочетания клавиш. " + rollback;
        }
        return error;
    }
    current = next;
    return {};
}

void Ui::showSettings()
{
    if (dialog && dialog->isVisible()) {
        dialog->showNormal();
        dialog->raise();
        dialog->activateWindow();
        return;
    }
    dialog = std::make_unique<QDialog>();
    auto *window = dialog.get();
    window->setWindowTitle("Настройки KeyFlip");
    auto *layout = new QVBoxLayout(window);

    auto *keys = new QGroupBox("Глобальные сочетания клавиш");
    auto *form = new QFormLayout(keys);
    auto shortcut = [form](const QString &label) {
        auto *edit = new QKeySequenceEdit;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        edit->setMaximumSequenceLength(1);
#endif
        form->addRow(label, edit);
        return edit;
    };
    auto *word = shortcut("Исправить последнее слово");
    auto *selection = shortcut("Исправить выделенный текст");
    auto *letterCase = shortcut("Сменить регистр слова или выделения");
    auto *doubleShift = new QCheckBox("Исправлять слово двойным нажатием Shift");
    doubleShift->setToolTip("Два коротких нажатия за 400 мс. В Wayland нужен модуль KeyFlip для Fcitx5.");
    form->addRow(doubleShift);
    layout->addWidget(keys);

    auto *behavior = new QGroupBox("Обработка текста");
    auto *checks = new QVBoxLayout(behavior);
    auto *cycle = new QCheckBox("Менять регистр по кругу");
    cycle->setToolTip("Если отключено, каждая строчная буква станет прописной, и наоборот.");
    auto *switchLayout = new QCheckBox("Переключать раскладку после исправления");
    auto *reselect = new QCheckBox("Сохранять выделение после обработки");
    auto *punctuation = new QCheckBox("Уточнять точки и запятые в конце слова по словарю");
    punctuation->setToolTip("Только при исправлении слова вручную. Нужен русский словарь Hunspell.");
    auto *fcitx = new QCheckBox("Использовать Fcitx5 для недоступных полей");
    fcitx->setToolTip("Нужен модуль KeyFlip для Fcitx5 и поддержка текста вокруг курсора в приложении.");
    auto *extraX11 = new QCheckBox("Пробовать в других приложениях X11 без AT-SPI");
    extraX11->setToolTip("Только для текстовых полей. KeyFlip проверяет выделение через буфер обмена. "
                         "В других окнах горячие клавиши могут вызвать постороннее действие.");
    checks->addWidget(cycle);
    checks->addWidget(switchLayout);
    checks->addWidget(reselect);
    checks->addWidget(punctuation);
    checks->addWidget(fcitx);
    checks->addWidget(extraX11);
    extraX11->setVisible(QGuiApplication::platformName() == "xcb"
                         && qEnvironmentVariable("XDG_SESSION_TYPE") != "wayland");
    layout->addWidget(behavior);
    auto *autostart = new QCheckBox("Запускать KeyFlip при входе в систему");
    layout->addWidget(autostart);

    auto fill = [=](const Options &values) {
        word->setKeySequence(values.word);
        selection->setKeySequence(values.selection);
        letterCase->setKeySequence(values.letterCase);
        cycle->setChecked(values.cycle);
        switchLayout->setChecked(values.switchLayout);
        reselect->setChecked(values.reselect);
        autostart->setChecked(values.autostart);
        extraX11->setChecked(values.extraX11);
        punctuation->setChecked(values.punctuation);
        doubleShift->setChecked(values.doubleShift);
        fcitx->setChecked(values.fcitx);
    };
    fill(current);

    using Buttons = QDialogButtonBox;
    auto *buttons = new Buttons(Buttons::RestoreDefaults | Buttons::Save | Buttons::Cancel);
    buttons->button(Buttons::RestoreDefaults)->setText("По умолчанию");
    buttons->button(Buttons::Save)->setText("Сохранить");
    buttons->button(Buttons::Cancel)->setText("Отмена");
    layout->addWidget(buttons);
    connect(buttons->button(Buttons::RestoreDefaults), &QPushButton::clicked, window,
            [fill] { fill(Options{}); });
    connect(buttons, &Buttons::rejected, window, &QDialog::reject);
    connect(buttons, &Buttons::accepted, window, [=, this] {
        Options next{word->keySequence(), selection->keySequence(), letterCase->keySequence(),
                     cycle->isChecked(), switchLayout->isChecked(), reselect->isChecked(),
                     autostart->isChecked(), extraX11->isChecked(), punctuation->isChecked(),
                     doubleShift->isChecked(), fcitx->isChecked()};
        const QString error = save(next);
        if (error.isEmpty())
            window->accept();
        else
            QMessageBox::warning(window, "Настройки KeyFlip", error);
    });
    window->show();
}

#include "ui.moc"
