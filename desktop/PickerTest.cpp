#include "AppActions.h"
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

class PickerTest : public QObject {
    Q_OBJECT
    AppActions actions;
    QQmlEngine engine;
    std::unique_ptr<QQuickWindow> window;
    QObject *picker = nullptr;
    const QDir files{QDir::home().filePath("Picker data")};
    const QString subfolder = QStringLiteral("پوشه نمونه #50%");

    static QQuickItem *findItem(QQuickItem *root, const QString &name) {
        if (root->objectName() == name)
            return root;
        for (auto *child : root->childItems())
            if (auto *match = findItem(child, name))
                return match;
        return nullptr;
    }

    QQuickItem *item(const QString &name) const {
        return findItem(window->contentItem(), name);
    }

    // Search results may remap the folder model's indices. Find the visible
    // filename in its delegate instead of assuming a particular sort order.
    static QString findRow(QQuickItem *root, const QString &name, QString id = {}) {
        if (!root || !root->isVisible())
            return {};
        if (root->objectName().startsWith("picker-row-"))
            id = root->objectName();
        if (!id.isEmpty() && root->property("text").toString() == name)
            return id;
        for (auto *child : root->childItems())
            if (auto match = findRow(child, name, id); !match.isEmpty())
                return match;
        return {};
    }

    QString row(const QString &name) const {
        return findRow(item("picker-list"), name);
    }

    void open(bool multiple = false, bool foldersOnly = false) {
        QVERIFY(picker->setProperty("multiple", multiple));
        QVERIFY(picker->setProperty("foldersOnly", foldersOnly));
        QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(files.path())));
        QVERIFY(QMetaObject::invokeMethod(picker, "open"));
        QTRY_VERIFY(picker->property("opened").toBool());
        QTRY_VERIFY(item("picker-list") && item("picker-list")->isVisible());
        QTRY_VERIFY(!row(subfolder).isEmpty());
    }

    void click(const QString &name, Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool twice = false) {
        QVERIFY(!name.isEmpty());
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), qPrintable(name));
        QSignalSpy frame(window.get(), &QQuickWindow::frameSwapped);
        window->update();
        QVERIFY(frame.wait(1000));
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), qPrintable(name));
        const auto point = control->mapToScene(control->boundingRect().center()).toPoint();
        QVERIFY2(window->contentItem()->contains(point), qPrintable(name));
        if (twice)
            QTest::mouseDClick(window.get(), Qt::LeftButton, modifiers, point);
        else
            QTest::mouseClick(window.get(), Qt::LeftButton, modifiers, point);
    }

  private slots:
    void initTestCase() {
        engine.rootContext()->setContextProperty("appActions", &actions);
        QVERIFY(files.mkpath(subfolder));
        const QStringList names{"Alpha.ttf", "Beta.OTF", "Readme.md", ".Secret.ttf", subfolder + "/Child.ttf"};
        for (const auto &name : names) {
            QFile file(files.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            QCOMPARE(file.write("test"), 4);
        }
    }

    void init() {
        QQmlComponent component(&engine);
        component.setData(R"qml(
            import QtQuick
            import QtQuick.Controls
            ApplicationWindow {
                id: host
                visible: true
                width: 960
                height: 680
                property list<url> urls: []
                property url file
                property url folder
                LumaPicker {
                    objectName: "test-picker"
                    title: foldersOnly ? "Select a folder" : "Choose fonts"
                    nameFilters: foldersOnly ? [] : ["Font files (*.ttf *.TTF *.otf *.OTF)"]
                    onAccepted: {
                        host.urls = Array.from(selectedFiles);
                        host.file = selectedFile;
                        host.folder = selectedFolder;
                    }
                }
            }
        )qml", QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/PickerTest.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        window.reset(qobject_cast<QQuickWindow *>(component.create()));
        QVERIFY2(window, qPrintable(component.errorString()));
        picker = window->findChild<QObject *>("test-picker");
        QVERIFY(picker);
        QVERIFY(QTest::qWaitForWindowExposed(window.get()));
        QTRY_VERIFY(window->isActive());
    }

    void cleanup() {
        window.reset();
    }

    void filterSearchAndMultiSelect() {
        open(true);
        QTRY_VERIFY(!row("Alpha.ttf").isEmpty() && !row("Beta.OTF").isEmpty());
        QVERIFY(row("Readme.md").isEmpty());
        click("picker-search");
        for (const auto key : {Qt::Key_B, Qt::Key_E, Qt::Key_T, Qt::Key_A})
            QTest::keyClick(window.get(), key);
        QTRY_VERIFY(row("Alpha.ttf").isEmpty() && !row("Beta.OTF").isEmpty());
        QTest::keyClick(window.get(), Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window.get(), Qt::Key_Backspace);
        QTRY_VERIFY(!row("Alpha.ttf").isEmpty() && !row("Beta.OTF").isEmpty());
        QVERIFY(row("Readme.md").isEmpty());
        click(row("Alpha.ttf"));
        click(row("Beta.OTF"), Qt::ControlModifier);
        QSignalSpy accepted(picker, SIGNAL(accepted()));
        click("picker-confirm");
        QTRY_COMPARE(accepted.size(), 1);
        const auto urls = window->property("urls").value<QList<QUrl>>();
        QCOMPARE(urls.size(), 2);
        QVERIFY(urls.contains(QUrl::fromLocalFile(files.filePath("Alpha.ttf"))));
        QVERIFY(urls.contains(QUrl::fromLocalFile(files.filePath("Beta.OTF"))));
    }

    void navigationAndSingleFile() {
        open();
        click(row(subfolder), Qt::NoModifier, true);
        QTRY_COMPARE_WITH_TIMEOUT(item("picker-path")->property("text").toString(),
                                  files.filePath(subfolder), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(!row("Child.ttf").isEmpty(), 1500);
        click("picker-back");
        QTRY_VERIFY(!row(subfolder).isEmpty());
        click("picker-path");
        QGuiApplication::clipboard()->setText(files.filePath(subfolder));
        QTest::keyClick(window.get(), Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window.get(), Qt::Key_V, Qt::ControlModifier);
        QTest::keyClick(window.get(), Qt::Key_Return);
        QTRY_VERIFY(!row("Child.ttf").isEmpty());
        click("picker-up");
        QTRY_VERIFY(!row("Alpha.ttf").isEmpty());
        click(row("Alpha.ttf"));
        QSignalSpy accepted(picker, SIGNAL(accepted()));
        click("picker-confirm");
        QTRY_COMPARE(accepted.size(), 1);
        QCOMPARE(window->property("file").toUrl().toLocalFile(), files.filePath("Alpha.ttf"));
    }

    void filteredSelectionUsesOriginalFile() {
        open();
        QVERIFY(row(".Secret.ttf").isEmpty());
        QTest::keyClick(window.get(), Qt::Key_H, Qt::ControlModifier);
        QTRY_VERIFY(!row(".Secret.ttf").isEmpty());
        QTest::keyClick(window.get(), Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item("picker-search") && item("picker-search")->hasActiveFocus());
        for (const auto key : {Qt::Key_S, Qt::Key_E, Qt::Key_C})
            QTest::keyClick(window.get(), key);
        QTRY_VERIFY(row("Alpha.ttf").isEmpty() && !row(".Secret.ttf").isEmpty());
        click(row(".Secret.ttf"));
        QSignalSpy accepted(picker, SIGNAL(accepted()));
        click("picker-confirm");
        QTRY_COMPARE(accepted.size(), 1);
        QCOMPARE(window->property("file").toUrl().toLocalFile(), files.filePath(".Secret.ttf"));
    }

    void folderOnlyAfterResize() {
        open(false, true);
        window->resize(560, 390);
        QTRY_VERIFY(!row(subfolder).isEmpty());
        QVERIFY(row("Readme.md").isEmpty() && row("Alpha.ttf").isEmpty());
        click(row(subfolder));
        QSignalSpy accepted(picker, SIGNAL(accepted()));
        click("picker-confirm");
        QTRY_COMPARE(accepted.size(), 1);
        QCOMPARE(window->property("folder").toUrl().toLocalFile(), files.filePath(subfolder));
    }

    void cancellation() {
        QSignalSpy accepted(picker, SIGNAL(accepted()));
        QSignalSpy rejected(picker, SIGNAL(rejected()));
        open();
        QTRY_VERIFY(!row("Alpha.ttf").isEmpty());
        click(row("Alpha.ttf"));
        click("picker-cancel");
        QTRY_COMPARE(rejected.size(), 1);
        QTRY_VERIFY(!picker->property("visible").toBool());
        open();
        QTest::keyClick(window.get(), Qt::Key_Escape);
        QTRY_COMPARE(rejected.size(), 2);
        QCOMPARE(accepted.size(), 0);
    }
};

int main(int argc, char **argv) {
    QTemporaryDir temporary;
    if (!temporary.isValid())
        return 1;
    const QByteArray home = temporary.path().toUtf8();
    qputenv("HOME", home);
    qputenv("XDG_CONFIG_HOME", home + "/config");
    qputenv("XDG_CACHE_HOME", home + "/cache");
    qputenv("XDG_DATA_HOME", home + "/data");
    qputenv("XDG_RUNTIME_DIR", home);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    PickerTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "PickerTest.moc"
