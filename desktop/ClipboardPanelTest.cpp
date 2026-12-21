#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QTest>
#include <memory>

namespace {
QQuickItem *findItem(QQuickItem *parent, const QString &name) {
    if (parent->objectName() == name)
        return parent;
    for (auto *child : parent->childItems())
        if (auto *item = findItem(child, name))
            return item;
    return nullptr;
}

bool click(QQuickView &view, const QString &name, Qt::MouseButton button = Qt::LeftButton) {
    QCoreApplication::processEvents();
    auto *item = findItem(view.contentItem(), "history-" + name);
    if (!item || !item->isVisible() || !item->isEnabled())
        return false;
    item->ensurePolished();
    const QPoint pos = item->mapToScene(item->boundingRect().center()).toPoint();
    if (!view.contentItem()->boundingRect().contains(pos))
        return false;
    QTest::mouseClick(&view, button, Qt::NoModifier, pos);
    return true;
}
} // namespace

class ClipboardPanelTest : public QObject {
    Q_OBJECT
  private slots:
    void panel_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("regular") << QSize(410, 530);
        QTest::newRow("compact") << QSize(280, 310);
    }

    void panel() {
        QFETCH(QSize, size);
        QQmlEngine engine;
        QQmlComponent mock(&engine);
        mock.setData(R"(import QtQuick
            QtObject {
                property bool available: true
                property bool paused: false
                property int chosen: -1
                property int correctedId: -1
                property int pinnedId: -1
                property int removedId: -1
                property var entries: [
                    {id:7,kind:"text",title:"A <b>plain</b> text preview",pinned:false},
                    {id:4,kind:"files",title:"Projects.txt",pinned:true},
                    {id:2,kind:"text",title:"یادداشت",pinned:false}
                ]
                function activate(item) { chosen = item; return true }
                function activateCorrected(item) { correctedId = item; return true }
                function togglePin(item) { pinnedId = item }
                function remove(item) { removedId = item }
                function clear() { entries = entries.filter(row => row.pinned) }
                function clearAll() { entries = [] }
            })", QUrl());
        std::unique_ptr<QObject> history(mock.create());
        QVERIFY2(history, qPrintable(mock.errorString()));
        engine.rootContext()->setContextProperty("historyModel", history.get());
        QQuickView view(&engine, nullptr);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(size);
        view.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/ClipboardPanel.qml")));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.isActive());
        auto *list = findItem(view.contentItem(), "history-list");
        QVERIFY(list);
        auto *root = view.rootObject();
        QTRY_COMPARE(list->property("count").toInt(), 3);
        QTest::keyClick(&view, Qt::Key_Down);
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(history->property("chosen").toInt(), 4);
        QTest::keyClick(&view, Qt::Key_F10, Qt::ShiftModifier);
        QTRY_VERIFY(root->property("contextOpen").toBool());
        QTest::keyClick(&view, Qt::Key_Escape);
        QTRY_VERIFY(!root->property("contextOpen").toBool());
        QTest::keyClick(&view, Qt::Key_Delete);
        QCOMPARE(history->property("removedId").toInt(), 4);
        QTest::keyClick(&view, Qt::Key_F, Qt::ControlModifier);
        QTest::keyClick(&view, Qt::Key_P);
        QTest::keyClick(&view, Qt::Key_L);
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(history->property("chosen").toInt(), 7);

        QVERIFY(click(view, "row-7", Qt::RightButton));
        QTRY_VERIFY(root->property("contextOpen").toBool());
        QVERIFY(click(view, "menu-fix"));
        QTRY_COMPARE(history->property("correctedId").toInt(), 7);
        QTRY_VERIFY(!root->property("contextOpen").toBool());
        QVERIFY(click(view, "row-7", Qt::RightButton));
        QTRY_VERIFY(root->property("contextOpen").toBool());
        QVERIFY(click(view, "menu-pin"));
        QTRY_COMPARE(history->property("pinnedId").toInt(), 7);
        QTRY_VERIFY(!root->property("contextOpen").toBool());
        QVERIFY(click(view, "remove-7"));
        QCOMPARE(history->property("removedId").toInt(), 7);
        QVERIFY(click(view, "pause"));
        QCOMPARE(history->property("paused").toBool(), true);
        QVERIFY(click(view, "pause"));
        QCOMPARE(history->property("paused").toBool(), false);
        QVERIFY(click(view, "options"));
        QVERIFY(click(view, "unpinned"));
        QTRY_COMPARE(list->property("count").toInt(), 0); // Still filtering on "pl".
        QTest::keyClick(&view, Qt::Key_F, Qt::ControlModifier);
        QTest::keyClick(&view, Qt::Key_Backspace);
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QVERIFY(click(view, "row-4"));
        QCOMPARE(history->property("chosen").toInt(), 4);
        for (const bool confirm : {false, true}) {
            QVERIFY(click(view, "options"));
            QVERIFY(click(view, "all"));
            QVERIFY(click(view, confirm ? "confirm" : "cancel"));
            QTRY_COMPARE(list->property("count").toInt(), confirm ? 0 : 1);
        }
    }
};

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    ClipboardPanelTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "ClipboardPanelTest.moc"
