#include "FileModel.h"
#include "DriveCatalog.h"
#include <QClipboard>
#include <QImage>
#include <QMimeData>
#include <QDeadlineTimer>
#include <QKeyEvent>
#include <QWindow>
#include <QGuiApplication>
#include <QThread>
#include <sys/stat.h>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <utility>

#define CHECK(expr)                                                                                     \
    do {                                                                                                \
        if (!(expr)) {                                                                                  \
            qCritical("Failure at %d: %s", __LINE__, #expr);                                            \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)

int main(int argc, char **argv) {
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    qputenv("HOME", tmp.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
    qputenv("XDG_DATA_HOME", (tmp.path() + "/data").toUtf8());
    qputenv("XDG_CACHE_HOME", (tmp.path() + "/cache").toUtf8());
    qputenv("XDG_RUNTIME_DIR", tmp.path().toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("LUMA_PRIVATE_PREVIEW","1");
    QGuiApplication app(argc, argv);
    QDir home(tmp.path());
    CHECK(home.mkpath("Projects/Alpha"));
    CHECK(home.mkpath("Projects/cmd"));
    CHECK(home.mkpath("Projects/.private"));
    CHECK(home.mkpath("Projects/شخصی"));
    QFile note(home.filePath("Projects/Note.md"));
    CHECK(note.open(QIODevice::WriteOnly));
    note.close();

    // Distinct volumes, a Btrfs subvolume and inaccessible system partitions.
    QVariantList mounted{
        QVariantMap{{"path","/home"},{"device","/dev/root"},{"free",40},{"total",100}},
        QVariantMap{{"path","/"},{"device","/dev/root"},{"free",40},{"total",100}},
        QVariantMap{{"path","/mnt/Photos"},{"device","/dev/photo"},{"free",22},{"total",400}}
    };
    const auto json = R"({"blockdevices":[
        {"path":"/dev/root","type":"disk","fstype":"btrfs","mountpoints":["/"],"size":100},
        {"path":"/dev/raw","type":"part","fstype":"swap","mountpoints":[null],"size":1200},
        {"path":"/dev/efi","type":"part","fstype":"vfat","parttype":"0xef","mountpoints":[null],"size":1024},
        {"path":"/dev/test","type":"part","fstype":"ntfs","label":"Backup","mountpoints":[null],"size":8771},
        {"path":"/dev/../bad","type":"part","fstype":"ext4","mountpoints":[null],"size":1200}
    ]})";
    auto drives = DriveCatalog::merge(mounted,json,true);
    CHECK(drives.size()==3 && drives.first().toMap()["path"]=="/");
    CHECK(qFuzzyCompare(drives.first().toMap()["ratio"].toDouble(),.6));
    CHECK(drives.at(1).toMap()["label"]=="Photos" && drives.at(1).toMap()["mounted"].toBool());
    CHECK(drives.last().toMap()["label"]=="Backup" && drives.last().toMap()["canMount"].toBool());
    CHECK(!DriveCatalog::merge(mounted,json,false).last().toMap()["canMount"].toBool());
    CHECK(DriveCatalog::merge(mounted,"bad json",true).size()==2);
    FileModel computer;
    CHECK(computer.submit("This PC") && computer.thisPc() && computer.count()==0);
    CHECK(computer.name()=="This PC" && computer.directoryUrl().isEmpty());
    CHECK(computer.breadcrumbs().size()==1 && computer.canBack());
    CHECK(!computer.newFile("example") && !computer.newFolder("example"));
    CHECK(!computer.paste(computer.path()) && computer.drives().isEmpty());
    computer.mountDrive("/dev/fake");
    CHECK(!computer.mounting());
    computer.newTab();
    CHECK(computer.thisPc() && !computer.canBack());
    CHECK(computer.navigate("/") && computer.breadcrumbs().first().toMap()["path"]=="computer:///");
    computer.up();
    CHECK(computer.thisPc());
    computer.closeTab(1);
    computer.step(-1);
    CHECK(computer.name()=="Projects" && computer.canForward());
    computer.step(1);
    CHECK(computer.thisPc());

    FileModel browser;
    CHECK(browser.name() == "Projects" && browser.count() == 4);
    CHECK(browser.rowCount() == 3);
    browser.setColumns(2);
    CHECK(browser.rowCount() == 4);
    for (int i = 0; i < browser.rowCount(); ++i) {
        const auto roles = browser.roleNames();
        const auto index = browser.index(i, 0);
        const auto cells = browser.data(index, roles.key("entries")).toList();
        const auto kind = browser.data(index, roles.key("kind")).toString();
        CHECK((kind == "headings") == cells.isEmpty());
        if (kind == "folders")
            CHECK(cells.first().toMap().value("folder").toBool());
    }
    browser.filter("NOTE");
    CHECK(browser.count() == 1);
    browser.filter("");
    browser.toggleHidden();
    CHECK(browser.count() == 5);
    browser.toggleTiles();
    CHECK(browser.rowCount() == 6);
    CHECK(browser.navigate("cmd")); // opening a folder by name never executes a command
    CHECK(browser.name() == "cmd" && browser.count() == 0);
    browser.newTab();
    CHECK(browser.tabs().size() == 2 && browser.currentTab() == 1 && !browser.canBack());
    browser.up();
    CHECK(browser.canBack() && browser.name() == "Projects");
    browser.step(-1);
    CHECK(browser.canForward() && browser.name() == "cmd");
    CHECK(!browser.submit("cmd ; anything"));
    CHECK(!browser.newFolder("../escape") && !home.exists("Projects/escape"));
    CHECK(browser.newFolder("Files & notes") && !browser.newFolder("Files & notes"));
    CHECK(browser.count() == 1);
    browser.openEntry(0);
    CHECK(browser.name() == "Files & notes" && !browser.canForward());
    browser.closeTab(1);
    CHECK(browser.tabs().size() == 1 && browser.name() == "cmd");
    browser.step(-1);
    CHECK(browser.name() == "Projects");
    CHECK(!browser.openTab("relative") && !browser.openTab(home.filePath("missing")));
    const auto alpha = home.filePath("Projects/Alpha");
    CHECK(browser.openTab(alpha) && browser.name() == "Alpha" && !browser.canBack());
    browser.up();
    browser.duplicateTab(1);
    CHECK(browser.currentTab() == 2 && browser.tabs().size() == 3 && browser.canBack());
    browser.step(-1);
    CHECK(browser.path() == alpha && browser.tabs()[1].toMap()["path"] == home.filePath("Projects"));
    browser.closeAdjacentTabs(1, true);
    CHECK(browser.tabs().size() == 2 && browser.currentTab() == 1);
    browser.closeAdjacentTabs(0, false);
    CHECK(browser.tabs().size() == 1 && browser.currentTab() == 0 && browser.name() == "Projects");
    CHECK(browser.folderProperties(alpha)["label"] == "Alpha");
    CHECK(browser.folderProperties(home.filePath("Projects/Note.md")).isEmpty());
    browser.copyPath(alpha);
    CHECK(QGuiApplication::clipboard()->text() == alpha && !browser.canPaste());
    browser.togglePlace(alpha);
    CHECK(browser.pinnedPlaces() == QStringList{alpha});
    CHECK(FileModel().places().first().toMap()["path"] == alpha);
    browser.togglePlace(alpha);
    CHECK(browser.pinnedPlaces().isEmpty());
    CHECK(browser.navigate("~/Projects/شخصی"));
    CHECK(browser.breadcrumbs().size() == 3);
    // All operations and the freedesktop trash live under the temporary HOME.
    auto finish = [&] {
        QDeadlineTimer deadline(6000);
        while (browser.busy() && !deadline.hasExpired()) {
            app.processEvents();
            QThread::msleep(1);
        }
        return !browser.busy();
    };
    auto write = [&](const QString &rel, const QByteArray &data) {
        QFile file(home.filePath(rel));
        return file.open(QIODevice::NewOnly | QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    auto read = [&](const QString &rel) {
        QFile file(home.filePath(rel));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    auto url = [&](const QString &rel) { return QUrl::fromLocalFile(home.filePath(rel)); };
    CHECK(home.mkpath("data"));
    CHECK(home.mkpath("from/tree/nested"));
    CHECK(home.mkpath("to"));
    CHECK(write("from/tree/nested/.hidden", "private"));
    CHECK(write("from/tree/nested/سلام #4", "hello"));
    CHECK(write("from/one.txt", QByteArray(800000, 'x')));
    CHECK(write("from/two", "two"));
    CHECK(write("outside", "untouched"));
    CHECK(QFile::link(home.filePath("outside"), home.filePath("from/tree/link")));
    CHECK(QFile::link(home.filePath("from/tree"), home.filePath("from/tree/cycle")));
    const QString dest = home.filePath("to");
    const auto files = QList<QUrl>{url("from/tree"), url("from/one.txt")};
    CHECK(browser.sameVolume(files, dest));
    CHECK(home.mkpath("shelf"));
    browser.showDrop(files);
    CHECK(browser.shelf().size() == 2);
    CHECK(browser.addToDrop(files) && browser.shelf().size() == 2);
    CHECK(!browser.addToDrop({url("outside"), QUrl("https://invalid.test/file")}));
    CHECK(!browser.addToDrop({url("missing")}) && browser.shelf().size() == 2);
    browser.copyDrop(url("shelf"));
    CHECK(finish() && home.exists("from/one.txt") && read("shelf/one.txt") == read("from/one.txt"));
    CHECK(read("shelf/tree/nested/سلام #4") == "hello");
    browser.removeFromDrop(0);
    CHECK(browser.shelf().size() == 1 && home.exists("from/tree"));
    browser.closeDrop();
    CHECK(browser.shelf().isEmpty() && home.exists("from/one.txt"));
    const auto unicodeUrl = url("from/tree/nested/سلام #4");
    CHECK(browser.decodeTransfer(QString::fromLatin1(unicodeUrl.toEncoded()) + "\n") ==
          QList<QUrl>{unicodeUrl});
    CHECK(browser.decodeTransfer("file://remote/data\n").isEmpty());
    CHECK(browser.decodeTransfer("file:///data%00file\n").isEmpty());
    CHECK(!browser.dropUrls({QUrl("https://example.invalid/test")}, dest, true));
    CHECK(!browser.dropUrls({QUrl("file://remote/tmp/file")}, dest, false));
    CHECK(!browser.dropUrls({QUrl("file:///tmp/test%00end")}, dest, false));
    CHECK(browser.dropUrls(files, dest, true)); // untrusted external move becomes copy
    CHECK(browser.busy() && !browser.dropUrls(files, dest, true));
    CHECK(finish() && browser.message() == "Copied successfully.");
    CHECK(read("to/one.txt") == QByteArray(800000, 'x') && home.exists("from/one.txt"));
    CHECK(read("to/tree/nested/سلام #4") == "hello" && read("to/tree/nested/.hidden") == "private");
    CHECK(QFileInfo(home.filePath("to/tree/link")).isSymLink());
    CHECK(QFileInfo(home.filePath("to/tree/cycle")).isSymLink());
    CHECK(browser.dropUrls({url("from/tree")}, home.filePath("from/tree/nested"), false));
    CHECK(finish() && !home.exists("from/tree/nested/tree"));
    CHECK(QFile::link(home.filePath("from/tree/nested"), home.filePath("alias")));
    CHECK(browser.dropUrls({url("from/tree")}, home.filePath("alias"), false));
    CHECK(finish() && !home.exists("from/tree/nested/tree"));
    CHECK(browser.dropUrls({url("from/two"), url("from/one.txt")}, dest, false));
    CHECK(finish() && !home.exists("to/two")); // detect a conflict before starting the batch
    CHECK(QFile::link(home.filePath("nonexistent"), home.filePath("to/two")));
    CHECK(browser.dropUrls({url("from/two")}, dest, false));
    CHECK(finish() && QFileInfo(home.filePath("to/two")).isSymLink());
    CHECK(home.remove("to/two"));
    CHECK(home.mkpath("pipe-test"));
    CHECK(::mkfifo(QFile::encodeName(home.filePath("pipe-test/fifo")).constData(), 0600) == 0);
    CHECK(browser.dropUrls({url("pipe-test")}, dest, false));
    CHECK(finish() && !home.exists("to/pipe-test"));
    CHECK(QDir(dest).entryList({".luma-transfer-*"}, QDir::Hidden | QDir::Dirs).isEmpty());

    CHECK(browser.navigate(home.filePath("from")));
    CHECK(browser.entryName(0) == "tree" && browser.isFolder(0));
    CHECK(browser.entryName(2) == "two" && !browser.isFolder(2));
    CHECK(!browser.isFolder(-1) && browser.entryName(6).isEmpty());
    browser.toggleTiles();
    CHECK(browser.tileCount() == 1);
    browser.copySelection({1}, false);
    CHECK(browser.canPaste());
    CHECK(browser.paste(browser.path()) && finish());
    CHECK(read("from/one - Copy.txt") == read("from/one.txt"));
    CHECK(browser.paste(browser.path()) && finish());
    CHECK(read("from/one - Copy (2).txt") == read("from/one.txt"));
    browser.filter("two");
    browser.cutSelection({0});
    CHECK(browser.paste(dest) && finish());
    CHECK(!home.exists("from/two") && read("to/two") == "two");
    CHECK(!browser.paste(dest)); // the consumed cut clipboard was cleared
    browser.filter("tree");
    browser.cutSelection({0});
    CHECK(browser.paste(dest) && finish()); // collision, keep both folders
    CHECK(home.exists("from/tree") && home.exists("to/tree"));
    CHECK(home.mkpath("elsewhere"));
    CHECK(browser.paste(home.filePath("elsewhere")) && finish());
    CHECK(!home.exists("from/tree") && read("elsewhere/tree/nested/.hidden") == "private");
    CHECK(read("outside") == "untouched");
    CHECK(browser.navigate(dest));
    browser.filter("two");
    CHECK(!browser.renameEntry(0, "../escape"));
    CHECK(browser.renameEntry(0, "one.txt") && finish());
    CHECK(read("to/two") == "two" && read("to/one.txt") == QByteArray(800000, 'x'));
    CHECK(browser.renameEntry(0, "جدید #2") && finish());
    CHECK(read("to/جدید #2") == "two" && !home.exists("to/two"));
    browser.filter("جدید");
    CHECK(browser.trashSelection({0}) && finish());
    CHECK(!home.exists("to/جدید #2") && read("data/Trash/files/جدید #2") == "two");
    CHECK(read("outside") == "untouched");
    // Exercise the trusted URL list while a native drag owns the selection.
    CHECK(browser.navigate(home.filePath("from")));
    CHECK(write("from/drag-test.txt", "dragged"));
    browser.refresh();
    browser.filter("drag-test");
    CHECK(browser.count() == 1);
    QWindow window;
    window.resize(320, 200);
    window.show();
    app.processEvents();
    bool accepted = false;
    QObject::connect(&browser, &FileModel::draggingChanged, &window, [&] {
        if (browser.dragging()) {
            accepted = browser.dropUrls({url("from/drag-test.txt")}, dest, true);
            QTimer::singleShot(0, &window, [&] {
                if (browser.dragging())
                    QCoreApplication::postEvent(
                        &window, new QKeyEvent(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier));
            });
        }
    });
    browser.startDrag({0}, &window);
    CHECK(accepted && !browser.dragging() && finish());
    CHECK(read("to/drag-test.txt") == "dragged" && !home.exists("from/drag-test.txt"));

    CHECK(home.mkpath("views/Folders"));
    CHECK(write("views/Photo 10.png", "small"));
    CHECK(write("views/Photo 2.png", "larger photo"));
    CHECK(browser.navigate(home.filePath("views")));
    CHECK(!browser.newFile("../escape") && !browser.newFile(".") && !browser.newFile("   "));
    CHECK(!browser.newFile("Photo 10.png") && read("views/Photo 10.png") == "small");
    CHECK(browser.newFile("Sample.txt") && home.exists("views/Sample.txt"));
    CHECK(browser.count() == 4 && browser.entryName(1) == "Photo 2.png");
    CHECK(browser.entryName(2) == "Photo 10.png" && !browser.newWindowAt(2));
    CHECK(browser.properties(-1).isEmpty() && browser.properties(4).isEmpty());
    const auto image = browser.properties(1);
    CHECK(image["type"] == "PNG image" && image["extension"] == "png");
    CHECK(image["thumbnail"].toUrl() == url("views/Photo 2.png"));
    CHECK(image["location"] == browser.path() && !image["permissions"].toString().isEmpty());
    CHECK(browser.properties(0)["type"] == "File folder");
    CHECK(browser.properties(3)["thumbnail"].toString().isEmpty());

    const auto roles = browser.roleNames();
    browser.setColumns(3);
    for (int mode = 0; mode <= 8; ++mode) {
        browser.setViewMode(mode);
        CHECK(browser.viewMode() == mode);
        const int tiles = mode == 0 ? 1 : mode == 6 ? 0 : 4;
        CHECK(browser.tileCount() == tiles);
        CHECK(browser.rowCount() == (tiles == 4 ? 2 : 5));
        int position = 0;
        for (int i = 0; i < browser.rowCount(); ++i) {
            const auto row = browser.index(i, 0);
            const auto items = browser.data(row, roles.key("entries")).toList();
            const auto kind = browser.data(row, roles.key("kind")).toString();
            if (tiles == 4)
                CHECK(kind == "folders" && items.size() == (i == 0 ? 3 : 1));
            for (const QVariant &item : items) {
                const auto entry = item.toMap();
                CHECK(entry["position"].toInt() == position);
                CHECK(entry["label"] == browser.entryName(position));
                ++position;
            }
        }
        CHECK(position == browser.count());
    }
    browser.setViewMode(9);
    CHECK(browser.viewMode() == 8);
    browser.setSort(2, false);
    CHECK(browser.entryName(1) == "Sample.txt" && browser.properties(1)["type"] == "Text document");
    browser.sortOn(2);
    CHECK(browser.descending() && browser.entryName(1) == "Photo 2.png");
    browser.sortOn(3);
    CHECK(!browser.descending() && browser.entryName(3) == "Sample.txt");
    browser.setSort(3, true);
    CHECK(browser.entryName(0) == "Folders" && browser.entryName(1) == "Sample.txt");
    browser.setSort(-1, false);
    CHECK(browser.sortColumn() == 3 && browser.descending());
    FileModel restored;
    CHECK(restored.viewMode() == 8 && restored.sortColumn() == 3 && restored.descending());
    CHECK(restored.showHidden() == browser.showHidden());
    browser.filter("nothingshouldmatch");
    CHECK(browser.rowCount() == 0 && browser.tileCount() == 0);
    CHECK(home.mkpath("Snips"));
    const QDir snips(home.filePath("Snips"));
    QImage picture(123, 45, QImage::Format_RGB32);
    picture.fill(QColor("#467e89"));
    QGuiApplication::clipboard()->setImage(picture);
    CHECK(browser.canPaste());
    for (int i = 0; i < 2; ++i)
        CHECK(browser.paste(snips.path()) && finish());
    auto images = snips.entryList({"*.png"}, QDir::Files);
    CHECK(images.size() == 2);
    for (const auto &name : images) {
        const auto path = snips.filePath(name);
        CHECK(QImage(path) == picture);
        struct stat st {};
        CHECK(::stat(QFile::encodeName(path), &st) == 0 && (st.st_mode & 0777) == 0600);
    }
    auto *broken = new QMimeData;
    broken->setData("image/png", QByteArray("invalid"));
    QGuiApplication::clipboard()->setMimeData(broken);
    CHECK(browser.paste(snips.path()) && finish());
    CHECK(snips.entryList({"*.png"}, QDir::Files) == images);

    // Updating a visible folder should not require rescanning the parent.
    CHECK(home.mkpath("Samples/Folder"));
    const auto sampleFolder = home.filePath("Samples/Folder/");
    CHECK(picture.save(sampleFolder + ".hidden.png"));
    CHECK(QFile::link(snips.filePath(images.first()),sampleFolder + "link.png"));
    CHECK(::mkfifo(QFile::encodeName(sampleFolder + "fifo.txt").constData(),0600) == 0);
    FileModel samples;
    if (samples.showHidden()) samples.toggleHidden();
    CHECK(samples.navigate(home.filePath("Samples")));
    CHECK(samples.count() == 1 && samples.folderPreview(-1,true) == 0);
    int expected = 0;
    QVariantMap art;
    bool ready = false;
    QObject::connect(&samples,&FileModel::folderPreviewReady,&app,[&](int token,const QVariantMap &data) {
        if (token == expected) { art = data; ready = true; }
    });
    auto waitForArt = [&] {
        QDeadlineTimer deadline(3000);
        while (!ready && !deadline.hasExpired()) {
            app.processEvents();
            QThread::msleep(2);
        }
        return std::exchange(ready,false);
    };
    expected = samples.folderPreview(0,true);
    CHECK(expected && waitForArt() && art.isEmpty());
    CHECK(write("Samples/Folder/Readme.txt","First sentence"));
    CHECK(waitForArt() && art.value("text") == "First sentence" && art.value("extension") == "TXT");
    CHECK(picture.save(sampleFolder + "Photo.png"));
    CHECK(waitForArt() && art.value("name") == "Photo.png");
    const auto dataUrl = art.value("image").toByteArray();
    CHECK(dataUrl.startsWith("data:image/jpeg;base64,"));
    const auto thumbnail = QImage::fromData(QByteArray::fromBase64(dataUrl.mid(dataUrl.indexOf(',')+1)));
    CHECK(!thumbnail.isNull() && thumbnail.width() <= 320 && thumbnail.height() <= 320);
    CHECK(QFile::remove(sampleFolder + "Photo.png"));
    CHECK(waitForArt() && art.value("extension") == "TXT");
    samples.cancelFolderPreview(expected);
    expected = samples.folderPreview(0,false);
    CHECK(expected && waitForArt() && art.value("text").toString().isEmpty());
    samples.cancelFolderPreview(expected);
    CHECK(home.mkpath("Downloads"));
    samples.togglePlace(home.filePath("Downloads"));
    CHECK(samples.places().first().toMap()["icon"] == "download");
    return 0;
}
