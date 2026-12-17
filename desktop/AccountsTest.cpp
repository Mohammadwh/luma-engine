#include "Accounts.h"
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QProcess>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <QScopeGuard>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {
const QString service = "org.freedesktop.Accounts";
const QString root = "/org/freedesktop/Accounts";
class Fixture final : public QDBusVirtualObject {
  public:
    int requests = 0;
    QVariantList last;
    bool locked = true, denied = false;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override {
        if (m.member() == "ListCachedUsers") {
            QList<QDBusObjectPath> paths{QDBusObjectPath(root+"/User60001"),QDBusObjectPath(root+"/User60002")};
            if (!last.isEmpty()) paths << QDBusObjectPath(root+"/User60003");
            return bus.send(m.createReply(QVariant::fromValue(paths)));
        }
        if (m.member() == "CreateUser" && m.signature() == "ssi") {
            ++requests;
            if (denied) return bus.send(m.createErrorReply(service+".Error.PermissionDenied","denied"));
            last = m.arguments();
            return bus.send(m.createReply(QVariant::fromValue(QDBusObjectPath(root+"/User60003"))));
        }
        if (m.member() == "GetAll") {
            const auto uid = m.path().right(5).toULongLong();
            const QVariantMap user{{"Uid",uid},{"UserName",uid==60003 ? "nova" : "guest"},
                          {"RealName","Tester"},{"LocalAccount",true},{"SystemAccount",uid==60001},
                          {"AccountType",0},{"Locked",locked}};
            return bus.send(m.createReply(QVariant(user)));
        }
        return false;
    }
};
}

class AccountsTest : public QObject {
    Q_OBJECT
    static void loadPage(QQuickView &window,Accounts &accounts) {
        window.rootContext()->setContextProperty("lumaAccounts",&accounts);
        window.rootContext()->setContextProperty("controls",QVariantMap{{"systemInfo",QVariantMap{{"user","tester"}}},
               {"focus",false},{"focusAvailable",false}});
        window.setInitialProperties({{"section","Accounts"},{"width",620}});
        window.setSource(QUrl::fromLocalFile(QStringLiteral(LUMA_QML_DIR "/GeneralSettings.qml")));
    }

  private slots:
    void offlineAndReadOnly() {
        QDBusConnection offline("accounts-test-not-connected");
        QList<QStringList> calls;
        auto capture = [&calls](const QStringList &args) { calls.append(args); return true; };
        Accounts preview(offline,capture,true,true,nullptr);
        preview.changePassword();
        QVERIFY(!preview.canChange() && calls.isEmpty());
        Accounts accounts(offline,capture,true,false,nullptr);
        QQuickView window;
        loadPage(window,accounts);
        QCOMPARE(window.status(),QQuickView::Ready);
        QTRY_VERIFY(!accounts.serviceError().isEmpty());
        QVERIFY(!accounts.canCreate());
        auto item = [&](const char *id) { return window.rootObject()->findChild<QQuickItem *>(id); };
        QVERIFY(item("account-change-password") && item("account-add") && item("account-login") && item("account-create"));
        QVERIFY(QMetaObject::invokeMethod(item("account-change-password"),"clicked"));
        QCOMPARE(calls.size(),1);
        QCOMPARE(calls.takeFirst(),QStringList{"/usr/bin/passwd"});
        QVERIFY(QMetaObject::invokeMethod(item("account-add"),"clicked"));
        QVERIFY(item("account-login")->setProperty("text","nova"));
        QVERIFY(!item("account-create")->isEnabled());
        QVERIFY(accounts.validate("nova","کاربر دوم").isEmpty());
        for (auto name : {"","root","-bad","x;true","../x","Guest","a b","a\n"})
            QVERIFY(!accounts.validate(name,{}).isEmpty());
        QVERIFY(!accounts.validate("nova","a:b").isEmpty());
        accounts.setupPassword("nova");
        QVERIFY(calls.isEmpty());
    }

    void settingsAndLifecycle() {
        if (QStandardPaths::findExecutable("dbus-daemon").isEmpty()) QSKIP("No private D-Bus available");
        QProcess daemon;
        daemon.start("dbus-daemon",{"--session","--nofork","--print-address=1"});
        const auto cleanup = qScopeGuard([&] {
            QDBusConnection::disconnectFromBus("accounts-test-service");
            QDBusConnection::disconnectFromBus("accounts-test-client");
            daemon.terminate();
            daemon.waitForFinished(2000);
        });
        if (!daemon.waitForReadyRead(2000)) {
            if (daemon.readAllStandardError().contains("Operation not permitted")) QSKIP("Sandbox blocks local sockets");
            QFAIL("Could not start isolated bus");
        }
        const auto address = QString::fromUtf8(daemon.readLine()).trimmed();
        QVERIFY(address.startsWith("unix:"));
        auto fixture = QDBusConnection::connectToBus(address,"accounts-test-service");
        auto client = QDBusConnection::connectToBus(address,"accounts-test-client");
        Fixture server;
        QVERIFY(fixture.registerService(service));
        QVERIFY(fixture.registerVirtualObject(root,&server,QDBusConnection::SubPath));
        QList<QStringList> calls;
        auto capture = [&calls](const QStringList &args) { calls.append(args); return true; };
        Accounts accounts(client,capture,true,false,nullptr);
        QQuickView window;
        loadPage(window,accounts);
        QCOMPARE(window.status(),QQuickView::Ready);
        QTRY_VERIFY(accounts.canCreate());
        QCOMPARE(accounts.others().size(),1);
        QVERIFY(!accounts.others().first().toMap().value("setup").toBool());
        auto item = [&](const char *id) { return window.rootObject()->findChild<QQuickItem *>(id); };
        QVERIFY(!accounts.validate("guest",{}).isEmpty());
        accounts.setupPassword("guest");
        QVERIFY(calls.isEmpty());
        server.denied = true;
        accounts.create("nova","Tester");
        QTRY_VERIFY(!accounts.busy());
        QCOMPARE(server.requests,1);
        QVERIFY(accounts.notice().contains("denied"));
        server.denied = false;
        QVERIFY(QMetaObject::invokeMethod(item("account-add"),"clicked"));
        QVERIFY(item("account-login")->setProperty("text","nova"));
        QVERIFY(item("account-full-name")->setProperty("text","کاربر دوم"));
        QTRY_VERIFY(item("account-create")->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(item("account-create"),"clicked"));
        accounts.create("second","Additional");
        QTRY_COMPARE(accounts.others().size(),2);
        QCOMPARE(server.requests,2);
        QCOMPARE(server.last,QVariantList({"nova","کاربر دوم",0}));
        QVERIFY(accounts.others().last().toMap().value("setup").toBool());
        Accounts retry(client,capture,true,false,nullptr);
        retry.refresh();
        QTRY_VERIFY(retry.canCreate());
        retry.setupPassword("nova");
        QTRY_COMPARE(calls.size(),1);
        QCOMPARE(calls.takeFirst(),QStringList({"/usr/bin/pkexec","/usr/bin/passwd","nova"}));
        server.locked = false;
        retry.setupPassword("nova");
        QTRY_VERIFY(!retry.others().last().toMap().value("setup").toBool());
        QVERIFY(calls.isEmpty());
    }
};

int main(int argc,char **argv) {
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME",temp.path().toUtf8());
    qputenv("HOME",temp.path().toUtf8());
    qputenv("QT_QPA_PLATFORM","offscreen");
    qputenv("QT_QUICK_BACKEND","software");
    QGuiApplication app(argc,argv);
    AccountsTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "AccountsTest.moc"
