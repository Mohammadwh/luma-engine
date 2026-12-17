#include "PickerDirectory.h"
#include <QTemporaryDir>
#include <QTest>

class PickerDirectoryTest : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    PickerDirectory model;
    const QString folder = QStringLiteral("پوشه #50%?");

    QUrl url(const QString &name = {}) const {
        return QUrl::fromLocalFile(name.isEmpty() ? home.path() : home.filePath(name));
    }

    QStringList names() const {
        QStringList result;
        for (int row = 0; row < model.count(); ++row)
            result.append(model.get(row, "fileName").toString());
        return result;
    }

  private slots:
    void initTestCase() {
        QVERIFY(home.isValid());
        QVERIFY(QDir(home.path()).mkdir(folder));
        for (const auto &name : {"Alpha.PNG", "Beta.jpg", "Book.pdf", "Message.txt", ".Hidden.png"}) {
            QFile file(home.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            QCOMPARE(file.write("sample"), 6);
        }
    }

    void globAndMimeUnion() {
        model.openPortal(url(), {"*.[pP][nN][gG]", "*.tx?"}, {"application/pdf"}, false, false);
        QTRY_VERIFY(model.ready());
        QCOMPARE(names(), QStringList({folder, "Alpha.PNG", "Book.pdf", "Message.txt"}));
        QCOMPARE(model.get(0, "fileUrl").toUrl(), url(folder));
        model.filter("BOOK");
        QCOMPARE(names(), QStringList{"Book.pdf"});
        model.filter({});
        QCOMPARE(names().size(), 4);
        model.openPortal(url(), {"*.png"}, {}, false, false);
        QTRY_VERIFY(model.ready());
        QVERIFY(!names().contains("Alpha.PNG"));
        model.open(url(), {"*.png"}, false, false);
        QTRY_VERIFY(model.ready());
        QVERIFY(names().contains("Alpha.PNG"));
        model.openPortal(url(), {}, {"image/*"}, false, false);
        QTRY_VERIFY(model.ready());
        QCOMPARE(names(), QStringList({folder, "Alpha.PNG", "Beta.jpg"}));
        model.openPortal(url(), {}, {"image/png"}, false, true);
        QTRY_VERIFY(model.ready());
        QVERIFY(names().contains(".Hidden.png"));
        QVERIFY(!names().contains("Beta.jpg"));
        model.openPortal(url(), {}, {"application/x-no-such-type"}, false, false);
        QTRY_VERIFY(model.ready());
        QCOMPARE(names(), QStringList{folder});
    }

    void filterChangesCancelStaleScans() {
        model.openPortal(url(), {}, {"image/*"}, false, true);
        model.openPortal(url(), {"*"}, {}, false, false);
        model.open(url(), {"*.txt"}, false, false);
        QTRY_VERIFY(model.ready());
        QCOMPARE(names(), QStringList({folder, "Message.txt"}));
        model.openPortal(url(), {}, {"*/*"}, false, false);
        QTRY_VERIFY(model.ready());
        QCOMPARE(model.count(), 5);
        model.openPortal(url(), {}, {}, true, false);
        QTRY_VERIFY(model.ready());
        QCOMPARE(names(), QStringList{folder});
        model.openPortal(url(), {}, {}, false, false);
        model.close();
        QVERIFY(!model.ready());
        QCOMPARE(model.count(), 0);
    }

    void saveAndCreate() {
        model.openPortal(url(), {}, {}, false, false);
        QTRY_VERIFY(model.ready());
        const auto name = QStringLiteral("گزارش #50%?.pdf");
        const auto fresh = model.saveTarget(name);
        QVERIFY(fresh.value("error").toString().isEmpty());
        QVERIFY(!fresh.value("exists").toBool());
        QCOMPARE(fresh.value("url").toUrl(), url(name));
        QVERIFY(!QFile::exists(home.filePath(name)));
        const auto existing = model.saveTarget("Book.pdf");
        QVERIFY(existing.value("error").toString().isEmpty());
        QVERIFY(existing.value("exists").toBool());
        QCOMPARE(QFileInfo(home.filePath("Book.pdf")).size(), 6);
        QVERIFY(QFile::link(home.filePath("Book.pdf"), home.filePath("link")));
        QVERIFY(QFile::link(home.filePath("absent"), home.filePath("dangling")));
        const QStringList invalid{"", "  ", ".", "..", "a/b", "/etc/no", "../file",
                                  QString("abc") + QChar::Null + "def", folder, "link", "dangling"};
        for (const auto &leaf : invalid) {
            const auto rejected = model.saveTarget(leaf);
            QVERIFY(!rejected.value("error").toString().isEmpty());
            QVERIFY(rejected.value("url").toUrl().isEmpty());
            QVERIFY(!model.createFolder(leaf).isEmpty());
        }
        QVERIFY(model.createFolder("~").isEmpty());
        QCOMPARE(model.createdFolder(), url("~"));
        QVERIFY(QFileInfo(home.filePath("~")).isDir());
        QVERIFY(!model.createFolder("~").isEmpty());
        model.close();
        QVERIFY(!model.saveTarget("unavailable").value("error").toString().isEmpty());
        QVERIFY(!model.createFolder("unavailable").isEmpty());
    }
};

QTEST_GUILESS_MAIN(PickerDirectoryTest)
#include "PickerDirectoryTest.moc"
