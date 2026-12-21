#include "ClipboardHistory.h"
#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QTest>

class ClipboardHistoryTest : public QObject {
    Q_OBJECT
    static void text(ClipboardHistory &history, const QByteArray &data) {
        history.remember(ClipboardHistory::decode("text/plain", data), history.generation);
    }

  private slots:
    void formatsAndPrivacy() {
        const QList<QByteArray> formats{"text/plain", "text/plain;charset=UTF-8", "text/html"};
        QCOMPARE(ClipboardHistory::chooseFormat(formats), "text/plain;charset=UTF-8");
        QCOMPARE(ClipboardHistory::chooseFormat(formats + QList<QByteArray>{"image/png"}), "image/png");
        for (const auto *marker : {"x-kde-passwordManagerHint", "application/x-kde-passwordManagerHint",
                                   "application/x-luma-clipboard-history", "application/x-keepass",
                                   "application/x-sensitive", "application/x-excludeclipboard",
                                   "application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\""})
            QVERIFY(ClipboardHistory::chooseFormat(formats + QList<QByteArray>{marker}).isEmpty());
        QVERIFY(ClipboardHistory::chooseFormat({"text/html", "application/octet-stream"}).isEmpty());
        QVERIFY(ClipboardHistory::decode("text/plain", QByteArray("x\0y", 3)).data.isEmpty());
        QVERIFY(ClipboardHistory::decode("text/plain", QByteArray("\xff")).data.isEmpty());
        QVERIFY(ClipboardHistory::decode("text/plain", QByteArray(1024 * 1024 + 1, 'x')).data.isEmpty());
    }

    void correctKeyboardLayout() {
        auto convert = [](const QString &text) {
            const auto source = ClipboardHistory::decode("text/plain", text.toUtf8());
            return QString::fromUtf8(ClipboardHistory::corrected(source).data);
        };
        QCOMPARE(convert("sghl"), QStringLiteral("سلام"));
        QCOMPARE(convert(QStringLiteral("سلام")), QStringLiteral("sghl"));
        QCOMPARE(convert("Hf 123?"), QStringLiteral("آب ۱۲۳؟"));
        QCOMPARE(convert(QStringLiteral("آب ۱۲۳؟")), QStringLiteral("Hf 123?"));
        QCOMPARE(convert("sghl\nخ"), QString());
        QVERIFY(convert(QString(65537, 'a')).isEmpty());
        QVERIFY(convert("123").isEmpty());
        const auto files = ClipboardHistory::decode("text/uri-list", "file:///tmp/test.txt");
        QVERIFY(ClipboardHistory::corrected(files).data.isEmpty());
        ClipboardHistory history;
        text(history, "sghl");
        const int id = history.history.front().id;
        history.togglePin(id);
        QVERIFY(!history.activateCorrected(id)); // No live seat in these tests.
        QCOMPARE(history.history.front().data, "sghl");
        QVERIFY(history.history.front().pinned);
    }

    void textAndPins() {
        ClipboardHistory history;
        const QByteArray sample = QStringLiteral("سلام\n  desktop ✓ ").toUtf8();
        text(history, sample);
        auto first = history.entries().first().toMap();
        QCOMPARE(first.value("kind").toString(), "text");
        QCOMPARE(first.value("title").toString(), QString::fromUtf8(sample));
        QCOMPARE(history.history.first().encode("text/plain;charset=utf-8"), sample);
        const auto id = first.value("id").toInt();
        history.togglePin(id);
        for (int i = 1; i <= 30; ++i)
            text(history, QByteArray::number(i));
        QCOMPARE(history.entries().size(), 25);
        text(history, sample);
        QCOMPARE(history.history.first().id, id);
        QVERIFY(history.history.first().pinned);
        QCOMPARE(history.entries().size(), 25);
        history.clear();
        QCOMPARE(history.entries().size(), 1);
        history.remove(id);
        QVERIFY(history.entries().isEmpty());
        QVERIFY(!history.activate(id));
        for (int i = 1; i <= 20; ++i) {
            text(history, QByteArray::number(i));
            history.togglePin(history.history.first().id);
        }
        history.clear();
        QCOMPARE(history.entries().size(), 10);
        history.clearAll();
        QVERIFY(history.entries().isEmpty());
    }

    void transferOrder() {
        ClipboardHistory history;
        auto slow = ClipboardHistory::decode("text/plain", "slow");
        auto fast = ClipboardHistory::decode("text/plain", "fast");
        slow.sequence = 1;
        fast.sequence = 2;
        history.remember(fast, history.generation);
        history.remember(slow, history.generation);
        QCOMPARE(history.history.first().data, "fast");
        QCOMPARE(history.history.last().data, "slow");
        slow.sequence = 3;
        history.remember(slow, history.generation);
        QCOMPARE(history.history.first().data, "slow");
        QCOMPARE(history.entries().size(), 2);
    }

    void staleAndPaused() {
        ClipboardHistory history;
        auto stamp = history.generation;
        auto old = ClipboardHistory::decode("text/plain", "late");
        history.clearAll();
        history.remember(old, stamp);
        QVERIFY(history.entries().isEmpty());
        history.setPaused(true);
        text(history, "discard");
        QVERIFY(history.entries().isEmpty());
        stamp = history.generation;
        history.setPaused(false);
        history.remember(old, stamp);
        QVERIFY(history.entries().isEmpty());
        text(history, "fresh");
        QCOMPARE(history.entries().size(), 1);
    }

    void localFilesReplayedAsCopies() {
        auto entry = ClipboardHistory::decode("x-special/gnome-copied-files",
                                              "cut\nfile:///home/test/a%20b\nfile:///home/test/c");
        QCOMPARE(entry.kind, "files");
        QCOMPARE(entry.encode("application/x-luma-uri-list"),
                 "file:///home/test/a%20b\nfile:///home/test/c\n");
        QCOMPARE(entry.encode("text/uri-list"), "file:///home/test/a%20b\r\nfile:///home/test/c\r\n");
        QCOMPARE(entry.encode("application/x-kde-cutselection"), "0");
        QCOMPARE(entry.encode("x-special/gnome-copied-files"),
                 "copy\nfile:///home/test/a%20b\nfile:///home/test/c");
        QCOMPARE(entry.encode("text/plain"), "/home/test/a b\n/home/test/c");
        for (auto url : {"https://example.com/", "file://example.com/somewhere", "file:///a%00b",
                         "file:///tmp/example\nfile:relative", "file:///a?query"})
            QVERIFY(ClipboardHistory::decode("text/uri-list", url).data.isEmpty());
    }

    void imagesAndBounds() {
        QImage image(320, 240, QImage::Format_RGB32);
        image.fill(Qt::red);
        QBuffer bytes;
        bytes.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&bytes, "PNG"));
        auto entry = ClipboardHistory::decode("image/png", bytes.data());
        QCOMPARE(entry.kind, "image");
        QCOMPARE(entry.title, QStringLiteral("320 × 240"));
        QVERIFY(entry.thumbnail.startsWith("data:image/png;base64,"));
        QCOMPARE(entry.encode("image/png"), bytes.data());
        QVERIFY(ClipboardHistory::decode("image/png", "not a png").data.isEmpty());
        ClipboardHistory history;
        for (int i = 0; i < 2; ++i) {
            auto item = entry;
            item.data = QByteArray(16 * 1024 * 1024, char(i));
            history.remember(item, history.generation);
            history.togglePin(history.history.first().id);
        }
        text(history, "no room");
        QCOMPARE(history.entries().size(), 2);
        history.togglePin(history.history.first().id);
        text(history, "room");
        QCOMPARE(history.entries().size(), 2);
        QCOMPARE(history.history.first().data, "room");
    }
};

int main(int argc, char **argv) {
    // This unit test must never connect to a user's live clipboard.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    ClipboardHistoryTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "ClipboardHistoryTest.moc"
