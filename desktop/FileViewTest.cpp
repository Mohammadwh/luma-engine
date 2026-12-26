#include "AccentIcons.h"
#include "FileModel.h"
#include <QClipboard>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFile>
#include <QGuiApplication>
#include <QJSValue>
#include <QMimeData>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

namespace {
QQuickItem *findItem(QQuickItem *item, const QString &name) {
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *match = findItem(child, name))
            return match;
    return nullptr;
}

bool drop(QQuickWindow *window, const QMimeData *mime, QPoint pos) {
    QDragEnterEvent enter(pos, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QGuiApplication::sendEvent(window, &enter);
    QDragMoveEvent move(pos, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QGuiApplication::sendEvent(window, &move);
    QDropEvent release(pos, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QGuiApplication::sendEvent(window, &release);
    return enter.isAccepted() && move.isAccepted() && release.isAccepted() &&
           release.dropAction() == Qt::CopyAction;
}
} // namespace

class FileViewTest : public QObject {
    Q_OBJECT
  private slots:
    void explorer() {
        QDir home = QDir::home();
        for (const auto *name : {"Archive", "Code", "Design", "Studio"})
            QVERIFY(home.mkpath(QStringLiteral("Projects/") + name));
        QVERIFY(home.mkpath("Downloads"));
        QFile note(home.filePath("Projects/Note.md"));
        QVERIFY(note.open(QIODevice::NewOnly | QIODevice::WriteOnly));
        note.close();

        FileModel model;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->isActive());
        auto item = [&](const QString &name) { return findItem(window->contentItem(), name); };
        auto center = [&](const QString &name) {
            auto *it = item(name);
            return it ? it->mapToScene(it->boundingRect().center()).toPoint() : QPoint(-1, -1);
        };
        auto click = [&](const QString &name, Qt::KeyboardModifiers mods = Qt::NoModifier,
                         Qt::MouseButton button = Qt::LeftButton) {
            QTRY_VERIFY(item(name));
            QTest::mouseClick(window, button, mods, center(name));
        };
        auto key = [&](Qt::Key k, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QTest::keyClick(window, k, mods);
        };
        auto selection = [&] {
            return window->property("selected").value<QJSValue>().toVariant().toList();
        };
        auto dialog = [&] { return window->property("dialogOpen").toBool(); };

        click("files-this-pc");
        QTRY_VERIFY(model.thisPc());
        QTRY_VERIFY(item("files-pc-page")->isVisible());
        QVERIFY(!item("files-list")->isVisible());
        const auto place = "files-pc-folder-" + home.filePath("Projects");
        QTRY_VERIFY(item(place) && item(place)->isVisible());
        click(place,Qt::NoModifier,Qt::MiddleButton);
        QTRY_COMPARE(model.path(),home.filePath("Projects"));
        key(Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY(model.thisPc());
        key(Qt::Key_Left,Qt::AltModifier);
        QTRY_COMPARE(model.name(),QString("Projects"));
        QTRY_VERIFY(item("files-list")->isVisible());

        click("files-entry-0");
        click("files-entry-2", Qt::ControlModifier);
        QCOMPARE(selection(), QVariantList({0, 2}));
        click("files-entry-4", Qt::ShiftModifier);
        QCOMPARE(selection(), QVariantList({2, 3, 4}));
        key(Qt::Key_C, Qt::ControlModifier);
        QVERIFY(QGuiApplication::clipboard()->mimeData());
        QCOMPARE(QGuiApplication::clipboard()->mimeData()->urls().size(), 3);
        key(Qt::Key_Escape);
        QVERIFY(selection().isEmpty());
        key(Qt::Key_Right);
        QCOMPARE(selection(), QVariantList({0}));
        key(Qt::Key_F2);
        QTRY_VERIFY(dialog());
        key(Qt::Key_Escape);
        QTRY_VERIFY(!dialog());
        key(Qt::Key_Delete);
        QTRY_VERIFY(dialog());
        key(Qt::Key_Return); // Cancellation has initial keyboard focus.
        QTRY_VERIFY(!dialog());
        QVERIFY(home.exists("Projects/Archive"));
        click("files-entry-1", Qt::NoModifier, Qt::RightButton);
        QTRY_VERIFY(dialog());
        key(Qt::Key_Escape);
        QTRY_VERIFY(!dialog());

        key(Qt::Key_T, Qt::ControlModifier);
        key(Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(model.currentTab(), 2);
        key(Qt::Key_Tab, Qt::ControlModifier);
        QCOMPARE(model.currentTab(), 0);
        key(Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(model.currentTab(), 2);
        QTest::qWait(50);
        click("files-tab-1", Qt::NoModifier, Qt::MiddleButton);
        QCOMPARE(model.tabs().size(), 2);
        QCOMPARE(model.currentTab(), 1);
        key(Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(model.currentTab(), 0);
        QTest::qWait(50);
        click("files-entry-2", Qt::NoModifier, Qt::MiddleButton);
        QCOMPARE(model.path(), home.filePath("Projects/Design"));
        key(Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(model.currentTab(), 0);

        QTRY_VERIFY(item("files-input") && item("files-entry-1") && item("files-marquee"));
        QTest::qWait(50);
        const auto blank = item("files-input")->mapToScene(QPointF(9, 8)).toPoint();
        const auto end = center("files-entry-1");
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, blank);
        QTest::mouseMove(window, end);
        QTRY_VERIFY(item("files-marquee")->isVisible());
        QCOMPARE(selection(), QVariantList({0, 1}));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(!item("files-marquee")->isVisible());
        auto *fade = item("files-marquee-fade");
        QVERIFY(fade && fade->isVisible());
        const auto released = fade->boundingRect();
        QTest::mouseMove(window, blank);
        QCOMPARE(fade->boundingRect(), released);
        QTRY_VERIFY_WITH_TIMEOUT(!fade->isVisible(), 1000);
        QCOMPARE(selection(), QVariantList({0, 1}));

        // External drags copy to the exact target and keep their original files.
        auto external = [&](const QString &name, QPoint pos, const QString &destination) {
            QFile source(home.filePath(name));
            QVERIFY(source.open(QIODevice::NewOnly | QIODevice::WriteOnly));
            QCOMPARE(source.write("hello"), 5);
            source.close();
            QMimeData data;
            data.setUrls({QUrl::fromLocalFile(source.fileName())});
            QVERIFY(drop(window, &data, pos));
            QTRY_VERIFY(!model.busy());
            QVERIFY(source.exists());
            QVERIFY(home.exists(destination + "/" + name));
            QTest::qWait(50);
        };
        external("input.txt", center("files-entry-2"), "Projects/Design");
        external("list.txt", blank, "Projects");
        external("side.txt", center("files-drop-" + home.filePath("Downloads")), "Downloads");
        external("tab.txt", center("files-tab-0"), "Projects");
        external("crumb.txt", center("files-breadcrumb-" + home.filePath("Projects")), "Projects");

        // Offscreen Qt has no real compositor. Pass the original QDrag payload
        // through the receiving QML DropArea during the lifetime of the drag.
        QTest::qWait(250);
        click("files-entry-0");
        click("files-entry-1", Qt::ControlModifier);
        QCOMPARE(selection(), QVariantList({0, 1}));
        int started = 0;
        bool accepted = false;
        connect(&model, &FileModel::draggingChanged, window, [&] {
            if (!model.dragging())
                return;
            ++started;
            auto *drag = window->findChild<QDrag *>();
            if (drag && drag->mimeData()->urls().size() == 2)
                accepted = drop(window, drag->mimeData(), center("files-entry-2"));
            QTimer::singleShot(40, window, [window] {
                QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
            });
        });
        const QPoint first = center("files-entry-0");
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, first);
        QTest::mouseMove(window, first + QPoint(1, 1));
        QCOMPARE(started, 0);
        QTest::mouseMove(window, first + QPoint(32, 0));
        QTRY_COMPARE(started, 1);
        QVERIFY(!item("files-marquee")->isVisible());
        QVERIFY(accepted);
        QTRY_VERIFY(!model.busy());
        for (const auto *name : {"Archive", "Code"}) {
            QVERIFY(home.exists(QStringLiteral("Projects/Design/") + name));
            QVERIFY(!home.exists(QStringLiteral("Projects/") + name));
        }
    }

    void outgoingDrag() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath(QStringLiteral("نمونه #1 + 20%.txt"));
        QFile source(path);
        QVERIFY(source.open(QIODevice::NewOnly | QIODevice::WriteOnly));
        source.close();
        FileModel model;
        QVERIFY(model.navigate(directory.path()));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto item = [&](int n) {
            return findItem(window->contentItem(), "files-entry-" + QString::number(n));
        };
        QTRY_VERIFY(item(0));
        auto *input = findItem(window->contentItem(), "files-input");
        QVERIFY(input);
        int started = 0;
        QList<QUrl> received;
        bool grabbed = false;
        connect(&model, &FileModel::draggingChanged, window, [&] {
            if (!model.dragging()) return;
            ++started;
            const auto drags = window->findChildren<QDrag *>();
            if (!drags.isEmpty()) {
                const auto *mime = drags.last()->mimeData();
                if (mime->hasFormat("text/uri-list"))
                    received = mime->urls();
            }
            grabbed = input->property("pressed").toBool();
            QTimer::singleShot(40, window, [window] {
                QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
            });
        });
        // A download can change the sort order before the first motion.
        const auto first = item(0)->mapToScene(item(0)->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, first);
        QFile other(directory.filePath("000.txt"));
        QVERIFY(other.open(QIODevice::NewOnly | QIODevice::WriteOnly));
        other.close();
        QTest::qWait(320);
        QCOMPARE(model.count(), 1);
        QTest::mouseMove(window, first + QPoint(40, 0));
        QTRY_COMPARE(started, 1);
        QCOMPARE(received, QList<QUrl>{QUrl::fromLocalFile(path)});
        QVERIFY(!grabbed);
        QVERIFY(source.exists());
        QTRY_COMPARE(model.count(), 2);
        QTRY_VERIFY(item(1));
        // A second drag must not need a preliminary click to clear the grab.
        const auto next = item(1)->mapToScene(item(1)->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, next);
        QTest::mouseMove(window, next + QPoint(40, 0));
        QTRY_COMPARE(started, 2);
        QVERIFY(!input->property("pressed").toBool());
        QVERIFY(source.exists());
    }

    void contextMenus() {
        const QDir home = QDir::home();
        const auto work = home.filePath("Work");
        const auto projects = home.filePath("Work/Projects");
        const auto downloads = home.filePath("Downloads");
        QVERIFY(home.mkpath(projects));
        QVERIFY(home.mkpath(downloads));
        QFile note(home.filePath("Work/Note.txt"));
        QVERIFY(note.open(QIODevice::NewOnly | QIODevice::WriteOnly));
        note.close();
        FileModel model;
        model.setViewMode(6);
        QVERIFY(model.navigate(work));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->isActive());
        auto item = [&](const QString &name) { return findItem(window->contentItem(), name); };
        auto click = [&](const QString &name, Qt::MouseButton button = Qt::LeftButton) {
            QTRY_VERIFY2_WITH_TIMEOUT(item(name) && item(name)->isVisible(), qPrintable(name), 800);
            QTest::qWait(30);
            auto *it = item(name);
            QVERIFY2(it && it->isEnabled(), qPrintable(name));
            const auto pos = it->mapToScene(it->boundingRect().center()).toPoint();
            QVERIFY2(window->contentItem()->contains(pos), qPrintable(name));
            QTest::mouseClick(window, button, Qt::NoModifier, pos);
        };
        const auto dialog = [&] { return window->property("dialogOpen").toBool(); };
        auto key = [&](Qt::Key k, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QTest::keyClick(window, k, mods);
        };
        click("files-entry-0", Qt::RightButton);
        click("files-context-pin");
        QTRY_VERIFY(model.pinnedPlaces().contains(projects));
        click("files-drop-" + projects, Qt::RightButton);
        click("files-location-copy");
        QCOMPARE(QGuiApplication::clipboard()->text(), projects);
        click("files-drop-" + projects, Qt::RightButton);
        click("files-location-pin");
        QVERIFY(!model.pinnedPlaces().contains(projects));
        click("files-entry-1", Qt::RightButton);
        click("files-context-copy");
        QVERIFY(model.canPaste());
        click("files-drop-" + downloads, Qt::RightButton);
        click("files-location-paste");
        QTRY_VERIFY(!model.busy() && home.exists("Downloads/Note.txt"));
        click("files-breadcrumb-" + home.path(), Qt::RightButton);
        click("files-location-properties");
        click("files-properties-copy");
        QCOMPARE(QGuiApplication::clipboard()->text(), home.path());
        click("files-drop-" + downloads, Qt::RightButton);
        click("files-location-tab");
        QCOMPARE(model.path(), downloads);
        click("files-tab-0", Qt::RightButton);
        click("files-tab-duplicate");
        QCOMPARE(model.path(), work);
        QCOMPARE(model.currentTab(), 1);
        QCOMPARE(model.tabs().size(), 3);
        click("files-tab-1", Qt::RightButton);
        click("files-tab-close-right");
        QCOMPARE(model.tabs().size(), 2);
        click("files-tab-0", Qt::RightButton);
        click("files-tab-close-others");
        QCOMPARE(model.tabs().size(), 1);
        click("files-column-2", Qt::RightButton);
        click("files-column-desc");
        QCOMPARE(model.sortColumn(), 2);
        QVERIFY(model.descending());
        click("files-column-2", Qt::RightButton);
        click("files-column-size");
        QVERIFY(!item("files-column-2")->isVisible());
        item("files-column-0")->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_Menu);
        click("files-column-reset");
        QVERIFY(item("files-column-2")->isVisible());
        click("files-entry-1");
        key(Qt::Key_F10, Qt::ShiftModifier);
        click("files-context-path");
        QCOMPARE(QGuiApplication::clipboard()->text(), note.fileName());
        key(Qt::Key_P, Qt::AltModifier);
        click("files-preview-pane", Qt::RightButton);
        click("files-context-path");
        QCOMPARE(QGuiApplication::clipboard()->text(), note.fileName());
        key(Qt::Key_P, Qt::AltModifier);
        click("files-sort", Qt::RightButton);
        click("files-overflow-sort");
        click("files-sort-0");
        QCOMPARE(model.sortColumn(), 0);
        key(Qt::Key_L, Qt::ControlModifier);
        click("files-address", Qt::RightButton);
        QTRY_VERIFY(dialog());
        QVERIFY(item("files-address")->isVisible());
        key(Qt::Key_Escape);
        QTRY_VERIFY(!dialog());
        QVERIFY(item("files-address")->isVisible());
        key(Qt::Key_Escape);
        QTRY_VERIFY(!item("files-address")->isVisible());
        click("files-status-context", Qt::RightButton);
        click("files-mode-2");
        QCOMPARE(model.viewMode(), 2);
        window->resize(520, 365);
        QTest::qWait(60);
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, QPoint(509, 351));
        click("files-context-view");
        click("files-mode-0");
        QCOMPARE(model.viewMode(), 0);
    }

    void views() {
        const auto examples = QDir::home().filePath("Samples");
        QVERIFY(QDir().mkpath(examples + "/Design"));
        for (int i = 0; i < 100; ++i) {
            QFile note(examples + QString("/Notes %1.md").arg(i));
            QVERIFY(note.open(QIODevice::NewOnly | QIODevice::WriteOnly));
            note.write("Text for preview");
        }
        FileModel model;
        QVERIFY(model.navigate(examples));
        model.setViewMode(0);
        model.setSort(0, false);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->isActive());
        auto item = [&](const QString &name) { return findItem(window->contentItem(), name); };
        auto click = [&](const QString &name) {
            QTRY_VERIFY(item(name) && item(name)->isVisible());
            QTest::qWait(65); // Let the popup polish and position its menu delegates.
            auto *it = item(name);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              it->mapToScene(it->boundingRect().center()).toPoint());
        };
        auto dialog = [&] { return window->property("dialogOpen").toBool(); };
        click("files-entry-0");
        click("files-view");
        QTRY_VERIFY(dialog());
        QCOMPARE(model.viewMode(), 0);
        click("files-mode-6");
        QTRY_COMPARE(model.viewMode(), 6);
        QTRY_VERIFY(!dialog());
        QCOMPARE(window->property("selected").value<QJSValue>().toVariant().toList(), QVariantList({0}));
        QTest::keyClick(window, Qt::Key_Return, Qt::AltModifier);
        QTRY_VERIFY(dialog());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog());
        QTest::keyClick(window, Qt::Key_P, Qt::AltModifier);
        QTRY_VERIFY(item("files-preview-pane") && item("files-preview-pane")->isVisible());
        QTRY_VERIFY(item("files-preview-image") && item("files-preview-image")->isVisible());
        click("files-entry-1");
        QTRY_VERIFY(item("files-preview-text") && item("files-preview-text")->isVisible());
        QCOMPARE(item("files-preview-text")->property("text").toString(), QString("Text for preview"));
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(dialog());
        QTRY_VERIFY(item("files-peek-text") && item("files-peek-text")->isVisible());
        QCOMPARE(item("files-peek-text")->property("text").toString(), QString("Text for preview"));
        QTest::keyClick(window, Qt::Key_Left);
        QTRY_COMPARE(item("files-peek-text")->property("text").toString(), QString("Empty folder"));
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!dialog());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(dialog());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog());
        click("files-entry-0");
        QVERIFY(!item("files-preview-text")->isVisible());
        QTest::keyClick(window, Qt::Key_P, Qt::AltModifier);
        QTRY_VERIFY(!item("files-preview-pane")->isVisible());
        click("files-sort");
        QTRY_VERIFY(dialog());
        QCOMPARE(model.sortColumn(), 0);
        click("files-sort-3");
        QTRY_COMPARE(model.sortColumn(), 3);
        QTRY_VERIFY(!dialog());
        QTest::qWait(50);
        click("files-column-1");
        QTRY_COMPARE(model.sortColumn(), 1);
        auto *listing = item("files-list");
        auto *header = item("files-headings");
        QVERIFY(listing && header && header->isVisible());
        const auto origin = listing->property("originY").toDouble();
        const auto local = listing->mapToScene(listing->boundingRect().center());
        QWheelEvent wheel(local, window->mapToGlobal(local.toPoint()), {}, QPoint(0, -120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QGuiApplication::sendEvent(window, &wheel);
        QTRY_VERIFY(listing->property("contentY").toDouble() - origin > 130);
        QCOMPARE(header->y(), 0.);
        // Accumulate two wheel notches exactly. Real pixel input must
        // interrupt any motion without snapping back to a stale destination.
        QGuiApplication::sendEvent(window, &wheel);
        QTRY_COMPARE(listing->property("contentY").toDouble() - origin, 360.);
        QGuiApplication::sendEvent(window, &wheel);
        QWheelEvent touch(local, window->mapToGlobal(local.toPoint()), QPoint(0,29), QPoint(0,120),
                          Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        QGuiApplication::sendEvent(window, &touch);
        QCOMPARE(listing->property("contentY").toDouble() - origin, 331.);
        QTest::qWait(230);
        QCOMPARE(listing->property("contentY").toDouble() - origin, 331.);
        QTest::keyClick(window, Qt::Key_End);
        QTRY_VERIFY(item("files-entry-100"));
        QTest::keyClick(window, Qt::Key_Home);
        QTRY_VERIFY(item("files-entry-0"));
        for (int mode = 0; mode <= 8; ++mode) {
            QTest::keyClick(window, Qt::Key(Qt::Key_0 + mode), Qt::ShiftModifier | Qt::ControlModifier);
            QTRY_COMPARE(model.viewMode(), mode);
            QTRY_VERIFY(item("files-entry-0"));
        }
        click("files-new");
        QTRY_VERIFY(dialog());
        click("files-new-file");
        QTRY_VERIFY(item("files-name") && item("files-name")->isVisible());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(QFileInfo::exists(examples + "/New Text Document.txt"));
    }

    void dropShelf() {
        QDir folder(QDir::home().filePath("Shelf"));
        QVERIFY(folder.mkpath("Collection"));
        QVERIFY(folder.mkpath("Second"));
        FileModel model;
        QVERIFY(model.navigate(folder.path()));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *files = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(files && QTest::qWaitForWindowExposed(files));
        QTRY_VERIFY(files->isActive());
        QVERIFY(model.revealItems({folder.filePath("Collection")}, false));
        QTest::keyClick(files, Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(model.shelf().size(), 1);
        QQuickWindow *shelf = nullptr;
        for (auto *w : QGuiApplication::topLevelWindows())
            if (w->objectName() == "files-drop-shelf")
                shelf = qobject_cast<QQuickWindow *>(w);
        QVERIFY(shelf && QTest::qWaitForWindowExposed(shelf));
        auto *intake = findItem(shelf->contentItem(), "drop-intake");
        QVERIFY(intake);
        QMimeData payload;
        payload.setUrls({QUrl::fromLocalFile(folder.filePath("Second"))});
        QVERIFY(drop(shelf, &payload, intake->mapToScene(intake->boundingRect().center()).toPoint()));
        QCOMPARE(model.shelf().size(), 2);
        QVERIFY(shelf->close());
        QTRY_VERIFY(model.shelf().isEmpty());
        QVERIFY(folder.exists("Second") && folder.exists("Collection"));
    }

    void previewLimits() {
        const QDir folder(QDir::home().filePath("Preview limits"));
        QVERIFY(folder.mkpath("."));
        auto write = [&](const QString &name, const QByteArray &data) {
            QFile file(folder.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            QCOMPARE(file.write(data), data.size());
        };
        write("a.md", QByteArray(12287,'m') + QString("متن").toUtf8());
        write("b.txt", QByteArray("a\0b",3));
        write("c.pdf", "Title");
        QVERIFY(QFile::link(folder.filePath("a.md"), folder.filePath("d.txt")));
        FileModel model;
        QVERIFY(model.navigate(folder.path()));
        model.setSort(0, false);
        QSignalSpy updates(&model, &FileModel::previewReady);
        QVERIFY(model.previewText(0));
        QTRY_COMPARE(updates.size(), 1);
        const auto sample = updates.takeFirst()[1].toMap();
        QCOMPARE(sample["text"].toString(), QString(12287,'m'));
        QVERIFY(sample["truncated"].toBool());
        QVERIFY(model.previewText(1));
        QTRY_COMPARE(updates.size(), 1);
        QVERIFY(updates.takeFirst()[1].toMap().isEmpty());
        QCOMPARE(model.previewText(2), 0);
        QCOMPARE(model.previewText(3), 0);
        QCOMPARE(model.previewText(-1), 0);
    }

    void automaticWheel() {
        QQmlPropertyMap store;
        store.insert("options", QVariantMap{{"scrollDuration", 250}, {"smoothScroll", true}});
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("lumaAppearance",&store);
        engine.loadData(R"(import QtQuick
            Window {
                visible: true; width: 280; height: 220
                Flickable {
                    id: panel
                    objectName: "surface"
                    anchors.fill: parent
                    clip: true
                    contentHeight: 1800
                    boundsBehavior: Flickable.StopAtBounds
                    SmoothWheel { view: panel }
                    Rectangle { width: 150; height: 1200; color: "red" }
                }
            })", QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/WheelHost.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *panel = findItem(window->contentItem(), "surface");
        QVERIFY(panel);
        auto y = [&] { return panel->property("contentY").toDouble(); };
        const QPointF point(110,100);
        auto scroll = [&](int angle, int pixels = 0) {
            QWheelEvent wheel(point, window->mapToGlobal(point.toPoint()), QPoint(0,pixels),
                              QPoint(0,angle), Qt::NoButton, Qt::NoModifier,
                              pixels ? Qt::ScrollUpdate : Qt::NoScrollPhase, false);
            QGuiApplication::sendEvent(window, &wheel);
        };
        scroll(-120);
        QCOMPARE(y(), 0.);
        QTRY_COMPARE(y(), 120.);
        scroll(-120);
        scroll(-120);
        QTRY_COMPARE(y(), 360.);
        scroll(120);
        QTest::qWait(40);
        QVERIFY(y() <= 360.);
        scroll(-120);
        const auto end = y() + 120.;
        QTRY_VERIFY(qAbs(y() - end) <= 1.);
        scroll(120,30);
        QVERIFY(qAbs(y() - end + 30.) <= 1.);
        // A gesture in the same direction takes over from the current pixel,
        // even if the previous mouse notch has yet to complete.
        scroll(-120);
        const auto start = y();
        scroll(-120,-13);
        QCOMPARE(y(), start + 13.);
        store.insert("options", QVariantMap{{"smoothScroll",false}});
        scroll(-120);
        QCOMPARE(y(), start + 133.);
    }

    void liveFilePaletteAndPlaces() {
        const QDir home = QDir::home();
        for (const auto *name : {"Projects", "Documents", "Downloads", "Pictures", "Desktop", "Music", "Videos"})
            QVERIFY(home.mkpath(name));
        FileModel model;
        const auto folder = home.filePath("Documents");
        QVERIFY(model.navigate(folder));
        QQmlPropertyMap store;
        auto change = [&](int palette, int pack) {
            store.insert("options", QVariantMap{{"material", false}, {"animations", false},
                                               {"palette", palette}, {"iconPack", pack}});
        };
        change(9, 0);
        QQmlApplicationEngine engine;
        AccentIcons::install(&engine, QDir(QStringLiteral(LUMA_QML_DIR "/icons")));
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.rootContext()->setContextProperty("lumaAppearance", &store);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(966, 840);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto item = [&](const QString &name) { return findItem(window->contentItem(), name); };
        // Private previews intentionally skip host disk discovery.
        auto *drives = item("files-sidebar-drives");
        QVERIFY(drives);
        const QVariantMap disk{{"path","/"},{"label","System (/)"},{"ratio",.4},{"space","60 GB free"}};
        QVERIFY(drives->setProperty("model", QVariantList{disk}));
        QStringList icons{"files-place-this-pc-icon", "files-drive-icon-/"};
        for (const auto &place : model.places())
            icons << "files-place-icon-" + place.toMap().value("path").toString();
        QVERIFY(icons.contains("files-place-icon-" + folder));

        // An empty Item can still have the expected width and height. Look for
        // painted pixels against the background next to each icon, including
        // the selected row. Use the actual frame size for fractional scaling.
        auto missingArt = [&]() -> QString {
            const auto frame = window->grabWindow();
            if (frame.isNull()) return "empty frame";
            const qreal scale = qreal(frame.width()) / window->width();
            for (const auto &name : icons) {
                auto *art = item(name);
                if (!art || !art->isVisible() || art->width() < 12 || art->height() < 12)
                    return name;
                const auto area = art->mapRectToScene(art->boundingRect());
                const auto box = QRectF(area.topLeft() * scale, area.size() * scale).toAlignedRect();
                if (box.left() < 2 || !frame.rect().contains(box)) return name;
                int ink = 0;
                for (int y = box.top(); y <= box.bottom(); ++y) {
                    const auto bg = frame.pixelColor(box.left()-2, y);
                    for (int x = box.left(); x <= box.right(); ++x) {
                        const auto pixel = frame.pixelColor(x, y);
                        if (qAbs(pixel.red()-bg.red()) + qAbs(pixel.green()-bg.green()) +
                            qAbs(pixel.blue()-bg.blue()) > 90) ++ink;
                    }
                }
                if (ink < 12) return name;
            }
            return {};
        };
        for (const int palette : {9, 8, 9}) {
            change(palette, 0);
            for (const auto *name : {"files-canvas", "files-pathbar", "files-toolbar"}) {
                auto *surface = item(name);
                QVERIFY2(surface && surface->isVisible(), name);
                QTRY_COMPARE(surface->property("color").value<QColor>().lightness() > 150, palette == 8);
            }
            QTRY_COMPARE(missingArt(), QString());
            QCOMPARE(model.path(), folder);
        }
        change(8, 1);
        QTRY_COMPARE(missingArt(), QString());
    }

    void folderArtwork() {
        const auto dir = QDir::home().filePath("Artwork");
        QVERIFY(QDir().mkpath(dir + "/Album"));
        const auto photo = dir + "/Album/Photo.png";
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(photo));
        FileModel model;
        QVERIFY(model.navigate(dir));
        model.setViewMode(1);
        QQmlPropertyMap store;
        auto thumbnails = [&](bool enabled) {
            store.insert("options", QVariantMap{{"material",false},{"animations",false},
                                               {"filesThumbnails",enabled}});
        };
        thumbnails(true);
        QQmlApplicationEngine engine;
        AccentIcons::install(&engine, QDir(QStringLiteral(LUMA_QML_DIR "/icons")));
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.rootContext()->setContextProperty("lumaAppearance", &store);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto artwork = [&]() { return findItem(window->contentItem(), "folderArtwork"); };
        auto populated = [&]() { return artwork() && artwork()->property("populated").toBool(); };
        // Verify the actual rendered photo, not only the async provider result.
        auto photoVisible = [&]() {
            auto *icon = findItem(window->contentItem(), "files-icon-0");
            if (!icon || !icon->isVisible()) return false;
            const auto frame = window->grabWindow();
            if (frame.isNull()) return false;
            const qreal scale = qreal(frame.width()) / window->width();
            const auto area = icon->mapRectToScene(icon->boundingRect());
            const auto box = QRectF(area.topLeft()*scale, area.size()*scale).toAlignedRect() & frame.rect();
            int red = 0;
            for (int y = box.top(); y <= box.bottom(); ++y)
                for (int x = box.left(); x <= box.right(); ++x) {
                    const auto pixel = frame.pixelColor(x,y);
                    if (pixel.red() > 200 && pixel.green() < 60 && pixel.blue() < 60) ++red;
                }
            return red > 100;
        };
        QTRY_VERIFY(populated());
        QTRY_VERIFY(photoVisible());
        thumbnails(false);
        QTRY_VERIFY(!artwork());
        QTRY_VERIFY(!photoVisible());
        thumbnails(true);
        QTRY_VERIFY(populated());
        QVERIFY(QFile::remove(photo));
        QTRY_VERIFY(artwork() && !populated());
        QTRY_VERIFY(!photoVisible());
        QCOMPARE(model.path(), dir);
        QCOMPARE(model.count(), 1);
    }

    void liveFilePreferences() {
        const QString dir = QDir::home().filePath("Preferences");
        QVERIFY(QDir().mkpath(dir + "/Folder.v1"));
        QImage picture(32, 32, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(picture.save(dir + "/Photo.one.png"));
        for (int i = 0; i < 32; ++i) {
            QFile f(dir + "/Text" + QString::number(i) + ".md");
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        }
        FileModel model;
        QVERIFY(model.navigate(dir));
        model.setViewMode(0);
        model.setSort(0, false);
        QQmlPropertyMap store;
        QVariantMap prefs{{"material", false}, {"animations", false}};
        const auto apply = [&](const QVariantMap &changes) {
            prefs.insert(changes);
            store.insert("options", prefs);
        };
        apply({});
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.rootContext()->setContextProperty("lumaAppearance", &store);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->isActive());
        auto item = [&](const QString &name) { return findItem(window->contentItem(), name); };
        auto click = [&](const QString &name, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QTRY_VERIFY(item(name) && item(name)->isVisible());
            QTest::qWait(30);
            auto *target = item(name);
            QVERIFY(target);
            QTest::mouseClick(window, Qt::LeftButton, mods,
                              target->mapToScene(target->boundingRect().center()).toPoint());
        };
        auto selected = [&] {
            return window->property("selected").value<QJSValue>().toVariant().toList();
        };

        QTRY_VERIFY(item("files-label-1") && item("files-icon-0") && item("files-thumbnail-1"));
        QCOMPARE(item("files-label-1")->property("text").toString(), QString("Photo.one.png"));
        QVERIFY(!item("files-thumbnail-1")->property("source").toUrl().isEmpty());
        QCOMPARE(item("files-icon-0")->width(), 110.);
        apply({{"filesIconScale", 120}, {"filesRowHeight", 52}, {"filesSidebarWidth", 198},
               {"filesScrollSpeed", 200}, {"filesExtensions", false}, {"filesThumbnails", false},
               {"filesSingleClick", true}, {"filesCheckboxes", true}, {"filesStatus", false}});
        QTRY_VERIFY(item("files-entry-1") && item("files-icon-0") && item("files-thumbnail-1"));
        QTRY_COMPARE(item("files-icon-0")->width(), 132.);
        QCOMPARE(item("files-entry-1")->height(), 48.);
        QCOMPARE(item("files-sidebar")->width(), 198.);
        QVERIFY(!item("files-status")->isVisible());
        QCOMPARE(item("files-label-0")->property("text").toString(), QString("Folder.v1"));
        QCOMPARE(item("files-label-1")->property("text").toString(), QString("Photo.one"));
        QVERIFY(item("files-thumbnail-1")->property("source").toUrl().isEmpty());
        QCOMPARE(model.entryName(1), QString("Photo.one.png"));
        apply({{"filesSelectionRadius", 10}, {"filesSelectionColor", "#ff4466"}});
        click("files-check-0");
        QCOMPARE(item("files-entry-0")->property("radius").toDouble(), 10.);
        const auto tint = item("files-entry-0")->property("color").value<QColor>();
        QVERIFY(tint.red() > tint.green());
        apply({{"filesItemStyle", false}});
        QTRY_COMPARE(item("files-entry-0")->property("radius").toDouble(), 5.);
        click("files-check-1");
        QCOMPARE(selected(), QVariantList({0, 1}));
        click("files-entry-0", Qt::ControlModifier);
        QCOMPARE(selected(), QVariantList({1}));
        QCOMPARE(model.path(), dir);
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(item("files-name") && item("files-name")->isVisible());
        QCOMPARE(item("files-name")->property("text").toString(), QString("Photo.one.png"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!window->property("dialogOpen").toBool());
        click("files-check-all-0");
        QCOMPARE(selected().size(), model.count());
        click("files-check-all-0");
        QVERIFY(selected().isEmpty());
        apply({{"animations", true}, {"marqueeFade", false}, {"marqueeColor", "#29de83"}});
        const auto start = item("files-input")->mapToScene(QPointF(8,8)).toPoint();
        auto *firstFolder = item("files-entry-0");
        QVERIFY(firstFolder);
        const auto end = firstFolder->mapToScene(firstFolder->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(window, end);
        QTRY_VERIFY(item("files-marquee")->isVisible());
        const auto color = item("files-marquee")->property("color").value<QColor>();
        QVERIFY(color.green() > color.red());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(!item("files-marquee-fade")->isVisible());
        QCOMPARE(selected(), QVariantList({0}));
        QTest::keyClick(window, Qt::Key_Escape);
        apply({{"animations", false}});
        apply({{"filesPreview", true}, {"filesNavigation", false}});
        QTRY_VERIFY(item("files-preview-pane")->isVisible() && !item("files-sidebar")->isVisible());
        QTest::keyClick(window, Qt::Key_P, Qt::AltModifier);
        QTRY_VERIFY(!item("files-preview-pane")->isVisible());
        apply({{"filesStatus", true}});
        QTRY_VERIFY(item("files-status")->isVisible());
        QVERIFY(!item("files-preview-pane")->isVisible());
        apply({{"filesPreview", false}});
        apply({{"filesPreview", true}});
        QTRY_VERIFY(item("files-preview-pane")->isVisible());

        auto *listing = item("files-list");
        const auto pos = listing->mapToScene(listing->boundingRect().center());
        const auto origin = listing->property("originY").toDouble();
        QWheelEvent wheel(pos, window->mapToGlobal(pos.toPoint()), {}, QPoint(0, -120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QGuiApplication::sendEvent(window, &wheel);
        QTRY_COMPARE(listing->property("contentY").toDouble() - origin, 360.);
        QTest::keyClick(window, Qt::Key_Home);
        click("files-entry-0");
        QTRY_COMPARE(model.path(), dir + "/Folder.v1");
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
    qputenv("LUMA_PRIVATE_PREVIEW", "1");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    FileViewTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "FileViewTest.moc"
