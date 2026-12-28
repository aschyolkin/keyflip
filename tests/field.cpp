#include <QApplication>
#include <QDBusConnection>
#include <QLineEdit>
#include <QClipboard>
#include <QMimeData>
#include <X11/XKBlib.h>
#undef Bool

class Field : public QLineEdit {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.keyflip.Test")
public Q_SLOTS:
    void Reset(const QString &input, int start, int count, bool password)
    {
        setEchoMode(password ? Password : Normal);
        setText(input);
        if (count)
            setSelection(start, count);
        else
            setCursorPosition(start < 0 ? input.size() : start);
    }
    void SetClipboard(bool rich)
    {
        auto *data = new QMimeData;
        data->setText("sentinel");
        if (rich)
            data->setHtml("<b>sentinel</b>");
        else
            data->setData("application/x-kde-onlyReplaceEmpty", "1");
        QApplication::clipboard()->setMimeData(data);
    }
    QString GetClipboard()
    {
        const auto *data = QApplication::clipboard()->mimeData();
        return data->text() + "|" + data->html();
    }
    QString Get()
    {
        auto *d = XOpenDisplay(nullptr);
        XkbStateRec state{};
        XkbGetState(d, XkbUseCoreKbd, &state);
        XCloseDisplay(d);
        return QString("%1|%2|%3|%4").arg(text(), selectedText())
            .arg(int(state.group)).arg(QApplication::clipboard()->text());
    }
};

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArray(argv[1]) == "--group") {
        auto *d = XOpenDisplay(nullptr);
        XkbStateRec state{};
        if (!d || XkbGetState(d, XkbUseCoreKbd, &state) != Success)
            return 1;
        printf("%d\n", int(state.group));
        XCloseDisplay(d);
        return 0;
    }
    QApplication app(argc, argv);
    Field field;
    field.setWindowTitle("KeyFlip test field");
    field.setText("test Ghbdtn  ");
    field.resize(420, 50);
    field.show();
    field.activateWindow();
    field.setFocus();
    QApplication::clipboard()->setText("sentinel");
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject("/Field", &field, QDBusConnection::ExportAllSlots);
    bus.registerService("org.keyflip.Test");
    return app.exec();
}
#include "field.moc"
