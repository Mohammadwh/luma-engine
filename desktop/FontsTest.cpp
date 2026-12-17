#include "Fonts.h"
#include <QFontInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class FontsTest : public QObject {
    Q_OBJECT
  private slots:
    void choicesAndInvalidFiles() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        qputenv("XDG_DATA_HOME", dir.path().toUtf8());
        QCOMPARE(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation), dir.path());
        Fonts fonts;
        QVERIFY(!fonts.uiFamily().isEmpty());
        QVERIFY(!fonts.monoFamily().isEmpty());
        QCOMPARE(qGuiApp->font().family(), fonts.uiFamily());
        if (QFontDatabase::families().contains("Segoe UI"))
            QCOMPARE(fonts.uiFamily(), "Segoe UI");
        else if (QFontDatabase::families().contains("Selawik"))
            QCOMPARE(fonts.uiFamily(), "Selawik");
        QFile fake(dir.filePath("bad.ttf"));
        QVERIFY(fake.open(QIODevice::WriteOnly));
        fake.write("not a font file");
        fake.close();
        auto result = fonts.importFiles({QUrl::fromLocalFile(fake.fileName()), QUrl("https://invalid/abc.otf")});
        QVERIFY(result.contains("Skipped 2"));
        const QDir imported(dir.filePath("fonts/Luma/Imported"));
        QVERIFY(imported.entryList(QDir::Files).isEmpty());
        const auto sample = qEnvironmentVariable("LUMA_TEST_FONT");
        if (!sample.isEmpty()) {
            const auto url = QUrl::fromLocalFile(sample);
            QVERIFY(fonts.importFiles({url}).contains("Imported 1"));
            QVERIFY(fonts.importFiles({url}).contains("Already present 1"));
            QCOMPARE(imported.entryList(QDir::Files).size(), 1);
        }
    }
};
QTEST_MAIN(FontsTest)
#include "FontsTest.moc"
