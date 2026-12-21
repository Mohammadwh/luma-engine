#include "StoreBridge.h"
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class StoreBridgeTest : public QObject {
    Q_OBJECT
  private slots:
    void fixedSources() {
        const auto link = StoreBridge::sourceUrl;
        QCOMPARE(link("omarchy","io.example.Widget").toString(),
                 QString("https://plugins.omarchy.org/plugin.html?id=io.example.Widget"));
        QCOMPARE(link("ryoku","radio-1").toString(),
                 QString("https://github.com/Ryoku-dev/ryostore/tree/old/plugins/radio-1"));
        QCOMPARE(link("login","Demo_1").toString(),
                 QString("https://github.com/Ryoku-dev/ryostore/tree/old/lockscreens/Demo_1"));
        for (auto id : {"","../escape","x..y","my widget","../../","--help","foo?x","x&b=y",
                        "file:///etc","%2f","x;true","a\n","a/b","a\\b"})
            QVERIFY(link("ryoku",id).isEmpty());
        QVERIFY(link("https://example.org","test").isEmpty());
        StoreBridge bridge;
        bridge.browse("/tmp/other;true",true);
        QVERIFY(!bridge.busy());
        bridge.install("anything");
        QVERIFY(!bridge.busy());
    }

    void previewQueue() {
        if (!QFileInfo("/usr/bin/python3").isExecutable()) QSKIP("Python 3 is unavailable");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto previous = qgetenv("XDG_CACHE_HOME");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CACHE_HOME");
            else qputenv("XDG_CACHE_HOME",previous);
        });
        qputenv("XDG_CACHE_HOME",tmp.path().toUtf8());
        QFile helper(tmp.filePath("preview helper.py"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"PY(
import hashlib, sys, json, os, time
from pathlib import Path
assert sys.flags.isolated
command, section, key = sys.argv[1:]
root = Path(os.environ['XDG_CACHE_HOME'])/'luma/store/previews'/section
root.mkdir(exist_ok=True, parents=True)
def image(name):
    path = root/(hashlib.sha256(name.encode()).hexdigest()+'.jpg')
    path.write_bytes(b'test')
    return path.as_uri()
if command == 'browse':
    item = dict(id='clock',kind='clock',tags=[' Clock ','clock','Daily','',35],
                widget=dict(kind='clock',scale=116,style=2,script='ignored'),
                description='Publisher details', preview=image('clock'))
    print(json.dumps(dict(items=[item]+[dict(id=str(i),hasPreview=True) for i in range(90)])))
elif command == 'preview':
    if key in ('0','1','2'): time.sleep(2)
    if key == '5':
        print(json.dumps(dict(error='Offline')))
        sys.exit(1)
    link = 'https://example.org/test' if key=='6' else image(key)
    print(json.dumps(dict(id='wrong' if key=='7' else key,ok=True,preview=link)))
)PY");
        helper.close();
        StoreBridge store(helper.fileName(),nullptr);
        QSignalSpy ready(&store,&StoreBridge::previewReady);
        store.browse("ryoku");
        QTRY_VERIFY(!store.busy());
        const auto clock = store.item("clock");
        QCOMPARE(clock.value("tags").toStringList(),QStringList({"Clock","Daily"}));
        QCOMPARE(clock.value("description").toString(),QString("Publisher details"));
        QCOMPARE(clock.value("widget").toMap().value("scale").toInt(),116);
        QVERIFY(!clock.value("widget").toMap().contains("script"));
        QVERIFY(!store.previewUrl("clock").isEmpty());
        QSignalSpy changes(&store,&StoreBridge::changed);
        for (auto id : {"missing","../escape","0","0","1","2","3","4"}) store.requestPreview(id);
        QCOMPARE(store.running.size(),3);
        QCOMPARE(store.waiting.size(),2);
        store.cancelPreview("3");
        QVERIFY(!store.waiting.contains("3"));
        store.requestPreview("4",true);
        QVERIFY(!store.busy());
        QVERIFY(store.running.contains("4"));
        QVERIFY(store.waiting.isEmpty());
        QTRY_VERIFY(!store.previewUrl("4").isEmpty());
        QCOMPARE(ready.first().at(0).toString(),QString("4"));
        QVERIFY(ready.first().at(2).toString().isEmpty());
        QCOMPARE(changes.size(),0);
        for (int i=8;i<90;++i) store.requestPreview(QString::number(i));
        QVERIFY(store.waiting.size() <= 64);
        store.browse("omarchy");
        QVERIFY(store.running.isEmpty() && store.waiting.isEmpty());
        QVERIFY(store.previewUrl("4").isEmpty());
        ready.clear();
        QTRY_VERIFY(!store.busy());
        changes.clear();
        for (auto id : {"5","6","7"}) store.requestPreview(id);
        QTRY_COMPARE(ready.size(),3);
        for (const auto &args : ready) {
            QVERIFY(args.at(1).toString().isEmpty());
            QVERIFY(!args.at(2).toString().isEmpty());
        }
        QCOMPARE(changes.size(),0);
        store.requestPreview("5");
        QCOMPARE(ready.size(),4);
        QCOMPARE(ready.last().at(2).toString(),QString("Offline"));
        store.requestPreview("5",true);
        QTRY_COMPARE(ready.size(),5);
        store.requestPreview("4");
        QTRY_VERIFY(store.previewUrl("4").contains("/omarchy/"));
        QVERIFY(QFile::remove(QUrl(store.previewUrl("4")).toLocalFile()));
        QVERIFY(store.previewUrl("4").isEmpty());
        store.requestPreview("4");
        QTRY_VERIFY(!store.previewUrl("4").isEmpty());
    }

    void offlineCatalog() {
        if (!QFileInfo("/usr/bin/python3").isExecutable()) QSKIP("Python 3 is unavailable");
        StoreBridge store(QStringLiteral(LUMA_QML_DIR "/../scripts/luma-store"),nullptr);
        QSignalSpy ready(&store,&StoreBridge::ready);
        store.browse("all");
        QTRY_VERIFY(!store.busy());
        QVERIFY(!store.items().isEmpty());
        const auto login = store.item("luma:midnight");
        QCOMPARE(login.value("kind").toString(),QString("login"));
        QVERIFY(!login.value("desktopWidget").toBool());
        QCOMPARE(login.value("widget").toMap().value("loginDim").toInt(),34);
        QVERIFY(store.itemSourceUrl("luma:midnight").isEmpty());
        for (const auto &entry : store.items()) {
            const auto row = entry.toMap();
            QCOMPARE(row.value("source").toString(),QString("Luma"));
            QVERIFY(!row.value("kind").toString().isEmpty());
            store.install(row.value("id").toString());
            QTRY_COMPARE(ready.size(),1);
            QCOMPARE(ready.takeFirst().first().toMap(),row.value("widget").toMap());
        }
    }

    void unifiedCatalog() {
        if (!QFileInfo("/usr/bin/python3").isExecutable()) QSKIP("Python 3 is unavailable");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto previous = qgetenv("XDG_CACHE_HOME");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CACHE_HOME");
            else qputenv("XDG_CACHE_HOME",previous);
        });
        qputenv("XDG_CACHE_HOME",tmp.path().toUtf8());
        QFile helper(tmp.filePath("unified helper.py"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"PY(
import sys, json, os
from pathlib import Path
action, provider, key = sys.argv[1:]
def image(source):
    folder = Path(os.environ['XDG_CACHE_HOME'])/'luma/store/previews'/source
    folder.mkdir(exist_ok=True, parents=True)
    file = folder/('a'*64+'.jpg')
    file.write_bytes(b'test')
    return file.as_uri()
if action == 'browse':
    assert provider == 'online'
    widget = dict(id='clock', kind='clock', section='Clocks', hasPreview=True)
    print(json.dumps(dict(message=key,items=[
        dict(widget,provider='ryoku',preview=image('ryoku')),
        dict(widget,provider='omarchy',preview=image('ryoku')),
        dict(widget,provider='login',kind='login',section='Login screens'),
        dict(widget,provider='ryoku',name='duplicate'),
        dict(widget,provider='ryoku',id='wrong-cache'),
        dict(widget,provider='all'), dict(widget,provider='unknown'), widget,
        dict(widget,provider='login',id='../bad'),
        dict(widget,provider='omarchy',id='ryoku:clock') ])))
elif action == 'preview':
    assert provider in ('ryoku','login','omarchy') and key in ('clock','wrong-cache')
    url = image('omarchy' if key == 'wrong-cache' else provider)
    print(json.dumps(dict(id=key,ok=True,preview=url)))
elif action == 'install':
    assert provider in ('ryoku','login','omarchy') and key == 'clock'
    kind = 'login' if provider == 'login' else 'clock'
    print(json.dumps(dict(message=provider,spec=dict(kind=kind))))
)PY");
        helper.close();
        StoreBridge bridge(helper.fileName(),nullptr);
        QSignalSpy previews(&bridge,&StoreBridge::previewReady);
        QSignalSpy ready(&bridge,&StoreBridge::ready);
        bridge.browse("online");
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(bridge.message(),QString("cached"));
        QCOMPARE(bridge.items().size(),4);
        QCOMPARE(bridge.item("ryoku:clock").value("name").toString(),QString("clock"));
        QCOMPARE(bridge.item("login:clock").value("section").toString(),QString("Login screens"));
        QCOMPARE(bridge.item("omarchy:clock").value("section").toString(),QString("Clocks"));
        for (auto key : {"clock","all:clock","unknown:clock","ryoku:../bad","omarchy:ryoku:clock"}) {
            QVERIFY(bridge.itemSourceUrl(key).isEmpty());
            bridge.install(key);
            QVERIFY(!bridge.busy());
            bridge.requestPreview(key);
        }
        QVERIFY(bridge.running.isEmpty());
        QVERIFY(bridge.previewUrl("ryoku:clock").contains("/ryoku/"));
        QVERIFY(bridge.previewUrl("omarchy:clock").isEmpty());
        for (const QString &provider : QStringList{"ryoku","login","omarchy"}) {
            const auto key = provider + ":clock";
            QCOMPARE(bridge.item(key).value("rawId").toString(),QString("clock"));
            QCOMPARE(bridge.item(key).value("provider").toString(),provider);
            QCOMPARE(bridge.itemSourceUrl(key),StoreBridge::sourceUrl(provider,"clock"));
            bridge.requestPreview(key);
        }
        QTRY_COMPARE(previews.size(),3);
        for (const auto &event : previews) {
            const auto key = event.at(0).toString();
            QVERIFY(key.endsWith(":clock"));
            QVERIFY(event.at(1).toString().contains("/" + key.section(':',0,0) + "/"));
            QCOMPARE(bridge.previewUrl(key),event.at(1).toString());
        }
        bridge.requestPreview("ryoku:wrong-cache");
        QTRY_COMPARE(previews.size(),4);
        QVERIFY(previews.last().at(1).toString().isEmpty());
        QVERIFY(!previews.last().at(2).toString().isEmpty());
        for (const QString &provider : QStringList{"omarchy","login","ryoku"}) {
            const auto key = provider + ":clock";
            QVERIFY(!bridge.item(key).value("installed").toBool());
            bridge.install(key);
            QTRY_COMPARE(ready.size(),1);
            QCOMPARE(bridge.message(),provider);
            QCOMPARE(ready.takeFirst().first().toMap().value("kind").toString(),
                     bridge.item(key).value("kind").toString());
            QVERIFY(bridge.item(key).value("installed").toBool());
        }
        bridge.browse("online",true);
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(bridge.message(),QString("refresh"));
        QVERIFY(bridge.item("omarchy:clock").contains("rawId"));
    }

    void desktopAdapters() {
        if (!QFileInfo("/usr/bin/python3").isExecutable()) QSKIP("Python 3 is unavailable");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QFile helper(tmp.filePath("widget helper.py"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"PY(
import sys,json
action, provider, key = sys.argv[1:]
def spec(kind):
    return dict(kind=kind,scale=90,style=1,picture='/untrusted',script='ignored')
if action == 'browse':
    rows = [dict(provider='ryoku',id=k,kind=k,widget=spec(k),desktopWidget=True)
            for k in ('image','battery','screen','controls')]
    rows += [dict(provider='ryoku',id='unknown',kind='external',desktopWidget=True),
             dict(provider='omarchy',id='image',kind='image'),
             dict(provider='login',id='ignored',kind='login',desktopWidget=True)]
    print(json.dumps(dict(items=rows)))
elif action == 'install':
    assert provider == 'ryoku'
    print(json.dumps(dict(spec=spec(key))))
)PY");
        helper.close();
        StoreBridge bridge(helper.fileName(),nullptr);
        QSignalSpy ready(&bridge,&StoreBridge::ready);
        bridge.browse("online");
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(bridge.items().size(),7);
        for (const QString &kind : QStringList{"image","battery","screen","controls"}) {
            const QString key = "ryoku:" + kind;
            const auto row = bridge.item(key);
            QVERIFY(row.value("desktopWidget").toBool());
            QCOMPARE(row.value("kind").toString(),kind);
            const auto spec = row.value("widget").toMap();
            QCOMPARE(spec.value("kind").toString(),kind);
            QVERIFY(!spec.contains("picture") && !spec.contains("script"));
            bridge.install(key);
            QTRY_COMPARE(ready.size(),1);
            QCOMPARE(ready.takeFirst().first().toMap(),spec);
        }
        QVERIFY(bridge.item("ryoku:unknown").value("desktopWidget").toBool());
        QVERIFY(bridge.item("ryoku:unknown").value("kind").toString().isEmpty());
        QVERIFY(!bridge.item("login:ignored").value("desktopWidget").toBool());
        QVERIFY(!bridge.item("omarchy:image").value("desktopWidget").toBool());
        bridge.install("ryoku:unknown");
        QVERIFY(!bridge.busy());
    }

    void animatedPreview() {
        if (!QFileInfo("/usr/bin/python3").isExecutable()) QSKIP("Python 3 is unavailable");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto previous = qgetenv("XDG_CACHE_HOME");
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CACHE_HOME");
            else qputenv("XDG_CACHE_HOME",previous);
        });
        qputenv("XDG_CACHE_HOME",tmp.path().toUtf8());
        QFile helper(tmp.filePath("animated preview.py"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"PY(
import hashlib, json, os, sys, time
from pathlib import Path
action, source, key = sys.argv[1:]
root = Path(os.environ["XDG_CACHE_HOME"])/"luma/store/previews"
def asset(provider,ext,data):
    file=root/provider/(hashlib.sha256(key.encode()).hexdigest()+ext)
    file.parent.mkdir(parents=True,exist_ok=True)
    file.write_bytes(data)
    return file
if action=="browse":
    keys="coffee still wait wrong other remote symlink invalid huge".split()
    rows=[dict(id=i,provider="login",motion=True,hasPreview=True) for i in keys]
    rows.append(dict(id="coffee",provider="omarchy",hasPreview=True))
    print(json.dumps(dict(items=rows)))
elif action=="preview":
    poster=asset(source,".jpg",b"test")
    print(json.dumps(dict(ok=True,id=key,preview=poster.as_uri(),motion=True)))
elif action=="motion":
    assert source in ("login","omarchy") and ":" not in key
    if key=="wait": time.sleep(5)
    path=asset("ryoku" if key=="other" else source,".gif",b"GIF89a")
    if key=="symlink":
        path.unlink()
        path.symlink_to(asset("ryoku",".gif",b"GIF89a"))
    if key=="invalid": path.write_bytes(b"<html>")
    if key=="huge":
        with path.open("ab") as f: f.truncate(16*1024*1024+1)
    link={"still":"","remote":"https://example.org/x.gif"}.get(key,path.as_uri())
    print(json.dumps(dict(id="unknown" if key=="wrong" else key,ok=True,motion=link)))
)PY");
        helper.close();
        StoreBridge bridge(helper.fileName(),nullptr);
        QSignalSpy motion(&bridge,&StoreBridge::motionReady);
        QSignalSpy posters(&bridge,&StoreBridge::previewReady);
        bridge.browse("online");
        QTRY_VERIFY(!bridge.busy());
        QSignalSpy changes(&bridge,&StoreBridge::changed);
        QVERIFY(bridge.hasMotion("login:coffee"));
        QVERIFY(!bridge.hasMotion("omarchy:coffee"));
        bridge.requestMotion("unknown:coffee");
        bridge.requestMotion("omarchy:coffee");
        QVERIFY(!bridge.motionWorker);
        bridge.requestMotion("login:wait");
        bridge.requestPreview("omarchy:coffee");
        QTRY_COMPARE(posters.size(),1);
        QVERIFY(bridge.hasMotion("omarchy:coffee"));
        QVERIFY(!bridge.busy());
        bridge.cancelPreviews();
        QVERIFY(!bridge.motionWorker);
        bridge.requestMotion("login:wait");
        for (const auto &provider : QStringList{"login","omarchy"}) {
            const auto key = provider + ":coffee";
            bridge.requestMotion(key);
            auto *active = bridge.motionWorker;
            QVERIFY(active);
            bridge.requestMotion(key);
            QCOMPARE(bridge.motionWorker,active);
            QTRY_COMPARE(motion.size(),1);
            const auto event = motion.takeFirst();
            QCOMPARE(event.at(0).toString(),key);
            QVERIFY(event.at(1).toString().contains("/"+provider+"/"));
            QVERIFY(event.at(1).toString().endsWith(".gif"));
            QVERIFY(event.at(2).toString().isEmpty());
        }
        for (const auto &id : QStringList{"still","wrong","other","remote","symlink","invalid","huge"}) {
            bridge.requestMotion("login:"+id);
            QTRY_COMPARE(motion.size(),1);
            const auto event = motion.takeFirst();
            QVERIFY(event.at(1).toString().isEmpty());
            QCOMPARE(event.at(2).toString().isEmpty(),id == "still");
        }
        QCOMPARE(changes.size(),0);
        bridge.browse("online",true);
        QTRY_VERIFY(!bridge.busy());
        QVERIFY(!bridge.hasMotion("omarchy:coffee"));
    }

    void isolatedHelper() {
        if (!QFileInfo("/usr/bin/python3").isExecutable()) QSKIP("Python 3 is unavailable");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QFile helper(tmp.filePath("luma store.py"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"PY(
import sys, json, time
assert sys.flags.isolated
operation,category,arg = sys.argv[1:]
if operation == 'browse':
    if category == 'omarchy' and arg == 'refresh':
        print(json.dumps({'message':'No network.'}))
        sys.exit(2)
    if category == 'omarchy':
        print('malformed')
    else:
        kind = 'login' if category == 'login' else 'spectrum'
        print(json.dumps({'message':arg, 'items':[
          {'id':'abc-1','kind':kind,'preview':'file:///tmp/test.png','name':'First'},
          {'id':'abc-1','kind':kind},
          {'id':'../escape','kind':kind},
          {'id':'view','kind':'externalCode','preview':'https://example.org/image'},
          {'id':'wait','kind':kind}, {'id':'other','kind':kind}]}))
elif operation == 'install':
    if arg == 'wait': time.sleep(10)
    spec = {'kind':'login','loginPicture':'file:///tmp/a.png','loginDim':24} if category == 'login' else {'kind':'spectrum','scale':115,'style':1}
    if arg == 'other': spec['kind'] = 'clock'
    spec['command'] = 'rejected'
    print(json.dumps({'message':'Installed','spec':spec}))
)PY");
        helper.close();
        StoreBridge bridge(helper.fileName(),nullptr);
        QSignalSpy ready(&bridge,&StoreBridge::ready);
        bridge.browse("ryoku",false);
        QVERIFY(bridge.busy());
        bridge.browse("login",true);
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(bridge.message(),QString("cached"));
        QCOMPARE(bridge.items().size(),4);
        QCOMPARE(bridge.items().first().toMap().value("kind").toString(),QString("spectrum"));
        QVERIFY(bridge.items().at(1).toMap().value("preview").toString().isEmpty());
        for (auto id : {"missing","view","../escape","abc-1;true"}) {
            bridge.install(id);
            QVERIFY(!bridge.busy());
        }
        bridge.install("wait");
        QTest::qWait(60);
        bridge.install("abc-1");
        bridge.cancel();
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(bridge.message(),QString("Canceled."));
        bridge.install("wait");
        bridge.cancel();
        QTRY_VERIFY(!bridge.busy());
        bridge.install("wait");
        bridge.deadline.start(30);
        QTRY_VERIFY(!bridge.busy());
        QVERIFY(bridge.message().contains("timed out"));
        bridge.install("other");
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(ready.size(),0);
        bridge.install("abc-1");
        QTRY_COMPARE(ready.size(),1);
        const auto widget = ready.takeFirst().first().toMap();
        QCOMPARE(widget.value("scale").toInt(),115);
        QVERIFY(!widget.contains("command"));
        QVERIFY(bridge.items().first().toMap().value("installed").toBool());
        bridge.browse("login",true);
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(bridge.message(),QString("refresh"));
        bridge.install("abc-1");
        QTRY_COMPARE(ready.size(),1);
        const auto login = ready.takeFirst().first().toMap();
        QCOMPARE(login.value("loginDim").toInt(),24);
        QCOMPARE(login.value("loginPicture").toString(),QString("file:///tmp/a.png"));
        bridge.browse("omarchy",true);
        QTRY_VERIFY(!bridge.busy());
        QCOMPARE(bridge.message(),QString("No network."));
        QVERIFY(bridge.items().isEmpty());
        bridge.browse("omarchy",false);
        QTRY_VERIFY(!bridge.busy());
        QVERIFY(!bridge.message().isEmpty() && bridge.items().isEmpty());
    }
};

QTEST_GUILESS_MAIN(StoreBridgeTest)
#include "StoreBridgeTest.moc"
