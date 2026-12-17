#include <QQmlEngine>
#include "DesktopItems.h"
#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QMimeData>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTest>

class DesktopItemsTest final : public QObject {
    Q_OBJECT
  private slots:
    void userDirectory() {
        const auto home = QDir::home();
        QVERIFY(home.mkpath("Desktop/Projects"));
        QFile file(home.filePath("Desktop/Notes #1.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        DesktopItems entries;
        entries.refresh();
        QVERIFY(entries.entries().isEmpty());
        entries.setEnabled(true);
        QTRY_COMPARE(entries.entries().size(), 2);
        QCOMPARE(entries.entries().first().toMap()["name"].toString(), QString("Projects"));
        QVERIFY(!entries.copy({"../other"}, false));
        QVERIFY(entries.copy({"Notes #1.txt","Projects"}, false));
        const auto urls = QGuiApplication::clipboard()->mimeData()->urls();
        QCOMPARE(urls.size(),2);
        QCOMPARE(urls.first().toLocalFile(),file.fileName());
        entries.setEnabled(false);
        QVERIFY(!entries.copy({"Projects"}, true));
        QVERIFY(entries.entries().isEmpty());

        QFile settings(home.filePath("user-dirs.dirs"));
        QVERIFY(settings.open(QIODevice::WriteOnly));
        settings.write("XDG_DESKTOP_DIR=\"$HOME/\"\n");
        settings.close();
        entries.setEnabled(true);
        QTest::qWait(120);
        QVERIFY(entries.entries().isEmpty());
        settings.remove();
    }

    void selection() {
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        mock.setData(R"(import QtQuick
            QtObject {
                property var options: ({desktopIcons:false, wallpaperMode:1, marqueeDuration:300})
                property var entries: [{name:"Projects",icon:"folder",directory:true},{name:"Notes",icon:"",directory:false}]
                property string opened: ""
                property string context: ""
                function contextMenu(key,point) { context = key }
                function open(name,reveal) { opened = name }
            })", {});
        std::unique_ptr<QObject> service(mock.create());
        QVERIFY(service);
        for (const auto key : {"lumaAppearance","desk","lumaDesktop"})
            engine.rootContext()->setContextProperty(key, service.get());
        QQuickView view(&engine, nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(650,470);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Background.qml")));
        QCOMPARE(view.status(),QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *root = view.rootObject();
        auto *band = root->findChild<QQuickItem *>("desktop-marquee");
        QVERIFY(band);
        QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(298, 261));
        QTest::mouseMove(&view, QPoint(4, 5));
        QTRY_VERIFY(band->isVisible());
        QCOMPARE(band->size(),QSizeF(294,256));
        QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(4,5));
        QVERIFY(band->opacity() > 0);
        QTRY_VERIFY(!band->isVisible());
        QTest::mouseClick(&view, Qt::RightButton, {}, QPoint(432,210));
        QCOMPARE(service->property("context").toString(),QString("desktop"));
        QVERIFY(service->setProperty("options",QVariantMap{{"desktopIcons",true},{"wallpaperMode",1},
            {"marqueeFade",false},{"barEdge",2},{"barHeight",56}}));
        QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(298,261));
        QTest::mouseMove(&view, QPoint(4,5));
        QTRY_VERIFY(band->isVisible());
        QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(4,5));
        QVERIFY(!band->isVisible());
        QCOMPARE(root->property("selected").value<QJSValue>().toVariant().toStringList(),QStringList({"Projects","Notes"}));
        QTest::mouseDClick(&view, Qt::LeftButton, {}, QPoint(100, 44));
        QCOMPARE(service->property("opened").toString(), QString("Projects"));
    }
};

int main(int argc, char **argv) {
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    qputenv("HOME",temp.path().toUtf8());
    qputenv("XDG_CONFIG_HOME",temp.path().toUtf8());
    qputenv("QT_QPA_PLATFORM","offscreen");
    qputenv("QT_QUICK_BACKEND","software");
    QGuiApplication app(argc, argv);
    DesktopItemsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "DesktopItemsTest.moc"
