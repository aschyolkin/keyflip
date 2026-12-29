#include "ui.h"
#include "desktop.h"
#include "transform.h"

#include <KConfig>
#include <KConfigGroup>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusServiceWatcher>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QStyle>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtEndian>

#include <utility>

// StatusNotifierItem.IconPixmap has D-Bus signature a(iiay).
struct TrayImage {
    int width = 0;
    int height = 0;
    QByteArray argb;
};
Q_DECLARE_METATYPE(TrayImage)
using TrayImages = QList<TrayImage>;

static QDBusArgument &operator<<(QDBusArgument &arg, const TrayImage &image)
{
    arg.beginStructure();
    arg << image.width << image.height << image.argb;
    arg.endStructure();
    return arg;
}

static const QDBusArgument &operator>>(const QDBusArgument &arg, TrayImage &image)
{
    arg.beginStructure();
    arg >> image.width >> image.height >> image.argb;
    arg.endStructure();
    return arg;
}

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
        entry.writeEntry("Icon", "keyflip");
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
    readShortcut("Translit", options.translit);
    options.cycle = group.readEntry("Cycle", options.cycle);
    options.switchLayout = group.readEntry("SwitchLayout", options.switchLayout);
    options.reselect = group.readEntry("Reselect", options.reselect);
    options.undoSelection = group.readEntry("UndoSelection", options.undoSelection);

    options.extraX11 = group.readEntry("ExtraX11", options.extraX11);
    options.terminalMode = group.readEntry("TerminalMode", options.terminalMode);
    options.punctuation = group.readEntry("Punctuation", options.punctuation);
    options.doubleShift = group.readEntry("DoubleShift", options.doubleShift);
    options.fcitx = group.readEntry("Fcitx", options.fcitx);
    options.tracking = options.fcitx && group.readEntry("Tracking", options.tracking);
    options.excluded = group.readEntry("Excluded", QStringList{});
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
    group.writeEntry("Translit", options.translit.toString());
    group.writeEntry("Cycle", options.cycle);
    group.writeEntry("SwitchLayout", options.switchLayout);
    group.writeEntry("Reselect", options.reselect);
    group.writeEntry("UndoSelection", options.undoSelection);
    group.writeEntry("ExtraX11", options.extraX11);
    group.writeEntry("TerminalMode", options.terminalMode);
    group.writeEntry("Punctuation", options.punctuation);
    group.writeEntry("DoubleShift", options.doubleShift);
    group.writeEntry("Fcitx", options.fcitx);
    group.writeEntry("Tracking", options.tracking);
    group.writeEntry("Excluded", options.excluded);
    return file.sync();
}

QStringList excludedApps(const QPlainTextEdit *editor)
{
    QStringList apps;
    const auto lines = editor->toPlainText().split('\n');
    for (const auto &line : lines) {
        const auto app = line.trimmed();
        if (!app.isEmpty() && !apps.contains(app, Qt::CaseInsensitive))
            apps << app;
    }
    return apps;
}

void setExcluded(QStringList &apps, const QString &app, bool exclude)
{
    if (exclude) {
        if (!Transform::excluded(apps, app))
            apps << app;
    } else {
        for (auto it = apps.begin(); it != apps.end();) {
            if (Transform::excluded({*it}, app))
                it = apps.erase(it);
            else
                ++it;
        }
    }
}

// A Plasma style can override the application palette for the panel.
static bool darkPanel()
{
    KConfig plasma("plasmarc", KConfig::NoGlobals);
    const auto theme = KConfigGroup(&plasma, "Theme").readEntry("name", QStringLiteral("default"));
    const auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
        QStringLiteral("plasma/desktoptheme/%1/colors").arg(theme));
    if (!path.isEmpty()) {
        KConfig colors(path, KConfig::SimpleConfig);
        const auto rgb = KConfigGroup(&colors, "Colors:Window").readEntry("BackgroundNormal", QList<int>{});
        if (rgb.size() >= 3)
            return qGray(rgb[0], rgb[1], rgb[2]) < 128;
    }
    return qGray(QApplication::palette().window().color().rgb()) < 128;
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
    Q_PROPERTY(TrayImages IconPixmap READ iconPixmap)
    Q_PROPERTY(bool ItemIsMenu READ itemIsMenu CONSTANT)

public:
    explicit Tray(Ui *ui) : QObject(ui), owner(ui)
    {
        qRegisterMetaType<TrayImages>("TrayImages");
        qDBusRegisterMetaType<TrayImage>();
        qDBusRegisterMetaType<TrayImages>();
        menu.installEventFilter(this);
        // Plasma 5 can replace plasmarc without sending a KConfig notification.
        connect(&styleWatcher, &QFileSystemWatcher::fileChanged, this, &Tray::updateTheme);
        connect(&styleWatcher, &QFileSystemWatcher::directoryChanged, this, &Tray::updateTheme);
        updateTheme();
        auto *pause = menu.addAction("Приостановить");
        pause->setCheckable(true);
        connect(pause, &QAction::toggled, this, [this](bool paused) {
            enabled = !paused;
            if (owner->toggle)
                owner->toggle(enabled);
            updateIcon();
            Q_EMIT NewTitle();
        });
        exclusion = menu.addAction(QString());
        connect(exclusion, &QAction::triggered, this, [this] {
            owner->toggleExclusion(exclusion->data().toString());
        });
        menu.addSeparator();
        menu.addAction(QIcon::fromTheme("configure"), "Настройки…", owner, &Ui::showSettings);
        menu.addAction(QIcon::fromTheme("dialog-information"), "Диагностика…", owner, &Ui::showDiagnostics);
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
    // Plasma may prefer a stale theme lookup over a valid IconPixmap.
    QString iconName() const { return images.isEmpty() ? iconKey : QString(); }
    TrayImages iconPixmap() const { return images; }
    bool itemIsMenu() const { return false; }

public Q_SLOTS:
    void Activate(int x, int y)
    {
        // Opening the menu can take focus away from the target.
        const QString app = owner->program ? owner->program().trimmed() : QString();
        exclusion->setData(app);
        exclusion->setEnabled(!app.isEmpty() && !app.contains('\n') && !app.contains('\r'));
        if (exclusion->isEnabled()) {
            const auto label = Transform::excluded(owner->options().excluded, app)
                ? QStringLiteral("Убрать «%1» из исключений") : QStringLiteral("Исключить «%1»");
            exclusion->setText(label.arg(QString(app).replace("&", "&&")));
        } else {
            exclusion->setText("Активная программа не определена");
        }
        menu.popup(QPoint(x, y));
    }
    void ContextMenu(int, int) { owner->showSettings(); }
    void SecondaryActivate(int, int) { owner->showSettings(); }

Q_SIGNALS:
    void NewTitle();
    void NewIcon();

private:
    void updateIcon()
    {
        iconKey = enabled ? QStringLiteral("keyflip") : QStringLiteral("keyflip-paused");
        if (dark)
            iconKey += QStringLiteral("-dark");
        images.clear();
        const QString path = QStringLiteral(":/tray/%1.svg").arg(iconKey);
        for (const int size : {16, 22, 24, 32, 48, 64}) {
            QImageReader reader(path);
            reader.setScaledSize(QSize(size, size));
            const auto image = reader.read().convertToFormat(QImage::Format_ARGB32);
            if (image.size() != QSize(size, size)) {
                qWarning("KeyFlip: could not render %s: %s", qPrintable(path), qPrintable(reader.errorString()));
                break;
            }
            // The tray protocol uses network byte order, including on little-endian hosts.
            QByteArray pixels(size * size * 4, Qt::Uninitialized);
            qToBigEndian<quint32>(image.constBits(), size * size, pixels.data());
            images.append(TrayImage{size, size, pixels});
        }
        Q_EMIT NewIcon();
    }

    void updateTheme()
    {
        // Reattach after atomic replacement. Watch the directory only while the file is absent.
        if (styleWatcher.files().isEmpty()) {
            const auto dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
            if (styleWatcher.addPath(dir + "/plasmarc")) {
                if (!styleWatcher.directories().isEmpty())
                    styleWatcher.removePath(dir);
            } else if (styleWatcher.directories().isEmpty()) {
                styleWatcher.addPath(dir);
            }
        }
        const bool next = darkPanel();
        if (next != dark || iconKey.isEmpty()) {
            dark = next;
            updateIcon();
        }
    }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::ApplicationPaletteChange)
            updateTheme();
        return QObject::eventFilter(object, event);
    }

    Ui *owner;
    QFileSystemWatcher styleWatcher;
    QString iconKey;
    TrayImages images;
    bool dark = false;
    QMenu menu;
    QAction *exclusion;
    bool enabled = true;
};

} // namespace

Ui::Ui() : current(readOptions())
{
    QApplication::setQuitOnLastWindowClosed(false);
    QApplication::setWindowIcon(QIcon::fromTheme("keyflip"));
    new Tray(this);
}

Ui::~Ui() = default;

void Ui::showDiagnostics()
{
    QMessageBox info(QMessageBox::Information, "Диагностика KeyFlip", {}, QMessageBox::Ok,
                     dialog && dialog->isVisible() ? dialog.get() : nullptr);
    info.setTextFormat(Qt::PlainText);
    info.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    info.setText(diagnostics ? diagnostics() : QStringLiteral("Диагностика недоступна."));
    info.exec();
}

void Ui::toggleExclusion(const QString &app)
{
    if (app.isEmpty())
        return;
    Options next = current;
    const bool exclude = !Transform::excluded(current.excluded, app);
    setExcluded(next.excluded, app, exclude);
    const auto error = save(next);
    if (!error.isEmpty()) {
        notify(error);
        return;
    }
    // Keep unsaved changes in an open settings window.
    if (dialog && dialog->isVisible()) {
        auto draft = excludedApps(exclusions);
        setExcluded(draft, app, exclude);
        exclusions->setPlainText(draft.join('\n'));
    }
}

void Ui::notify(const QString &message)
{
    auto msg = QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                              "org.freedesktop.Notifications", "Notify");
    msg << QStringLiteral("KeyFlip") << uint(0) << QStringLiteral("keyflip")
        << QStringLiteral("KeyFlip") << message.toHtmlEscaped() << QStringList() << QVariantMap() << -1;
    QDBusConnection::sessionBus().asyncCall(msg);
}

QString Ui::save(const Options &next)
{
    QList<QKeySequence> shortcuts{next.word, next.selection, next.letterCase};
    if (!next.translit.isEmpty())
        shortcuts << next.translit;
    for (const auto &shortcut : std::as_const(shortcuts)) {
        if (shortcut.count() != 1)
            return "Для каждого действия задайте одно сочетание. Транслитерацию можно отключить.";
        if (shortcuts.count(shortcut) > 1)
            return "Для разных действий нужны разные сочетания клавиш.";
    }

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

    auto *tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto page = [tabs](const QString &title) {
        auto *widget = new QWidget;
        tabs->addTab(widget, title);
        return new QVBoxLayout(widget);
    };
    auto note = [](const QString &text) {
        auto *label = new QLabel(text);
        label->setWordWrap(true);
        return label;
    };

    auto *general = page("Основные");
    auto *keys = new QGroupBox("Глобальные сочетания клавиш");
    general->addWidget(keys);
    auto *form = new QFormLayout(keys);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto shortcut = [form](const QString &label, bool optional = false) {
        auto *edit = new QKeySequenceEdit;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        edit->setMaximumSequenceLength(1);
#endif
        if (optional) {
            auto *row = new QHBoxLayout;
            auto *clear = new QToolButton;
            clear->setIcon(QApplication::style()->standardIcon(QStyle::SP_LineEditClearButton));
            clear->setToolTip("Отключить транслитерацию по сочетанию клавиш");
            clear->setAccessibleName(clear->toolTip());
            connect(clear, &QToolButton::clicked, edit, &QKeySequenceEdit::clear);
            row->addWidget(edit);
            row->addWidget(clear);
            form->addRow(label, row);
        } else {
            form->addRow(label, edit);
        }
        return edit;
    };
    auto *word = shortcut("Исправить последнее слово");
    auto *selection = shortcut("Исправить выделенный текст");
    auto *letterCase = shortcut("Сменить регистр слова или выделения");
    auto *translit = shortcut("Транслитерировать выделение", true);
    translit->setToolTip("Сочетание необязательно. Кнопка справа удаляет его.");
    auto *doubleShift = new QCheckBox("Исправлять слово двойным нажатием Shift");
    doubleShift->setToolTip("Два коротких нажатия за 400 мс. В Wayland нужен модуль KeyFlip для Fcitx5.");
    form->addRow(doubleShift);
    auto *autostart = new QCheckBox("Запускать KeyFlip при входе в систему");
    general->addWidget(autostart);
    general->addStretch();

    auto *checks = page("Обработка текста");
    auto *cycle = new QCheckBox("Менять регистр по кругу");
    cycle->setToolTip("Если отключено, каждая строчная буква станет прописной, и наоборот.");
    auto *switchLayout = new QCheckBox("Переключать раскладку после исправления");
    auto *reselect = new QCheckBox("Сохранять выделение после обработки");
    auto *undoSelection = new QCheckBox("Повтором команды отменять правку без выделения");
    undoSelection->setToolTip("Если выделение пропало, повтор команды исправления выделения "
                              "вернёт исходный текст при совпадении результата у курсора.");
    auto *punctuation = new QCheckBox("Уточнять точки и запятые в конце слова по словарю");
    punctuation->setToolTip("Только при исправлении слова вручную. Нужен русский словарь Hunspell.");
    auto *fcitx = new QCheckBox("Использовать Fcitx5 для недоступных полей");
    fcitx->setToolTip("Нужен модуль KeyFlip для Fcitx5. Обычно он получает текст вокруг курсора от приложения.");
    auto *tracking = new QCheckBox("Отслеживать последнее слово через Fcitx5");
    connect(fcitx, &QCheckBox::toggled, tracking, [tracking](bool enabled) {
        tracking->setEnabled(enabled);
        if (!enabled)
            tracking->setChecked(false);
    });
    auto *extraX11 = new QCheckBox("Пробовать в других приложениях X11 без AT-SPI");
    extraX11->setToolTip("Только для текстовых полей. KeyFlip проверяет выделение через буфер обмена. "
                         "В других окнах горячие клавиши могут вызвать постороннее действие.");
    checks->addWidget(cycle);
    checks->addWidget(switchLayout);
    checks->addWidget(reselect);
    checks->addWidget(undoSelection);
    checks->addWidget(punctuation);
    auto *fallback = new QGroupBox("Резервные способы ввода");
    auto *methods = new QVBoxLayout(fallback);
    methods->addWidget(fcitx);
    methods->addWidget(tracking);
    methods->addWidget(note("При отслеживании модуль хранит в памяти одно набираемое слово. "
                            "Если приложение не пометило поле пароля, пароль тоже может попасть в память. "
                            "Если курсор сместится, модуль может заменить другой текст."));
    methods->addWidget(extraX11);
    extraX11->setVisible(isNativeX11());
    checks->addWidget(fallback);
    checks->addStretch();

    auto *terminal = page("Konsole");
    auto *terminalMode = new QCheckBox("Исправлять видимое слово в Bash, SSH, Docker, kubectl и tmux");
    terminal->addWidget(terminalMode);
    terminal->addWidget(note("Только в Konsole, когда видны приглашение оболочки и слово перед курсором. "
                             "Доступны исправление слова и смена регистра. Для zsh остаётся виджет ZLE."));
    terminal->addWidget(note("KeyFlip читает строку по горячей клавише через AT-SPI. "
                             "Для повтора в X11 исправленное слово и его исходный вариант "
                             "остаются в памяти до 10 секунд."));
    terminal->addWidget(note("Не используйте при вводе паролей и секретов. Удалённая программа может "
                             "изменить строку до получения исправления. Отключите копирование ввода "
                             "в другие вкладки и дождитесь появления текста на экране."));
    terminal->addStretch();

    auto *apps = page("Исключения");
    apps->addWidget(note("Укажите по одному идентификатору программы в строке. "
                         "Чтобы добавить активную программу, щёлкните левой кнопкой "
                         "по значку KeyFlip в трее и выберите «Исключить»."));
    exclusions = new QPlainTextEdit;
    exclusions->setAccessibleName("Исключённые программы");
    exclusions->setPlaceholderText("Например, kate");
    apps->addWidget(exclusions);

    auto fill = [=, this](const Options &values) {
        word->setKeySequence(values.word);
        selection->setKeySequence(values.selection);
        letterCase->setKeySequence(values.letterCase);
        translit->setKeySequence(values.translit);
        cycle->setChecked(values.cycle);
        switchLayout->setChecked(values.switchLayout);
        reselect->setChecked(values.reselect);
        undoSelection->setChecked(values.undoSelection);
        autostart->setChecked(values.autostart);
        extraX11->setChecked(values.extraX11);
        terminalMode->setChecked(values.terminalMode);
        punctuation->setChecked(values.punctuation);
        doubleShift->setChecked(values.doubleShift);
        fcitx->setChecked(values.fcitx);
        tracking->setEnabled(values.fcitx);
        tracking->setChecked(values.tracking);
        exclusions->setPlainText(values.excluded.join('\n'));
    };
    fill(current);

    using Buttons = QDialogButtonBox;
    auto *buttons = new Buttons(Buttons::RestoreDefaults | Buttons::Save | Buttons::Cancel);
    buttons->button(Buttons::RestoreDefaults)->setText("По умолчанию");
    buttons->button(Buttons::Save)->setText("Сохранить");
    buttons->button(Buttons::Cancel)->setText("Отмена");
    auto *diagnose = buttons->addButton("Диагностика…", Buttons::HelpRole);
    connect(diagnose, &QPushButton::clicked, this, &Ui::showDiagnostics);
    layout->addWidget(buttons);
    connect(buttons->button(Buttons::RestoreDefaults), &QPushButton::clicked, window,
            [fill] { fill(Options{}); });
    connect(buttons, &Buttons::rejected, window, &QDialog::reject);
    connect(buttons, &Buttons::accepted, window, [=, this] {
        Options next;
        next.word = word->keySequence();
        next.selection = selection->keySequence();
        next.letterCase = letterCase->keySequence();
        next.translit = translit->keySequence();
        next.cycle = cycle->isChecked();
        next.switchLayout = switchLayout->isChecked();
        next.reselect = reselect->isChecked();
        next.undoSelection = undoSelection->isChecked();
        next.autostart = autostart->isChecked();
        next.extraX11 = extraX11->isChecked();
        next.terminalMode = terminalMode->isChecked();
        next.punctuation = punctuation->isChecked();
        next.doubleShift = doubleShift->isChecked();
        next.fcitx = fcitx->isChecked();
        next.tracking = next.fcitx && tracking->isChecked();
        next.excluded = excludedApps(exclusions);
        const QString error = save(next);
        if (error.isEmpty())
            window->accept();
        else
            QMessageBox::warning(window, "Настройки KeyFlip", error);
    });
    window->show();
}

#include "ui.moc"
