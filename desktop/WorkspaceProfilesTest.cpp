#include "WorkspaceProfiles.h"
#include <QTemporaryDir>
#include <QFile>
#include <QTest>
#include <QtEndian>

class WorkspaceProfilesTest : public QObject {
    Q_OBJECT
    static QByteArray snapshot(const QByteArray &request, int count) {
        QByteArray result = request + char(3) + char(count);
        for (int i=0; i<count; ++i) {
            QByteArray key(4, Qt::Uninitialized);
            qToBigEndian(quint32(67+i), key.data());
            const QByteArray frame = QByteArray::fromHex("0201000000003000ffff");
            result += key + frame + char(4) + "DP-2" + char(10) + "luma-files";
        }
        return result;
    }
private slots:
    void saveAndRestore() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto path = temp.filePath("profiles.json");
        QByteArray sent;
        QStringList started;
        auto send = [&](const QByteArray &packet) { sent = packet; return true; };
        auto start = [&](const QString &app) { started << app; return true; };
        WorkspaceProfiles owner(path,send,start);
        owner.save("کار");
        QCOMPARE(sent.left(2), QByteArray("~Q"));
        owner.receive(snapshot(sent, 2));
        QCOMPARE(owner.entries().size(), 1);
        QCOMPARE(owner.entries().first().toMap().value("windows").toInt(), 2);
        QVERIFY(!owner.busy());
        WorkspaceProfiles next(path,send,start);
        QCOMPARE(next.entries(), owner.entries());
        next.restore("کار");
        auto initial = sent;
        next.receive(snapshot(sent, 1));
        QCOMPARE(started, QStringList{"luma-files"});
        QTRY_VERIFY(sent != initial);
        next.receive(snapshot(initial, 2)); // stale responses cannot hijack a restore
        QCOMPARE(sent.left(2), QByteArray("~Q"));
        next.receive(snapshot(sent, 2));
        for (quint32 key : {67u, 68u}) {
            QCOMPARE(sent.left(2), QByteArray("~P"));
            QCOMPARE(sent.size(), 24);
            QCOMPARE(qFromBigEndian<quint32>(sent.constData()+6), key);
            QCOMPARE(int(sent.at(10)), 2);
            QVERIFY(sent.endsWith("DP-2"));
            next.receive(sent.left(6) + char(1));
        }
        QCOMPARE(sent.left(2), QByteArray("~D"));
        QCOMPARE(int(sent.at(6)), 3);
        next.receive(sent.left(6) + char(1));
        QVERIFY(!next.busy());
        QVERIFY(next.message().contains("2 windows"));
        next.remove("کار");
        QVERIFY(WorkspaceProfiles(path,send,start).entries().isEmpty());
    }
    void malformedSnapshots() {
        QTemporaryDir temp;
        QByteArray sent;
        int launches = 0;
        WorkspaceProfiles store(temp.filePath("profiles.json"),
            [&](const QByteArray &request) { sent = request; return true; },
            [&](const QString &) { ++launches; return false; });
        store.save("empty");
        store.receive(snapshot(sent, 0));
        store.save("bad");
        store.receive(snapshot(sent, 1).chopped(2));
        store.save("invalid");
        store.receive(snapshot(sent, 1).replace("luma-files", "/usr/xterm"));
        QVERIFY(!store.busy());
        QVERIFY(store.entries().isEmpty());
        QCOMPARE(launches, 0);
    }
};
QTEST_GUILESS_MAIN(WorkspaceProfilesTest)
#include "WorkspaceProfilesTest.moc"
