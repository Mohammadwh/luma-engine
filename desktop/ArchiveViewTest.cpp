#include "ArchiveJob.h"
#include "FileModel.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace {
QQuickItem *findItem(QQuickItem *item, const QString &name) {
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems())
        if (auto *found = findItem(child, name))
            return found;
    return nullptr;
}
} // namespace

class ArchiveViewTest : public QObject {
    Q_OBJECT
  private slots:
    void explorerArchiveActions() {
        const QDir projects(QDir::home().filePath("Projects"));
        QVERIFY(QDir().mkpath(projects.path()));
        const QStringList originals{"First.txt", "یادداشت.txt"};
        for (const auto &name : originals) {
            QFile file(projects.filePath(name));
            QVERIFY(file.open(QIODevice::NewOnly | QIODevice::WriteOnly));
            QCOMPARE(file.write(name.toUtf8()), name.toUtf8().size());
        }

        FileModel model;
        QCOMPARE(model.path(), projects.path());
        auto *job = model.archives();
        QSignalSpy published(job, &ArchiveJob::published);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("filesModel", &model);
        engine.load(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/Files.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1160, 820);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->isActive());
        auto item = [&](const QString &name) { return findItem(window->contentItem(), name); };
        auto visible = [&](const QString &name) { return item(name) && item(name)->isVisible(); };
        auto click = [&](const QString &name, Qt::MouseButton button = Qt::LeftButton,
                         Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QTRY_VERIFY2_WITH_TIMEOUT(visible(name) && item(name)->isEnabled(), qPrintable(name), 1500);
            // Menu delegates become visible before Qt Quick polishes their positions.
            QTest::qWait(45);
            auto *control = item(name);
            QVERIFY2(control && control->isVisible() && control->isEnabled(), qPrintable(name));
            const auto pos = control->mapToScene(control->boundingRect().center()).toPoint();
            QVERIFY2(window->contentItem()->contains(pos), qPrintable(name));
            QTest::mouseClick(window, button, mods, pos);
        };
        auto selection = [&] {
            return window->property("selected").value<QJSValue>().toVariant().toList();
        };
        auto dialog = [&] { return window->property("dialogOpen").toBool(); };
        auto entry = [&](const QString &path) {
            for (int i = 0; i < model.count(); ++i)
                if (model.entryPath(i) == path)
                    return QString("files-entry-%1").arg(i);
            return QStringLiteral("missing-entry");
        };
        auto revealed = [&](const QString &path) {
            const auto current = selection();
            return current.size() == 1 && model.entryPath(current.first().toInt()) == path &&
                   visible(entry(path));
        };
        auto checkExtraction = [&](bool available) {
            for (auto name : {"files-extract", "files-context-extract", "files-context-here",
                              "files-context-quick"})
                QTRY_VERIFY2_WITH_TIMEOUT(visible(name) == available, name, 1000);
        };

        // A background menu must not offer actions on an earlier selection.
        QTRY_VERIFY(visible("files-entry-1"));
        click("files-entry-0");
        auto *input = item("files-input");
        QVERIFY(input);
        const auto blank = input->mapToScene(QPointF(12, input->height() - 20)).toPoint();
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, blank);
        QTRY_VERIFY(visible("files-context-view"));
        QVERIFY(selection().isEmpty());
        QVERIFY(!visible("files-context-zip"));
        checkExtraction(false);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog());

        click("files-entry-0", Qt::RightButton);
        QTRY_VERIFY(visible("files-context-zip"));
        checkExtraction(false);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog());
        click("files-entry-1", Qt::LeftButton, Qt::ControlModifier);
        click("files-entry-1", Qt::RightButton);
        QTRY_VERIFY(visible("files-context-zip"));
        QCOMPARE(selection().size(), 2);
        checkExtraction(false);
        click("files-context-zip");
        QTRY_VERIFY(visible("archive-target"));
        QCOMPARE(job->mode(), "zip");
        const auto zip = projects.filePath("Archive.zip");
        QCOMPARE(item("archive-target")->property("text").toString(), zip);
        click("archive-confirm");
        QTRY_VERIFY_WITH_TIMEOUT(published.size() == 1 || !job->error().isEmpty(), 5000);
        QVERIFY2(job->error().isEmpty(), qPrintable(job->error()));
        QTRY_VERIFY(!dialog() && revealed(zip));
        QTRY_VERIFY(visible("files-extract"));

        click("files-extract");
        QTRY_VERIFY(visible("archive-target"));
        QCOMPARE(job->mode(), "extract");
        const auto extracted = projects.filePath("Archive");
        QCOMPARE(job->destination(), extracted);
        click("archive-cancel");
        QTRY_VERIFY(!dialog());
        QVERIFY(!projects.exists("Archive"));
        QCOMPARE(published.size(), 1);

        click(entry(zip), Qt::RightButton);
        checkExtraction(true);
        click("files-context-quick");
        QTRY_COMPARE_WITH_TIMEOUT(job->mode(), QStringLiteral("quick"), 1000);
        QTRY_VERIFY_WITH_TIMEOUT(published.size() == 2 || !job->error().isEmpty(), 5000);
        QVERIFY2(job->error().isEmpty(), qPrintable(job->error()));
        QCOMPARE(model.path(), projects.path());
        QTRY_VERIFY(!dialog() && revealed(extracted));
        QVERIFY(!visible("files-extract"));
        for (const auto &name : originals) {
            QFile file(QDir(extracted).filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), name.toUtf8());
        }

        // Extract all suggests a fresh folder and opens it when requested.
        click(entry(zip), Qt::RightButton);
        click("files-context-extract");
        QTRY_VERIFY(visible("archive-show"));
        QVERIFY(item("archive-show")->property("checked").toBool());
        const auto next = job->destination();
        QVERIFY(next != extracted && !QFileInfo::exists(next));
        click("archive-confirm");
        QTRY_VERIFY_WITH_TIMEOUT(published.size() == 3 || !job->error().isEmpty(), 5000);
        QVERIFY2(job->error().isEmpty(), qPrintable(job->error()));
        QTRY_VERIFY(!dialog() && model.path() == next);
        QCOMPARE(model.count(), originals.size());
        for (const auto &name : originals)
            QTRY_VERIFY(visible(entry(QDir(next).filePath(name))));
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
    ArchiveViewTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "ArchiveViewTest.moc"
