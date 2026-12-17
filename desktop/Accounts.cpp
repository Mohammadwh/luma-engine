#include "Accounts.h"
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <memory>
#include <unistd.h>

namespace {
const QString service = QStringLiteral("org.freedesktop.Accounts");
const QString root = QStringLiteral("/org/freedesktop/Accounts");
const QString userInterface = service + ".User";

QString pendingFile() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/luma/account-setup.ini";
}

QDBusMessage details(const QString &path) {
    auto msg = QDBusMessage::createMethodCall(service,path,"org.freedesktop.DBus.Properties","GetAll");
    msg << userInterface;
    return msg;
}

bool validLogin(const QString &name) {
    static const QRegularExpression pattern(QStringLiteral("\\A[a-z_][a-z0-9_-]{0,31}\\z"));
    return name != "root" && pattern.match(name).hasMatch();
}

bool isOtherLocalUser(const QVariantMap &props, const QString &path) {
    const auto uid = props.value("Uid").toULongLong();
    return uid && uid != getuid() && props.value("LocalAccount").toBool()
        && !props.value("SystemAccount", true).toBool()
        && path == root + "/User" + QString::number(uid)
        && !props.value("UserName").toString().isEmpty();
}

// Invoke the system utility in a real tty. No shell, user-controlled
// terminal wrapper, PATH lookup or interpolated command line.
std::function<bool(const QStringList &)> terminal() {
    if (!QFileInfo("/usr/bin/passwd").isExecutable()) return {};
    const QList<QStringList> tools{
        {"/usr/bin/kitty", "--config", "NONE", "--hold", "--title", "Linux password"},
        {"/usr/bin/foot", "--hold", "--title=Linux password"},
        {"/usr/bin/konsole", "--separate", "--hold", "-e"},
        {"/usr/bin/alacritty", "--hold", "-e"}
    };
    for (const auto &tool : tools) {
        if (!QFileInfo(tool.first()).isExecutable()) continue;
        return [tool](const QStringList &args) {
            QProcess process;
            auto env = QProcessEnvironment::systemEnvironment();
            env.remove("LUMA_CONTROL");
            env.remove("LUMA_PREVIEW_FD");
            env.remove("QT_WAYLAND_SHELL_INTEGRATION");
            process.setProcessEnvironment(env);
            process.setWorkingDirectory(QDir::homePath());
            process.setProgram(tool.first());
            process.setArguments(tool.mid(1) + args);
            return process.startDetached();
        };
    }
    return {};
}
}

Accounts::Accounts(QObject *parent)
    : Accounts(QDBusConnection::systemBus(), terminal(), QFileInfo("/usr/bin/pkexec").isExecutable(),
               qEnvironmentVariable("LUMA_PRIVATE_PREVIEW") == "1", parent) {}

Accounts::Accounts(const QDBusConnection &connection, Launcher handler, bool admin, bool preview, QObject *parent)
    : QObject(parent), bus(connection), launch(std::move(handler)), adminTool(admin), readOnly(preview) {
    for (const auto &name : {"UserAdded", "UserDeleted"})
        bus.connect(service, root, service, name, this, SLOT(refresh()));
}

void Accounts::notify(const QString &message) {
    feedback = message;
    emit changed();
}

void Accounts::refresh() {
    const auto seq = ++generation;
    if (!bus.isConnected()) {
        available = false;
        people.clear();
        failure = "The system bus is unavailable. Refresh to try again.";
        emit changed();
        return;
    }
    auto msg = QDBusMessage::createMethodCall(service, root, service, "ListCachedUsers");
    auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(msg, 5000),this);
    connect(watch,&QDBusPendingCallWatcher::finished,this,[this,seq,watch] {
        QDBusPendingReply<QList<QDBusObjectPath>> reply = *watch;
        watch->deleteLater();
        if (seq != generation) return;
        available = !reply.isError();
        if (!available) {
            failure = "AccountsService is unavailable. Check the system service and refresh.";
            people.clear();
            emit changed();
            return;
        }
        failure.clear();
        struct Batch {
            QVariantList rows;
            qsizetype left;
            bool incomplete = false;
        };
        auto batch = std::make_shared<Batch>();
        const auto paths = reply.value();
        batch->left = paths.size();
        if (paths.isEmpty()) {
            people.clear();
            emit changed();
            return;
        }
        for (const auto &item : paths) {
            const auto path = item.path();
            auto *entry = new QDBusPendingCallWatcher(bus.asyncCall(details(path), 5000),this);
            connect(entry,&QDBusPendingCallWatcher::finished,this,[this,batch,path,entry,seq] {
                QDBusPendingReply<QVariantMap> result = *entry;
                entry->deleteLater();
                if (seq != generation) return;
                if (result.isError()) batch->incomplete = true;
                else if (const auto props = result.value(); isOtherLocalUser(props,path)) {
                    const auto login = props.value("UserName").toString();
                    const bool locked = props.value("Locked").toBool();
                    const bool admin = props.value("AccountType").toInt() == 1;
                    QSettings pending(pendingFile(),QSettings::IniFormat);
                    const bool recentlyCreated = validLogin(login) && pending.value(login).toString() == path;
                    if (recentlyCreated && !locked) pending.remove(login);
                    batch->rows << QVariantMap{{"login",login},{"name",props.value("RealName").toString()},
                        {"admin",admin},{"locked",locked},{"setup",recentlyCreated && locked && !admin}};
                }
                if (--batch->left) return;
                if (batch->incomplete) failure = "Some accounts could not be read. Refresh to try again.";
                people = batch->rows;
                std::sort(people.begin(),people.end(),[](const QVariant &a,const QVariant &b) {
                    return a.toMap().value("login").toString() < b.toMap().value("login").toString();
                });
                emit changed();
            });
        }
    });
}

QString Accounts::validate(const QString &name, const QString &displayName) const {
    if (!validLogin(name)) return "Use 1–32 lowercase letters, digits, underscores or hyphens. Start with a letter or underscore.";
    static const QRegularExpression forbidden(QStringLiteral("[,:\\p{Cc}\\p{Zl}\\p{Zp}]"));
    if (displayName.size() > 60 || forbidden.match(displayName).hasMatch())
        return "Use up to 60 characters without commas, colons or line breaks.";
    for (const auto &p : people)
        if (p.toMap().value("login").toString() == name) return "This username is already in use.";
    return {};
}

void Accounts::create(const QString &name, const QString &displayName) {
    if (!canCreate()) return;
    if (const auto problem = validate(name,displayName); !problem.isEmpty()) return notify(problem);
    auto msg = QDBusMessage::createMethodCall(service,root,service,"CreateUser");
    // The standard account type is fixed. Authorization belongs to polkit.
    msg << name << displayName.simplified() << qint32(0);
    msg.setInteractiveAuthorizationAllowed(true);
    working = true;
    notify("Approve the system request to add this account.");
    auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(msg,120000),this);
    connect(watch,&QDBusPendingCallWatcher::finished,this,[this,name,watch] {
        QDBusPendingReply<QDBusObjectPath> reply = *watch;
        watch->deleteLater();
        working = false;
        if (reply.isError()) {
            const auto error = reply.error().name();
            if (error.endsWith("UserExists")) notify("This username is already in use.");
            else if (error.contains("Denied") || error.contains("Permission") || error.contains("Cancel"))
                notify("The request was canceled or denied. An administrator must approve account creation.");
            else notify("Could not confirm account creation. Check the account list before trying again.");
        } else {
            // Keep an interrupted setup recoverable in the same user's Settings.
            QSettings pending(pendingFile(),QSettings::IniFormat);
            pending.setValue(name,reply.value().path());
            pending.sync();
            emit created();
            notify("Account " + name + " created. Choose Set password to enable sign-in.");
        }
        refresh();
    });
}

void Accounts::runPassword(const QString &name) {
    const QStringList args = name.isEmpty() ? QStringList{"/usr/bin/passwd"}
        : QStringList{"/usr/bin/pkexec","/usr/bin/passwd",name};
    if (!launch(args)) return notify("Could not start the system password tool. Please check your terminal.");
    notify(name.isEmpty() ? "Enter your current password, then your new password twice in the terminal. Check the result there."
                          : "Approve the request, then set the password for " + name + " in the terminal. Refresh when finished.");
}

void Accounts::changePassword() {
    if (canChange() && !working) runPassword({});
}

void Accounts::setupPassword(const QString &name) {
    if (!canCreate() || !validLogin(name)) return;
    const QString path = QSettings(pendingFile(),QSettings::IniFormat).value(name).toString();
    static const QRegularExpression expected(QStringLiteral("\\A/org/freedesktop/Accounts/User[1-9][0-9]*\\z"));
    if (!expected.match(path).hasMatch()) return;
    working = true;
    notify("Checking account status…");
    auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(details(path),5000),this);
    connect(watch,&QDBusPendingCallWatcher::finished,this,[this,name,path,watch] {
        QDBusPendingReply<QVariantMap> reply = *watch;
        watch->deleteLater();
        working = false;
        const QVariantMap user = reply.isError() ? QVariantMap{} : reply.value();
        if (!isOtherLocalUser(user,path) || user.value("UserName").toString() != name
            || user.value("AccountType",-1).toInt() != 0 || !user.value("Locked").toBool()) {
            notify("Account status changed. Check the refreshed account list.");
            refresh();
            return;
        }
        runPassword(name);
    });
}
