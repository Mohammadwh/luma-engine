#include <QClipboard>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QSignalSpy>
#include <QTest>

class EditMenuTest : public QObject {
    Q_OBJECT
    static QQuickItem *command(QQuickItem *parent, const QString &text) {
        if (parent->isVisible() && parent->property("highlighted").isValid() &&
            parent->property("text").toString() == text)
            return parent;
        for (auto *item : parent->childItems())
            if (auto *result = command(item, text))
                return result;
        return nullptr;
    }
    static void click(QQuickView &view, const QString &name) {
        // Wait until Qt has positioned the popup inside the window bounds.
        QSignalSpy frame(&view, &QQuickWindow::frameSwapped);
        view.update();
        QVERIFY(frame.wait(1000));
        auto *item = command(view.contentItem(), name);
        QVERIFY(item && item->isEnabled());
        const auto point = item->mapToScene(item->boundingRect().center()).toPoint();
        QVERIFY(QRect(QPoint(), view.size()).contains(point));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, point);
    }

  private slots:
    void edit_data() {
        QTest::addColumn<QByteArray>("editor");
        QTest::addColumn<QByteArray>("options");
        QTest::newRow("field") << QByteArray("TextField") << QByteArray();
        QTest::newRow("area") << QByteArray("TextArea") << QByteArray();
        QTest::newRow("plain input") << QByteArray("TextInput") << QByteArray();
        QTest::newRow("read only") << QByteArray("TextField") << QByteArray("readOnly: true");
        QTest::newRow("password") << QByteArray("TextField") << QByteArray("echoMode: TextInput.Password");
    }
    void edit() {
        QFETCH(QByteArray, editor);
        QFETCH(QByteArray, options);
        QQuickView view;
        const auto url = QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/EditMenuTest.qml"));
        auto *component = new QQmlComponent(view.engine(), &view);
        QByteArray qml = R"(
            import QtQuick
            import QtQuick.Controls
            Item {
                width: 380; height: 304
                %1 {
                    %2
                    objectName: "editor"
                    x: 120; y: 250; width: 244; height: 40
                    text: "alpha bravo"
                    EditMenu { id: edit; objectName: "actions"; field: parent }
                    onActiveFocusChanged: if (!activeFocus && !edit.menuOpen) visible = false
                }
            }
        )";
        component->setData(qml.replace("%1", editor).replace("%2", options), url);
        QVERIFY2(component->isReady(), qPrintable(component->errorString()));
        view.setContent(url, component, component->create());
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTRY_VERIFY(view.isActive());
        auto *input = view.rootObject()->findChild<QQuickItem *>("editor");
        auto *menu = view.rootObject()->findChild<QQuickItem *>("actions");
        QVERIFY(input && menu);
        const QPoint point(354, 274);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, point);
        QTRY_VERIFY(input->hasActiveFocus());
        QVERIFY(QMetaObject::invokeMethod(input, "select", Q_ARG(int, 0), Q_ARG(int, 5)));
        QGuiApplication::clipboard()->setText("sample");
        QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, point);
        QTRY_VERIFY(menu->property("menuOpen").toBool());
        QCOMPARE(input->property("selectedText").toString(), "alpha");
        auto *copy = command(view.contentItem(), "Copy");
        auto *cut = command(view.contentItem(), "Cut");
        auto *paste = command(view.contentItem(), "Paste");
        QVERIFY(copy && cut && paste);
        if (options.contains("Password")) {
            QVERIFY(!cut->isEnabled() && !copy->isEnabled() && paste->isEnabled());
            return;
        }
        if (options.contains("readOnly")) {
            QVERIFY(copy->isEnabled() && !cut->isEnabled() && !paste->isEnabled());
            return;
        }
        click(view, "Copy");
        QCOMPARE(QGuiApplication::clipboard()->text(), "alpha");
        QTRY_VERIFY(input->hasActiveFocus());
        QTest::keyClick(&view, Qt::Key_F10, Qt::ShiftModifier);
        QTRY_VERIFY(menu->property("menuOpen").toBool());
        click(view, "Cut");
        QCOMPARE(input->property("text").toString(), " bravo");
        QTest::keyClick(&view, Qt::Key_Menu);
        QTRY_VERIFY(menu->property("menuOpen").toBool());
        click(view, "Paste");
        QCOMPARE(input->property("text").toString(), "alpha bravo");
        QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, point);
        QTest::keyClick(&view, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("menuOpen").toBool() && input->hasActiveFocus());
    }
};

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    EditMenuTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "EditMenuTest.moc"
