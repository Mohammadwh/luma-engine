#include "SettingsApps.h"
#include "AppDefaults.h"
#include <QDir>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTest>

namespace {
bool writeFile(const QString &path,const QByteArray &data) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data)==data.size();
}
bool script(const QString &path,const QByteArray &data) {
    return writeFile(path,"#!/bin/sh\n"+data) &&
        QFile::setPermissions(path,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
}
QByteArray readFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}
QVariantMap find(SettingsApps &backend,const QString &query,const QString &type) {
    for (const auto &row : backend.findDefaults(query,20).value("rows").toList())
        if (row.toMap().value("type")==type) return row.toMap();
    return {};
}
QQuickItem *byName(QQuickItem *parent,const QString &name) {
    if (!parent || parent->objectName()==name) return parent;
    for (auto *child : parent->childItems())
        if (auto *hit=byName(child,name)) return hit;
    return nullptr;
}
}

class SettingsAppsTest : public QObject {
    Q_OBJECT
  private slots:
    void initTestCase() {
        QDir home(QDir::homePath());
        QVERIFY(home.mkpath("data/applications"));
        QVERIFY(home.mkpath("config"));
        const auto install = [&](QString id,QByteArray name,QByteArray mime,QByteArray extra={}) {
            return writeFile(home.filePath("data/applications/"+id+".desktop"),
                "[Desktop Entry]\nType=Application\nName="+name+"\nExec=/bin/true %U\nMimeType="+mime+";\n"+extra);
        };
        QVERIFY(install("one","Browser","x-scheme-handler/http;x-scheme-handler/https;application/pdf;text/plain"));
        QVERIFY(install("two","Browser","x-scheme-handler/http;x-scheme-handler/https;text/plain"));
        QVERIFY(install("alternate","Explorer","inode/directory;x-scheme-handler/tg"));
        QVERIFY(install("luma-files","Luma Files","inode/directory","NoDisplay=true\n"));
        QVERIFY(install("luma-photos","Luma Photos","image/png","NoDisplay=true\n"));
        QVERIFY(install("hidden","Hidden","text/plain","NoDisplay=true\n"));
        QVERIFY(writeFile(home.filePath("data/applications/mimeinfo.cache"),
            "[MIME Cache]\ntext/plain=one.desktop;two.desktop;hidden.desktop;\n"
            "inode/directory=luma-files.desktop;alternate.desktop;\nimage/png=luma-photos.desktop;\n"
            "x-scheme-handler/http=one.desktop;two.desktop;\nx-scheme-handler/https=one.desktop;two.desktop;\n"));
        QVERIFY(writeFile(home.filePath("config/mimeapps.list"),"[Default Applications]\ntext/plain=one.desktop;\n"));
        QVERIFY(writeFile(AppDefaults::path(),"# keep this\n[Default Applications]\ninode/directory=luma-files.desktop;\n"));
    }

    void defaults() {
        SettingsApps backend;
        backend.refresh();
        const auto before=readFile(AppDefaults::path());
        QVERIFY(backend.editable());
        const auto browser=find(backend,"browser","browser");
        QCOMPARE(browser.value("ids").toStringList().size(),2);
        QVERIFY(browser.value("names").toStringList().contains("Browser (two.desktop)"));
        QCOMPARE(find(backend,"text/plain","text/plain").value("ids").toStringList().size(),2);
        QVERIFY(!find(backend,"tg:","x-scheme-handler/tg").isEmpty());
        QVERIFY(!find(backend,".pdf","application/pdf").isEmpty());
        QVERIFY(!find(backend,"*.JPG","image/jpeg").isEmpty());
        QVERIFY(!find(backend,".docx","application/vnd.openxmlformats-officedocument.wordprocessingml.document").isEmpty());
        QVERIFY(find(backend,"Explorer","inode/directory").value("ids").toStringList().contains("luma-files.desktop"));
        QVERIFY(find(backend,"Photos","image/png").value("ids").toStringList().contains("luma-photos.desktop"));
        QVERIFY(!backend.setDefault("text/plain","../one.desktop").isEmpty());
        QVERIFY(!backend.setDefault("text/plain","hidden.desktop").isEmpty());
        QVERIFY(!backend.setDefault("browser","alternate.desktop").isEmpty());
        QVERIFY(!backend.setDefault("application/pdf","two.desktop").isEmpty());
        QVERIFY(!backend.setDefault("unknown","one.desktop").isEmpty());
        QCOMPARE(readFile(AppDefaults::path()),before);
        QVERIFY(backend.setDefault("browser","two.desktop").isEmpty());
        QVERIFY(backend.setDefault("inode/directory","alternate.desktop").isEmpty());
        const auto after=readFile(AppDefaults::path());
        QVERIFY(after.contains("# keep this"));
        QVERIFY(after.contains("x-scheme-handler/http=two.desktop;"));
        QVERIFY(after.contains("x-scheme-handler/https=two.desktop;"));
        QVERIFY(after.contains("inode/directory=alternate.desktop;"));
        QCOMPARE(find(backend,"folder","inode/directory").value("current").toString(),QString("Explorer"));
        QCOMPARE(readFile(QDir::home().filePath("config/mimeapps.list")),QByteArray("[Default Applications]\ntext/plain=one.desktop;\n"));
        qputenv("LUMA_PRIVATE_PREVIEW","1");
        QVERIFY(!backend.setDefault("browser","one.desktop").isEmpty());
        QCOMPARE(readFile(AppDefaults::path()),after);
        qunsetenv("LUMA_PRIVATE_PREVIEW");
    }

    void installedAppsStayCurrent() {
        SettingsApps backend;
        backend.refresh();
        const auto path = QDir::home().filePath("data/applications/live-app.desktop");
        auto contains = [&] {
            for (const auto &row : backend.applications())
                if (row.toMap().value("id") == "app:live-app.desktop") return true;
            return false;
        };
        QVERIFY(!contains());
        QVERIFY(writeFile(path,"[Desktop Entry]\nName=Live\nType=Application\nExec=/bin/true\n"));
        QTRY_VERIFY_WITH_TIMEOUT(contains(), 3000);
        QVERIFY(QFile::remove(path));
        QTRY_VERIFY_WITH_TIMEOUT(!contains(), 3000);
    }

    void uninstallArch() {
        QDir home(QDir::homePath());
        QVERIFY(home.mkpath("system/applications"));
        auto path = home.filePath("system/applications/fixture.desktop");
        QVERIFY(writeFile(path,"[Desktop Entry]\nType=Application\nName=Demo\nExec=/bin/true\n"));
        SettingsApps backend;
        auto *job = backend.removal();
        job->tools = {home.filePath("pacman"), home.filePath("pkexec"), home.filePath("absent"),
                      QFileInfo(path).absolutePath(), home.filePath("flatpak")};
        auto owner = home.filePath("owner");
        const auto log = home.filePath("calls");
        const auto mode = home.filePath("mode");
        QVERIFY(script(job->tools.pacman, R"(case "$1" in
-Qqo) cat "$HOME/owner";;
-R) [ "$2" = "--print" ] || exit 80
    if [ "$6" = blocked ]; then echo "dependency" >&2; exit 1; fi
    echo "$6";;
-Qq) test -f "$HOME/system/applications/fixture.desktop";;
*) exit 85;;
esac
)"));
        QVERIFY(script(job->tools.pkexec, R"script([ "$*" = "--disable-internal-agent $HOME/pacman -R --noconfirm -- fixture" ] || exit 80
echo called >>"$HOME/calls"
case "$(cat "$HOME/mode")" in
deny) exit 126;;
stale) exit 0;;
remove) echo 'removing fixture...'; rm "$HOME/system/applications/fixture.desktop";;
*) exit 85;;
esac
)script"));
        backend.refresh();
        const QString id = "app:fixture.desktop";
        auto listed = [&] {
            for (const auto &row : backend.applications())
                if (row.toMap().value("id") == id) return row.toMap().value("canUninstall").toBool();
            return false;
        };
        QTRY_VERIFY(listed());
        backend.prepareUninstall("app:one.desktop");
        QCOMPARE(job->state(), "error");
        job->dismiss();
        for (auto invalid : {"pacman", "-s", "blocked", "one\ntwo"}) {
            QVERIFY(writeFile(owner,invalid));
            backend.prepareUninstall(id);
            QTRY_COMPARE(job->state(), "error");
            job->dismiss();
        }
        QVERIFY(writeFile(owner,"fixture"));
        backend.prepareUninstall(id);
        QTRY_COMPARE(job->state(), "confirm");
        QCOMPARE(job->packageName(), "fixture");
        job->dismiss();
        job->confirm();
        QCOMPARE(job->state(), "idle");
        backend.prepareUninstall(id);
        QTRY_COMPARE(job->state(), "confirm");
        QVERIFY(writeFile(owner,"swapped"));
        job->confirm();
        QTRY_COMPARE(job->state(), "error");
        job->dismiss();
        QVERIFY(!QFileInfo::exists(log));
        QVERIFY(writeFile(owner,"fixture"));
        for (auto failure : {"deny", "stale"}) {
            QVERIFY(writeFile(mode,failure));
            backend.prepareUninstall(id);
            QTRY_COMPARE(job->state(), "confirm");
            job->confirm();
            QTRY_COMPARE(job->state(), "error");
            QVERIFY(listed());
            job->dismiss();
        }
        QList<int> progress;
        connect(job, &AppRemoval::changed, this, [&] {
            if (job->progress()>=0) progress.append(job->progress());
        });
        QVERIFY(writeFile(mode,"remove"));
        backend.prepareUninstall(id);
        QTRY_COMPARE(job->state(), "confirm");
        job->confirm();
        job->confirm();
        job->dismiss();
        QCOMPARE(job->state(), "removing");
        QTRY_COMPARE(job->state(), "success");
        QCOMPARE(progress, QList<int>({0,25,50,90,100}));
        QCOMPARE(readFile(log),QByteArray("called\ncalled\ncalled\n"));
        QTRY_VERIFY(!listed());
        job->dismiss();
    }

    void uninstallFlatpak() {
        QDir home(QDir::homePath());
        AppRemoval job;
        job.tools = {{}, {}, home.filePath("mock-flatpak"), home.filePath("apps"), home.filePath("system-flatpak")};
        QVERIFY(script(job.tools.flatpak,R"script(
case "$2" in
--system) root="$HOME/system-flatpak";;
--user) root="$HOME/data/flatpak";;
*) exit 2;;
esac
launcher="$root/exports/share/applications/org.test.Fake.desktop"
ref=app/org.test.Fake/x86_64/stable
case "$1" in
info) [ "$3" = --show-ref ] && [ "$4" = "$ref" ] || exit 2
      [ -f "$launcher" ] || exit 1
      echo "$ref";;
uninstall) [ "$*" = "uninstall $2 --app --noninteractive --assumeyes --no-related $ref" ] || exit 2
           rm "$launcher";;
*) exit 2;;
esac
)script"));
        for (bool system : {false,true}) {
            QDir root(system ? job.tools.systemFlatpak : home.filePath("data/flatpak"));
            auto file = root.filePath("app/org.test.Fake/x86_64/stable/hash/export/share/applications/org.test.Fake.desktop");
            auto link = root.filePath("exports/share/applications/org.test.Fake.desktop");
            QVERIFY(root.mkpath(QFileInfo(file).absolutePath()));
            QVERIFY(root.mkpath(QFileInfo(link).absolutePath()));
            QVERIFY(writeFile(file,"[Desktop Entry]\nName=Demo\nExec=/bin/true\n"));
            QVERIFY(QFile::link(file,link));
            job.prepare("app:org.test.Fake.desktop","Demo",link);
            QTRY_COMPARE(job.state(), "confirm");
            QCOMPARE(job.scope,system ? "--system" : "--user");
            job.confirm();
            QTRY_COMPARE(job.state(), "success");
            QCOMPARE(job.progress(),100);
            QVERIFY(!QFileInfo::exists(link));
            job.dismiss();
        }
    }

    void ui() {
        SettingsApps backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("lumaApps",&backend);
        QQmlComponent page(&engine,QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/AppsPage.qml")));
        QVERIFY2(page.isReady(),qPrintable(page.errorString()));
        std::unique_ptr<QObject> object(page.createWithInitialProperties({{"width",660},{"defaults",true}}));
        QVERIFY2(object,qPrintable(page.errorString()));
        auto *root=qobject_cast<QQuickItem *>(object.get());
        auto node=[&](const QString &name){ return byName(root,name); };
        QTRY_VERIFY(node("apps-handler-browser"));
        QVERIFY(node("apps-search"));
        node("apps-search")->setProperty("text",QStringLiteral(".pdf"));
        QTRY_VERIFY(!node("apps-handler-browser"));
        QVERIFY(node("apps-handler-application/pdf"));
        node("apps-search")->setProperty("text",QStringLiteral("text/plain"));
        QTRY_VERIFY(node("apps-handler-text/plain"));
        auto *choice=node("apps-handler-text/plain");
        const auto before=readFile(AppDefaults::path());
        const auto index=find(backend,"text/plain","text/plain").value("ids").toStringList().indexOf("two.desktop");
        QVERIFY(index>=0);
        choice->setProperty("currentIndex",int(index));
        QCOMPARE(readFile(AppDefaults::path()),before);
        auto *apply=node("apps-save-text/plain");
        QVERIFY(apply && apply->isVisible());
        QVERIFY(QMetaObject::invokeMethod(apply,"clicked"));
        QVERIFY(readFile(AppDefaults::path()).contains("text/plain=two.desktop;"));
    }
};

int main(int argc,char **argv) {
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 1;
    const auto base=QFile::encodeName(tmp.path());
    qputenv("HOME",base);
    qputenv("XDG_RUNTIME_DIR",base);
    qputenv("XDG_DATA_HOME",base+"/data");
    qputenv("XDG_DATA_DIRS",base+"/system");
    qputenv("XDG_CONFIG_HOME",base+"/config");
    qputenv("XDG_CONFIG_DIRS",base+"/etc");
    qputenv("XDG_CACHE_HOME",base+"/cache");
    qputenv("XDG_CURRENT_DESKTOP","Luma");
    qputenv("DBUS_SESSION_BUS_ADDRESS","unix:path="+base+"/absent");
    qputenv("QT_QPA_PLATFORM","offscreen");
    qputenv("QT_QUICK_BACKEND","software");
    qunsetenv("LUMA_PRIVATE_PREVIEW");
    QGuiApplication app(argc,argv);
    SettingsAppsTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "SettingsAppsTest.moc"
