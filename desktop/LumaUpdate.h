#pragma once
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <memory>

class LumaUpdate final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString operation READ operation NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString revision READ revision CONSTANT)
    Q_PROPERTY(bool canRollback READ canRollback NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool sessionSwitched READ sessionSwitched NOTIFY changed)
    Q_PROPERTY(QString lumaMessage READ lumaMessage NOTIFY changed)
    Q_PROPERTY(QString packageMessage READ packageMessage NOTIFY changed)
    Q_PROPERTY(bool packagesChecked READ packagesChecked NOTIFY changed)
    Q_PROPERTY(int packageCount READ packageCount NOTIFY changed)
    Q_PROPERTY(QStringList packages READ packages NOTIFY changed)
    Q_PROPERTY(bool scheduleReady READ scheduleReady NOTIFY changed)
    Q_PROPERTY(bool autoInstall READ autoInstall NOTIFY changed)
    Q_PROPERTY(bool autoLuma READ autoLuma NOTIFY changed)
    Q_PROPERTY(bool autoPackages READ autoPackages NOTIFY changed)
    Q_PROPERTY(int day READ day NOTIFY changed)
    Q_PROPERTY(int hour READ hour NOTIFY changed)
    Q_PROPERTY(int minute READ minute NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(QString pausedUntil READ pausedUntil NOTIFY changed)
    Q_PROPERTY(QString nextRun READ nextRun NOTIFY changed)
    Q_PROPERTY(QString lastRun READ lastRun NOTIFY changed)

  public:
    explicit LumaUpdate(QObject *parent, bool background = false) : QObject(parent) {
        if (background && !qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW")) {
            connect(&daily, &QTimer::timeout, this, &LumaUpdate::dailyCheck);
            daily.start(24 * 60 * 60 * 1000);
            QTimer::singleShot(40000, this, &LumaUpdate::dailyCheck);
        }
    }
    bool busy() const { return !action.isEmpty(); }
    QString operation() const { return action; }
    bool automatic() {
        prefs.sync();
        return prefs.value("automatic", false).toBool();
    }
    void setAutomatic(bool enabled) {
        prefs.setValue("automatic", enabled);
        prefs.sync();
        if (prefs.status() != QSettings::NoError)
            note = "Could not save update notifications.";
        emit changed();
    }
    QString notice() const { return note; }
    QString status() const { return report; }
    QString latest() const { return tag; }
    bool available() const { return newer; }
    bool sessionSwitched() const { return switched; }
    QString lumaMessage() const { return releaseNote; }
    QString packageMessage() const { return archNote; }
    bool packagesChecked() const { return count >= 0; }
    int packageCount() const { return qMax(0, count); }
    QStringList packages() const { return rows; }
    bool scheduleReady() const { return !schedule.isEmpty(); }
    bool autoInstall() const { return schedule.value("autoInstall").toBool(); }
    bool autoLuma() const { return schedule.value("autoLuma").toBool(true); }
    bool autoPackages() const { return schedule.value("autoPackages").toBool(true); }
    int day() const { return schedule.value("day").toInt(); }
    int hour() const { return schedule.value("hour").toInt(3); }
    int minute() const { return schedule.value("minute").toInt(); }
    bool paused() const { return schedule.value("paused").toBool(); }
    QString pausedUntil() const { return schedule.value("pausedUntil").toString(); }
    QString nextRun() const { return schedule.value("nextRun").toString(); }
    QString lastRun() const { return schedule.value("lastRun").toString(); }
    bool canRollback() const {
        return !switched && QFile::exists(QCoreApplication::applicationDirPath() + "/../PREVIOUS");
    }
    QString revision() const {
        auto value = QCoreApplication::applicationVersion();
        QFile f(QCoreApplication::applicationDirPath() + "/../REVISION");
        if (f.open(QIODevice::ReadOnly))
            value += " · " + QString::fromLatin1(f.read(10)).trimmed();
        return value;
    }

    Q_INVOKABLE void run(const QString &op) {
        if (busy()) return;
        // This Settings process still points at the previous installation.
        if (switched && op != "status" && op != "health") return;
        if (op == "check" || op == "check-luma") {
            tag.clear();
            newer = false;
            releaseNote.clear();
            start(op, {"check"});
        } else if (op == "check-packages")
            start(op, {"packages"});
        else if (op == "health" || op == "status")
            start(op, {op});
        else if (op == "install" && available())
            start(op, {op, tag}, true);
        else if (op == "upgrade" || (op == "update-all" && packagesChecked() && (available() || packageCount() > 0)) || (op == "rollback" && canRollback()))
            start(op, {op}, true);
    }

    Q_INVOKABLE void saveSchedule(bool enabled, bool luma, bool arch, int weekday, int h, int m) {
        if (switched || busy() || !scheduleReady()) return;
        if ((enabled && !luma && !arch) || !validTime(weekday, h, m)) {
            note = "Select an update source and a valid local time.";
            emit changed();
            return;
        }
        start("schedule", {"schedule", QString::number(enabled), QString::number(luma), QString::number(arch),
                           QString::number(weekday), QString::number(h), QString::number(m)}, true);
    }

    Q_INVOKABLE void pause(int hours) {
        if (switched || busy() || !scheduleReady() || hours < 0 || hours > 720) return;
        start("pause", {"pause", QString::number(hours)}, true);
    }

  signals:
    void changed();
    void updateReady(const QString &summary);

  private:
    friend class LumaUpdateTest;
    QString helper = QCoreApplication::applicationDirPath() + "/luma-update";
    QString action, note, tag, report, releaseNote, archNote;
    QStringList rows;
    int count = -1;
    bool newer = false, switched = false;
    QJsonObject schedule;
    QSettings prefs{"Luma", "Update"};
    QTimer daily;
    std::unique_ptr<QEventLoopLocker> transaction;

    static bool validTime(int d, int h, int m) {
        return d >= 0 && d <= 7 && h >= 0 && h <= 23 && m >= 0 && m <= 59;
    }
    static bool validSchedule(const QJsonObject &s) {
        return s.value("autoInstall").isBool() && s.value("autoLuma").isBool()
            && s.value("autoPackages").isBool() && s.value("paused").isBool()
            && validTime(s.value("day").toInt(-1), s.value("hour").toInt(-1), s.value("minute").toInt(-1));
    }
    void dailyCheck() {
        // The shell and Settings are separate processes. Re-read the system
        // pause each time, and skip background network access on a read error.
        if (!busy() && automatic()) start("daily", {"status"});
    }
    void start(const QString &op, QStringList args, bool admin = false) {
        if (admin) {
            static const QRegularExpression installed(
                R"(^/usr/local/lib/luma-[0-9]+\.[0-9]+\.[0-9]+/bin/luma-update$)");
            if (!installed.match(helper).hasMatch() || qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW")) {
                note = "Open Settings from the installed Luma session to make this change.";
                emit changed();
                return;
            }
            // Closing the last Settings window must not destroy a running
            // pkexec process halfway through a package transaction.
            transaction = std::make_unique<QEventLoopLocker>();
            args = QStringList{"--disable-internal-agent", helper} + args;
            note = "Waiting for authorization and completion…";
        } else if (op == "check" || op == "check-luma" || op == "check-packages") {
            note = op == "check-packages" ? "Checking Arch packages…" : "Checking Luma releases…";
        }
        action = op;
        emit changed();
        launch(admin ? "/usr/bin/pkexec" : helper, args);
    }
    void launch(const QString &program, const QStringList &args) {
        auto *process = new QProcess(this);
        const auto command = transaction ? action : args.first();
        auto finish = [this, process, command](int code) {
            const auto result = QJsonDocument::fromJson(process->readAllStandardOutput()).object();
            process->deleteLater();
            complete(command, code, result);
        };
        connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus s) {
            finish(s == QProcess::NormalExit ? code : -1);
        });
        connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) finish(-1);
        });
        if (command == "install" || command == "update-all" || command == "upgrade") {
            connect(process, &QProcess::readyReadStandardError, this,
                    [this, process, buffer = QByteArray()]() mutable {
                buffer += process->readAllStandardError();
                while (buffer.contains('\n')) {
                    const int end = buffer.indexOf('\n');
                    const auto line = buffer.left(end);
                    buffer.remove(0, end + 1);
                    if (line.startsWith("LUMA_PROGRESS:")) {
                        note = QString::fromUtf8(line.mid(14)).left(240);
                        emit changed();
                    }
                }
                if (buffer.size() > 8192) buffer.clear();
            });
        } else {
            process->setStandardErrorFile(QProcess::nullDevice());
        }
        process->start(program, args);
    }
    void complete(const QString &command, int code, const QJsonObject &result) {
        QString message = result.value("message").toString();
        const bool ok = code == 0 && !result.isEmpty();
        if (message.isEmpty())
            message = code == 126 ? "Authorization cancelled." :
                code == 127 && transaction ? "Administrator authorization unavailable. Check the Luma authentication service." :
                "Unable to complete the update request.";
        const bool background = action == "daily";
        if (command == "status" || command == "schedule" || command == "pause") {
            if (ok && validSchedule(result)) {
                schedule = result;
                if (command != "status") note = message;
                if (background && !paused() && automatic()) {
                    launch(helper, {"check"});
                    return;
                }
            } else {
                if (command == "status") schedule = {};
                note = ok ? "Could not read update preferences." : message;
            }
        } else if (command == "health") {
            report = message;
        } else if (command == "check") {
            static const QRegularExpression stableTag(
                R"(^v[0-9]{1,5}\.[0-9]{1,5}\.[0-9]{1,5}(?:-r[0-9]{1,5})?$)");
            const auto checkedTag = result.value("tag").toString();
            const bool valid = ok && stableTag.match(checkedTag).hasMatch() && result.value("available").isBool();
            tag = valid ? checkedTag : QString();
            newer = valid && !switched && result.value("available").toBool();
            releaseNote = ok && !valid ? "Invalid release information. Check again." : message;
            if (action == "check" || background) {
                note = "Checking Arch packages…";
                emit changed();
                launch(helper, {"packages"});
                return;
            }
            note.clear();
        } else if (command == "packages") {
            archNote = message;
            count = ok ? result.value("count").toInt(-1) : -1;
            rows.clear();
            if (packagesChecked()) {
                for (const auto &row : result.value("packages").toArray()) {
                    if (row.isString()) rows.append(row.toString());
                    if (rows.size() >= 300) break;
                }
            }
            note.clear();
            if (background && automatic()) {
                QStringList updates;
                if (newer) updates << "Luma " + tag;
                if (count > 0) updates << QString("%1 Arch package%2").arg(count).arg(count == 1 ? "" : "s");
                if (!updates.isEmpty()) emit updateReady(updates.join(" · "));
            }
        } else {
            note = message;
            if (command == "install" || (ok && command == "rollback")) {
                // Consume each approval once. A failed install must fetch a
                // fresh tag before retrying, even if authorization was cancelled.
                switched = ok;
                newer = false;
                tag.clear();
                releaseNote = message;
                note.clear();
            }
            if (ok && (command == "upgrade" || command == "update-all")) {
                count = -1;
                rows.clear();
                archNote = "Arch upgrade completed. Check again for new packages.";
            }
            if (ok && command == "update-all") {
                if (result.value("lumaUpdated").toBool()) switched = true;
                if (!result.value("lumaError").toBool()) newer = false;
                releaseNote = result.value("lumaMessage").toString(message);
            }
        }
        transaction.reset();
        action.clear();
        emit changed();
    }
};
