#include "CaptureHistory.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>

class CaptureHistoryTest : public QObject {
    Q_OBJECT
private slots:
    void recent() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        CaptureHistory history;
        history.folder=tmp.filePath("Pictures/Screenshots");
        history.watch(true);
        history.watch(true);
        QVERIFY(QDir().mkpath(history.folder));
        auto save=[&](const QString &name) {
            QFile file(history.folder+"/"+name);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("metadata only"),13);
        };
        save("a.png");
        QTRY_COMPARE(history.items().size(),1);
        for (int i=0;i<8;i++) save(QString("capture-%1.png").arg(i));
        save("ignored.jpg");
        QVERIFY(QFile::link(history.folder+"/a.png",history.folder+"/linked.png"));
        QTRY_COMPARE(history.items().size(),6);
        for (const auto &item : history.items())
            QVERIFY(item.toMap()["name"].toString().startsWith("capture-"));
        const auto name=history.items().first().toMap()["name"].toString();
        QVERIFY(!history.act("../other.png","copy"));
        QVERIFY(!history.act("linked.png","copy"));
        QVERIFY(!history.act(name,"delete"));
        QVERIFY(history.act(name,"copy"));
        QCOMPARE(QGuiApplication::clipboard()->text(),history.folder+"/"+name);
        history.watch(false);
        QCOMPARE(history.items().size(),6);
        QVERIFY(QFile::remove(history.folder+"/"+name));
        QVERIFY(!history.act(name,"copy"));
        QTRY_VERIFY(history.items().first().toMap()["name"].toString()!=name);
        history.watch(false);
        QVERIFY(history.items().isEmpty());
        QVERIFY(history.watcher.directories().isEmpty());
    }
};
int main(int argc,char **argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QGuiApplication app(argc,argv);
    CaptureHistoryTest suite;
    return QTest::qExec(&suite,argc,argv);
}
#include "CaptureHistoryTest.moc"
