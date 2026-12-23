#include "Appearance.h"
#include <QGuiApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>
#include <sys/stat.h>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <polkitqt1-agent-listener.h>
#include <polkitqt1-details.h>
#include <polkitqt1-subject.h>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <QLoggingCategory>
#include <utility>
#include <unistd.h>

using namespace PolkitQt1;

// No command execution or IPC API for passwords. The authority supplies the
// identities and cookie; the system authentication helper handles PAM.
class AuthAgent final : public Agent::Listener {
    Q_OBJECT
    Agent::Session *session = nullptr;
    Agent::AsyncResult *pending = nullptr;
    QString ticket;
    Identity::List identities;
    bool waiting = false;
    bool cancelled = false;
    int selected = -1;

    void finish() {
        auto *result = std::exchange(pending, nullptr);
        waiting = false;
        selected = -1;
        ticket.clear();
        identities.clear();
        emit dismissed();
        if (result)
            result->setCompleted();
    }

    void begin() {
        session = new Agent::Session(identities.at(selected), ticket, nullptr, this);
        connect(session, &Agent::Session::request, this, [this](const QString &text, bool echo) {
            if (cancelled)
                return;
            waiting = true;
            emit prompt(text, echo);
        });
        connect(session, &Agent::Session::showError, this, &AuthAgent::notice);
        connect(session, &Agent::Session::showInfo, this, &AuthAgent::notice);
        connect(session, &Agent::Session::completed, this, [this](bool success) {
            session->deleteLater();
            session = nullptr;
            waiting = false;
            if (success || cancelled) {
                finish();
            } else {
                emit failed();
            }
        });
        session->initiate();
    }

  public:
    bool idle() const { return !session && !pending; }

    void initiateAuthentication(const QString &action, const QString &message, const QString &,
                                const Details &details, const QString &cookie,
                                const Identity::List &users, Agent::AsyncResult *result) override {
        if (pending || users.isEmpty()) {
            result->setError(QStringLiteral("No available authentication prompt"));
            result->setCompleted();
            return;
        }
        pending = result;
        cancelled = false;
        identities = users;
        ticket = cookie;
        QStringList names;
        const QString self = UnixUserIdentity(getuid()).toString();
        int preferred = 0;
        for (const auto &user : users) {
            const QString name = user.toString();
            if (name == self)
                preferred = names.size();
            names << (name.startsWith("unix-user:") ? name.mid(10) : name);
        }
        emit opened(action, message, details.lookup("program"), names, preferred);
        if (users.size() == 1)
            choose(0);
    }

    bool initiateAuthenticationFinish() override { return true; }

    Q_INVOKABLE void cancelAuthentication() override {
        if (!pending || cancelled)
            return;
        cancelled = true;
        waiting = false;
        emit dismissed();
        if (session)
            session->cancel();
        else
            finish();
    }

    Q_INVOKABLE void choose(int index) {
        if (!pending || cancelled || session || index < 0 || index >= identities.size())
            return;
        selected = index;
        begin();
    }

    Q_INVOKABLE void respond(const QString &answer) {
        if (!session || !waiting || cancelled)
            return;
        waiting = false;
        session->setResponse(answer);
    }

  signals:
    void opened(QString action, QString message, QString program, QStringList users, int index);
    void prompt(QString label, bool echo);
    void notice(QString text);
    void failed();
    void dismissed();
};

// The compositor can replace the desktop without replacing the policy agent.
// Follow the managed shell only when idle, keeping the same supervised PID.
// Never obtain a program path from a request, desktop entry or environment.
static void followShell(AuthAgent &agent) {
    const auto display = qgetenv("WAYLAND_DISPLAY");
    const QRegularExpression installed(
        QStringLiteral(R"(\A/usr/local/lib/luma-[0-9]{1,5}(?:\.[0-9]{1,5}){2}/bin\z)"));
    if (display.isEmpty() || qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW") ||
        !installed.match(QCoreApplication::applicationDirPath()).hasMatch()) return;
    const auto service = "org.luma.Shell.d" + QString::fromLatin1(display.toHex());
    auto *watch = new QDBusServiceWatcher(service, QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForOwnerChange, &agent);
    auto *timer = new QTimer(&agent);
    timer->setSingleShot(true);
    timer->setInterval(2000);
    QObject::connect(watch, &QDBusServiceWatcher::serviceOwnerChanged, timer,
        [timer] { timer->start(); });
    QObject::connect(timer, &QTimer::timeout, &agent, [timer, service, installed, &agent] {
        if (!agent.idle()) {
            timer->start();
            return;
        }
        auto *bus = QDBusConnection::sessionBus().interface();
        if (!bus) return;
        const auto pid = bus->servicePid(service);
        if (!pid.isValid() || !pid.value()) return;
        const QFileInfo shell(QFileInfo(QString("/proc/%1/exe").arg(pid.value())).symLinkTarget());
        const auto bin = shell.absolutePath();
        if (shell.fileName() != "luma-desktop" || !installed.match(bin).hasMatch()) return;
        const auto target = bin + "/luma-auth";
        // Require an immutable root-managed path, even if a different client
        // claimed the bus name. Private builds never participate.
        for (const auto &path : {QFileInfo(bin).absolutePath(), bin, shell.filePath(), target}) {
            const QFileInfo entry(path);
            if (entry.canonicalFilePath() != path || entry.ownerId() != 0 ||
                entry.permissions() & (QFile::WriteGroup | QFile::WriteOther)) return;
        }
        const auto file = QFile::encodeName(target);
        struct stat running{}, next{};
        if (::stat("/proc/self/exe", &running) || ::stat(file.constData(), &next) ||
            !S_ISREG(next.st_mode) || (next.st_mode & (S_ISUID | S_ISGID)) ||
            (running.st_ino == next.st_ino && running.st_dev == next.st_dev)) return;
        ::execl(file.constData(), file.constData(), static_cast<char *>(nullptr));
        qWarning("Could not switch to the installed authorization agent");
    });
    timer->start();
}

int main(int argc, char **argv) {
    const rlimit noCore{0, 0};
    setrlimit(RLIMIT_CORE, &noCore);
    if (prctl(PR_SET_DUMPABLE, 0) != 0)
        return 1;
    QLoggingCategory::setFilterRules("*.debug=false");
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle("Basic");
    AuthAgent agent;
    Appearance appearance;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"agent", QVariant::fromValue(static_cast<QObject *>(&agent))}});
    engine.rootContext()->setContextProperty("lumaAppearance", &appearance);
    engine.load(QUrl::fromLocalFile(app.applicationDirPath() + "/../share/luma/desktop/Authorize.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    const auto id = qEnvironmentVariable("XDG_SESSION_ID");
    const auto subject = id.isEmpty() ? UnixSessionSubject(qint64(getpid())) : UnixSessionSubject(id);
    if (!agent.registerListener(subject, "/org/luma/AuthenticationAgent"))
        return 2;
    followShell(agent);
    return app.exec();
}

#include "AuthAgent.moc"
