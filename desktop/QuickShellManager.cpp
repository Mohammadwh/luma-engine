#include <QImageReader>
#include <QUrl>
#include <QBuffer>
#include "QuickShellManager.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <csignal>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
QString executable(const QString &name) {
    return QStandardPaths::findExecutable(name,{"/usr/local/bin","/usr/bin","/bin"});
}
bool run(const QString &program, const QStringList &args, qint64 *pid = nullptr) {
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("LUMA_CONTROL");
    env.remove("LUMA_NATIVE_SESSION");
    env.remove("QT_WAYLAND_SHELL_INTEGRATION");
    process.setProcessEnvironment(env);
    process.setProgram(program);
    process.setArguments(args);
    process.setWorkingDirectory(QDir::homePath());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    return process.startDetached(pid);
}
QByteArray readSmall(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(16384) : QByteArray{};
}
QString started(int pid) {
    // Field 22 in procfs. The process name may itself contain spaces.
    const auto stat = readSmall(QString("/proc/%1/stat").arg(pid));
    const auto fields = stat.mid(stat.lastIndexOf(')') + 2).split(' ');
    if (fields.value(0) == "Z") return {};
    return QString::fromLatin1(fields.value(19));
}

// Never signal an unmanaged Quickshell. Pin the PID before checking the
// session record, executable and process birth time so PID reuse is harmless.
QString managed(const QString &marker, const QString &terminate = {}) {
    if (marker.isEmpty()) return {};
    const auto record = QJsonDocument::fromJson(readSmall(marker)).object();
    const auto path = record.value("profile").toString();
    const auto program = record.value("program").toString();
    const auto pid = record.value("pid").toInt();
    const auto start = record.value("start").toString();
    if (pid <= 1 || path.isEmpty() || program.isEmpty() || start.isEmpty()) return {};
    const auto process = QString("/proc/%1").arg(pid);
    const int fd = int(syscall(SYS_pidfd_open,pid,0));
    if (fd < 0) return {};
    bool matches = QFileInfo(process).ownerId() == ::getuid() && started(pid) == start &&
        QFileInfo(process + "/exe").canonicalFilePath() == program &&
        (program == QFileInfo(executable("qs")).canonicalFilePath() ||
         program == QFileInfo(executable("quickshell")).canonicalFilePath());
    if (matches && !terminate.isEmpty())
        matches = path == terminate && syscall(SYS_pidfd_send_signal,fd,SIGTERM,nullptr,0) == 0;
    ::close(fd);
    return matches ? path : QString{};
}
}

QuickShellManager::QuickShellManager(QObject *parent) : QObject(parent) {
    sandbox = qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW");
    root = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)).filePath("quickshell");
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const auto display = qgetenv("WAYLAND_DISPLAY");
    if (!sandbox && !display.isEmpty() && QDir::isAbsolutePath(runtime) &&
        QFileInfo(runtime).isDir() && QFileInfo(runtime).ownerId() == ::getuid()) {
        const auto key = QCryptographicHash::hash(display,QCryptographicHash::Sha256).toHex().left(20);
        marker = QDir(runtime).filePath("luma-qs-" + QString::fromLatin1(key) + ".json");
    }
    refresh();
}

void QuickShellManager::report(const QString &text) {
    status = text;
    emit changed();
}
static bool originalClock(const QString &path) {
    const QFileInfo f(path);
    if (f.isSymLink() || f.size()>16384 || f.size()<64 || f.canonicalFilePath()!=path) return false;
    const auto body = readSmall(path);
    return body.startsWith("// Luma clock.") && QCryptographicHash::hash(body,QCryptographicHash::Sha256).toHex() == readSmall(path+".luma-sha256");
}
void QuickShellManager::refresh() {
    program = executable("qs");
    if (program.isEmpty()) program = executable("quickshell");
    current = managed(marker);
    QVariantList list;
    const auto add = [&](const QString &name,const QString &path) {
        const QFileInfo f(path);
        if (!f.isFile() || !f.isReadable() || f.canonicalFilePath().isEmpty()) return;
        list << QVariantMap{{"name",name},{"path",f.absoluteFilePath()},{"target",f.canonicalFilePath()},{"editableClock",name.startsWith("LumaClock") && originalClock(path)}};
    };
    const QDir base(root);
    add("Default",base.filePath("shell.qml"));
    for (const auto &name : base.entryList(QDir::Dirs | QDir::NoDotAndDotDot,QDir::Name | QDir::IgnoreCase))
        add(name,base.filePath(name + "/shell.qml"));
    if (rows != list) rows = list;
    emit changed();
}
bool QuickShellManager::known(const QString &path) const {
    for (const auto &value : rows) {
        const auto row = value.toMap();
        if (row["path"].toString() == path)
            return QFileInfo(path).canonicalFilePath() == row["target"].toString();
    }
    return false;
}

void QuickShellManager::launch(const QString &path) {
    if (!available() || stopping || !known(path)) return report("Refresh the available profiles and try again.");
    QLockFile lock(marker + ".lock");
    if (!lock.tryLock(0)) return report("Another settings window is busy.");
    if (!managed(marker).isEmpty()) return report("Stop the current Luma-managed profile first.");
    QSaveFile record(marker);
    if (!record.open(QIODevice::WriteOnly)) return report("Cannot create the session record.");
    qint64 pid = 0;
    if (!run(program,{"-p",path},&pid)) return report("Could not launch Quickshell.");
    const auto birth = started(int(pid));
    const auto entry = QJsonObject{{"profile",path},{"program",QFileInfo(program).canonicalFilePath()},
                                   {"pid",int(pid)},{"start",birth}};
    const auto bytes = QJsonDocument(entry).toJson();
    if (birth.isEmpty() || record.write(bytes) != bytes.size() || !record.commit())
        return report("Could not track the Quickshell process. Check the profile and runtime directory.");
    current = path;
    report("Starting Quickshell…");
    QTimer::singleShot(900,this,[this,path] {
        if (current != path || stopping) return;
        refresh();
        report(current.isEmpty() ? "Quickshell exited. Check the profile, its dependencies and any existing instance."
                                 : "Running for this session. Closing Settings leaves the profile running.");
    });
}
void QuickShellManager::stop(bool restart) {
    if (!available() || stopping || current.isEmpty()) return;
    if (restart && !known(current)) return report("Refresh and review the profile before restarting.");
    const auto name = current;
    if (managed(marker,name).isEmpty()) {
        refresh();
        return report("Could not verify or stop this profile.");
    }
    stopping = true;
    report("Stopping Quickshell…");
    waitForStop(restart ? name : QString{},30);
}
void QuickShellManager::waitForStop(const QString &name, int attempts) {
    QTimer::singleShot(100,this,[this,name,attempts] {
        if (!managed(marker).isEmpty()) {
            if (attempts > 0) return waitForStop(name,attempts-1);
            stopping = false;
            return report("Quickshell is still running. Try again later.");
        }
        stopping = false;
        current.clear();
        if (!name.isEmpty()) return launch(name);
        report("Stopped.");
    });
}
void QuickShellManager::folder(const QString &path) {
    if (sandbox || (!path.isEmpty() && !known(path))) return;
    const auto dir = path.isEmpty() ? root : QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir) || !run(QCoreApplication::applicationFilePath(),{"--files",dir}))
        report("Could not open this folder.");
}
void QuickShellManager::edit(const QString &path) {
    if (sandbox || !known(path)) return;
    // Explicit editor only. A generic URI handler could execute QML.
    for (const auto *name : {"kate","kwrite","gedit","gnome-text-editor","mousepad","xed","codium","code"}) {
        const auto editor = executable(name);
        if (!editor.isEmpty() && run(editor,{path})) return;
    }
    const auto kitty = executable("kitty");
    const auto nano = executable("nano");
    if (!kitty.isEmpty() && !nano.isEmpty() && run(kitty,{nano,path})) return;
    report("No supported text editor found. Open the folder to edit shell.qml manually.");
}

void QuickShellManager::createClock(int corner, const QString &accent, int size, int format, int finish, int gap, int rounding, bool date, const QString &replacePath) {
    if (gap < 0 || gap > 120 || rounding < 0 || rounding > 40) return;
    if (size < 0 || size > 2 || format < 0 || format > 2 || finish < 0 || finish > 2) return;
    static const QRegularExpression rgb("^#[0-9a-fA-F]{6}$");
    if (sandbox || corner < 0 || corner > 3 || !rgb.match(accent).hasMatch()) return;
    QDir base(root);
    if (!base.mkpath(".")) return report("Cannot write to the Quickshell folder.");
    for (int i = 1; i < 101; ++i) {
        const auto name = i == 1 ? QString("LumaClock") : QString("LumaClock-%1").arg(i);
        const auto path = base.filePath(name + "/shell.qml");
        const bool update = !replacePath.isEmpty();
        if (update && replacePath != path) continue;
        if (update && (!known(path) || !originalClock(path)))
            return report("This clock has been edited outside Settings. Create a separate profile instead.");
        if (!update && !base.mkdir(name)) continue;
        QSaveFile file(path);
        const auto code = QStringLiteral(R"QML(// Luma clock. Change the colors, size and margins to suit your desktop.
import QtQuick
import Quickshell

PanelWindow {
    anchors { %1: true; %2: true }
    margins { %1: %12; %2: %12 }
    aboveWindows: false
    exclusionMode: ExclusionMode.Ignore
    implicitWidth: %4
    implicitHeight: %5
    color: "transparent"
    SystemClock { id: clock; precision: SystemClock.%6 }
    Rectangle {
        anchors.fill: parent
        color: "%7"
        radius: %13
        border.color: "%8"
        Column {
            anchors.centerIn: parent
            spacing: 4
            Text { text: Qt.formatDateTime(clock.date,"%9"); color: "white"; font.pixelSize: %10; font.bold: true }
            Text { visible: %14; text: Qt.formatDateTime(clock.date,"dddd, MMM d"); color: "%3"; font.pixelSize: %11 }
        }
    }
}
)QML").arg(corner >= 2 ? "bottom" : "top",corner%2 ? "left" : "right",accent,
            QString::number((format ? 300 : 236)*(size+4)/5), QString::number(116*(size+4)/5),
            format == 2 ? "Seconds" : "Minutes",
            finish == 2 ? "transparent" : finish == 1 ? "#9911192b" : "#e111192b",
            finish == 2 ? "transparent" : accent,
            format == 2 ? "HH:mm:ss" : format == 1 ? "h:mm AP" : "HH:mm",
            QString::number(41*(size+4)/5),QString::number(15*(size+4)/5), QString::number(gap), QString::number(rounding), date ? "true" : "false").toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(code) != code.size() || !file.commit()) {
            if (!update) base.rmdir(name);
            return report("Cannot write shell.qml.");
        }
        QSaveFile signature(path+".luma-sha256");
        const auto digest=QCryptographicHash::hash(code,QCryptographicHash::Sha256).toHex();
        if (!signature.open(QIODevice::WriteOnly) || signature.write(digest)!=digest.size() || !signature.commit()) {
            refresh();
            return report("Clock saved. Visual updates unavailable for this profile.");
        }
        refresh();
        return report(name + " is ready. Review or edit it before choosing Start.");
    }
    report("Could not create a new profile folder.");
}


namespace {
QString fetchConfig() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/fastfetch/config.jsonc";
}
bool commitPrivate(const QString &path, const QByteArray &bytes) {
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.setPermissions(QFile::ReadOwner|QFile::WriteOwner)
        && f.write(bytes)==bytes.size() && f.commit();
}
}
QUrl QuickShellManager::terminalLogo() const {
    const auto logo = QJsonDocument::fromJson(readSmall(fetchConfig())).object()["logo"].toObject();
    auto src = logo["source"].toString();
    if (src.startsWith("~/")) src.replace(0,1,QDir::homePath());
    return src.startsWith('/') && QFileInfo(src).isFile() ? QUrl::fromLocalFile(src) : QUrl();
}

void QuickShellManager::setTerminalLogo(const QUrl &url, int width, bool reset) {
    if (sandbox || width < 12 || width > 48) return;
    const auto path = fetchConfig();
    const auto backup = path + ".luma-logo";
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || QFileInfo(path).isSymLink() || QFileInfo(backup).isSymLink())
        return report("Cannot safely update the Fastfetch configuration.");
    QLockFile lock(path+".luma-lock");
    if (!lock.tryLock(0)) return report("Fastfetch settings are busy.");
    const bool exists = QFileInfo::exists(path);
    auto doc = QJsonDocument::fromJson(readSmall(path));
    if (exists && (!doc.isObject() || QFileInfo(path).size()>16384))
        return report("This Fastfetch file has comments, custom syntax or is too large. It was left unchanged.");
    auto config = doc.object();
    const auto previous = config.value("logo");
    if (reset) {
        const auto saved = QJsonDocument::fromJson(readSmall(backup)).object();
        if (!saved.contains("present")) return report("No previous logo to restore.");
        if (saved["present"].toBool()) config.insert("logo",saved.value("logo"));
        else config.remove("logo");
    } else {
        const auto source = url.toLocalFile();
        QImageReader reader(source);
        const auto size = reader.size();
        if (!url.isLocalFile() || !QFileInfo(source).isFile() || QFileInfo(source).size()>32*1024*1024
            || !size.isValid() || qint64(size.width())*size.height()>40000000
            || !QList<QByteArray>{"png","jpeg","webp"}.contains(reader.format()))
            return report("Choose a local PNG, JPEG or WebP under 32 MB and 40 megapixels.");
        reader.setAutoTransform(true);
        const auto image = reader.read();
        if (image.isNull()) return report("Could not decode this picture.");
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        if (!image.scaled(800,800,Qt::KeepAspectRatio,Qt::SmoothTransformation).save(&buf,"PNG"))
            return report("Could not convert the logo.");
        const auto name = QFileInfo(path).absolutePath()+"/luma-"+QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex().left(16)+".png";
        if (!commitPrivate(name,bytes)) return report("Could not store the image.");
        if (!QFileInfo::exists(backup) && !commitPrivate(backup,QJsonDocument(QJsonObject{
            {"present",!previous.isUndefined()},{"logo",previous}}).toJson(QJsonDocument::Compact)))
            return report("Could not back up the original logo.");
        auto logo = previous.toObject();
        logo["type"]="kitty-direct";
        logo["source"]=name;
        logo["width"]=width;
        logo["height"]=qBound(2,qRound(width*.5*image.height()/image.width()),36);
        config["logo"]=logo;
    }
    const auto output = QJsonDocument(config).toJson(QJsonDocument::Compact);
    if (output.size()>16384 || !commitPrivate(path,output)) return report("Could not save Fastfetch settings.");
    if (reset) QFile::remove(backup);
    report("Saved. Open Kitty and run fastfetch to see the logo.");
}
