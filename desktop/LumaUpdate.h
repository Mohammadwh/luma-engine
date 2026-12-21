#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QTimer>

class LumaUpdate final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString revision READ revision CONSTANT)
    Q_PROPERTY(bool canRollback READ canRollback NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    QString note, tag, report;
    bool newer = false, working = false;
    QSettings prefs{"Luma", "Update"};
    QTimer daily;
    QString helper() const { return QCoreApplication::applicationDirPath() + "/luma-update"; }

  public:
    explicit LumaUpdate(QObject *parent, bool background = false) : QObject(parent) {
        connect(&daily, &QTimer::timeout, this, [this] {
            if (automatic() && !busy())
                run("check");
        });
        if (background && !qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW")) {
            daily.start(24 * 60 * 60 * 1000);
            QTimer::singleShot(40000, this, [this] {
                if (automatic() && !busy())
                    run("check");
            });
        }
    }
    bool busy() const { return working; }
    bool automatic() {
        prefs.sync();
        return prefs.value("automatic", false).toBool();
    }
    void setAutomatic(bool enabled) {
        prefs.setValue("automatic", enabled);
        prefs.sync();
        emit changed();
    }
    QString notice() const { return note; }
    QString status() const { return report; }
    QString latest() const { return tag; }
    bool available() const { return newer; }
    bool canRollback() const {
        return QFile::exists(QCoreApplication::applicationDirPath() + "/../PREVIOUS");
    }
    QString revision() const {
        auto value = QCoreApplication::applicationVersion();
        QFile f(QCoreApplication::applicationDirPath() + "/../REVISION");
        if (f.open(QIODevice::ReadOnly))
            value += " · " + QString::fromLatin1(f.read(10)).trimmed();
        return value;
    }
    Q_INVOKABLE void run(const QString &op) {
        if (working || !QStringList{"check", "install", "rollback", "health"}.contains(op))
            return;
        const bool admin = op == "install" || op == "rollback";
        if ((op == "install" && !newer) || (op == "rollback" && !canRollback()))
            return;
        if (admin && !helper().startsWith("/usr/local/lib/luma-")) {
            note = "Install Luma system-wide before using this action.";
            emit changed();
            return;
        }
        auto *p = new QProcess(this);
        QStringList args{op};
        if (op == "install")
            args << tag;
        if (admin)
            args = QStringList{"--disable-internal-agent", helper()} + args;
        working = true;
        if (op != "health")
            note = admin ? "Waiting for authorization and verification…" : "Checking GitHub releases…";
        emit changed();
        auto finish = [this, p, op, admin](int code) {
            auto result = QJsonDocument::fromJson(p->readAllStandardOutput()).object();
            QString message = result.value("message").toString();
            if (message.isEmpty())
                message = code == 126 ? "Authorization cancelled."
                                      : "Unable to finish. Check network access and authorization.";
            if (op == "health")
                report = message;
            else
                note = message;
            if (op == "check") {
                tag = result.value("tag").toString();
                newer = code == 0 && result.value("available").toBool();
                if (newer)
                    emit updateReady(tag);
            }
            if (admin && code == 0)
                newer = false;
            working = false;
            p->deleteLater();
            emit changed();
        };
        connect(p, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus s) {
            finish(s == QProcess::NormalExit ? code : -1);
        });
        connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart)
                finish(-1);
        });
        p->start(admin ? "/usr/bin/pkexec" : helper(), args);
    }
  signals:
    void changed();
    void updateReady(const QString &tag);
};
