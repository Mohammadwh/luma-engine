#include "WidgetImages.h"
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class WidgetImagesTest final : public QObject {
    Q_OBJECT
  private slots:
    void selection() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        WidgetImages images;
        const auto source = root.filePath("my #photo عکس.PNG");
        QImage photo(24,18,QImage::Format_ARGB32);
        photo.fill(Qt::red);
        QVERIFY(photo.save(source,"PNG"));
        const auto info = images.selectImage(QUrl::fromLocalFile(source));
        QCOMPARE(info.value("path").toString(),source);
        QCOMPARE(info.value("url").toUrl().toLocalFile(),source);
        QCOMPARE(info.value("width").toInt(),24);
        QCOMPARE(info.value("height").toInt(),18);
        QVERIFY(!images.selectImage(QUrl("https://example.net/photo.png")).contains("url"));
        QVERIFY(!images.selectImage(QUrl("file://remote/photo.png")).contains("url"));
        QVERIFY(!images.info("relative.png").contains("url"));
        QVERIFY(!images.info(root.path()).contains("url"));
        const auto alias = root.filePath("link.png");
        QVERIFY(QFile::link(source,alias));
        QVERIFY(!images.info(alias).contains("url"));
        QImage wide(12001,1,QImage::Format_RGB32);
        wide.fill(Qt::black);
        const auto oversized = root.filePath("wide.png");
        QVERIFY(wide.save(oversized));
        QVERIFY(!images.info(oversized).contains("url"));
        QFile invalid(root.filePath("invalid.png"));
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        invalid.write("invalid");
        invalid.close();
        QVERIFY(!images.info(invalid.fileName()).contains("url"));
    }

    void convertCopies() {
        QTemporaryDir root, dest;
        QVERIFY(root.isValid() && dest.isValid());
        WidgetImages images;
        const auto source = root.filePath("photo.png");
        QImage original(24,18,QImage::Format_ARGB32);
        original.fill(Qt::transparent);
        QVERIFY(original.save(source));
        QSignalSpy spy(&images,&WidgetImages::finished);
        images.convert(source,0,{});
        QVERIFY(images.busy());
        images.convert(source,0,{});
        QTRY_COMPARE(spy.size(),1);
        QVERIFY(!images.busy());
        QCOMPARE(spy.first().at(1).toString(),root.filePath("photo (2).png"));
        QVERIFY(spy.first().at(2).toString().isEmpty());
        QCOMPARE(QImage(source).pixelColor(0,0).alpha(),0);
        const auto existing = dest.filePath("photo.jpg");
        QFile already(existing);
        QVERIFY(already.open(QIODevice::WriteOnly));
        already.write("keep me");
        already.close();
        images.convert(source,1,QUrl::fromLocalFile(dest.path()));
        QTRY_COMPARE(spy.size(),2);
        QCOMPARE(spy.last().at(1).toString(),dest.filePath("photo (2).jpg"));
        QVERIFY(QImage(spy.last().at(1).toString()).pixelColor(0,0).red() > 245);
        QVERIFY(already.open(QIODevice::ReadOnly));
        QCOMPARE(already.readAll(),QByteArray("keep me"));
        images.convert(source,3,{});
        QCOMPARE(spy.size(),3);
        QVERIFY(!spy.last().at(2).toString().isEmpty());
        images.convert(source,0,QUrl("https://example.org"));
        QTRY_COMPARE(spy.size(),4);
        QVERIFY(!spy.last().at(2).toString().isEmpty());
        QVERIFY(spy.last().at(1).toString().isEmpty());
    }
};
QTEST_GUILESS_MAIN(WidgetImagesTest)
#include "WidgetImagesTest.moc"
