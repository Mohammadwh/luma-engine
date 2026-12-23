#include "LoginSettings.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QThread>
#include <QUrl>
#include <fcntl.h>
#include <memory>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
const QString helper = QStringLiteral("/usr/local/lib/luma-0.15.0/bin/luma-login-theme");
const QString theme = QStringLiteral("/usr/share/sddm/themes/luma-eclipse/");
const QString selection = QStringLiteral("/etc/sddm.conf.d/zz-luma.conf");
const QByteArray marker = QByteArrayLiteral("# Managed by Luma login\n");
QString path(const QString &name) {
    return QStringLiteral("/var/lib/luma-login/%1/").arg(getuid()) + name;
}
QByteArray config(const QString &key) {
    QFile f(key);
    return f.open(QIODevice::ReadOnly) ? f.read(1024) : QByteArray();
}
QByteArray profileBytes(const QByteArray &json) {
    return QByteArrayLiteral("[General]\nAppearance=") + json.toPercentEncoding() + '\n';
}
bool checkedAsset(const QString &file, qint64 size, const QByteArray &digest) {
    const QFileInfo info(file);
    if (info.isSymLink() || !info.isFile() || info.ownerId() != 0 ||
        (info.permissions() & (QFile::WriteGroup | QFile::WriteOther)) || info.size() != size)
        return false;
    QFile asset(file);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return asset.open(QIODevice::ReadOnly) && hash.addData(&asset) && hash.result().toHex() == digest;
}
bool sharedPhoto() {
    return QFileInfo(path("background.jpg")).size() > 0;
}
}

LoginSettings::LoginSettings(QObject *parent) : QObject(parent) {}

bool LoginSettings::available() const {
    const QFileInfo tool(helper);
    return !qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW") && tool.isExecutable() && !tool.isSymLink() && tool.ownerId() == 0 &&
           QFileInfo("/usr/bin/pkexec").isExecutable() && QFileInfo::exists(theme + "Main.qml");
}

bool LoginSettings::active() const {
    QFile local("/etc/sddm.conf");
    static const QRegularExpression current("(?im)^\\s*Current\\s*=\\s*([^\\r\\n]*)");
    if (local.open(QIODevice::ReadOnly)) {
        const auto match = current.match(QString::fromUtf8(local.readAll()));
        if (match.hasMatch() && match.captured(1).trimmed() != "luma-eclipse") return false;
    }
    return config(selection) == marker + "[Theme]\nCurrent=luma-eclipse\n";
}

bool LoginSettings::owner() const {
    return !qEnvironmentVariableIsSet("LUMA_PRIVATE_PREVIEW") && active() && QFileInfo(path("appearance.ini")).isFile() && config(theme + "theme.conf.user") ==
        marker + "[General]\nSyncUid=" + QByteArray::number(getuid()) + "\n";
}

QByteArray LoginSettings::encoded(const QVariantMap &settings, bool custom) {
    QJsonObject obj;
    const auto color = [&](const QString &name, const QString &fallback) {
        static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}\\z"));
        const auto value = settings.value(name).toString();
        obj.insert(name, hex.match(value).hasMatch() ? value.toLower() : fallback);
    };
    color("Accent", "#2aabee");
    color("Surface", "#172533");
    color("Text", "#ffffff");
    obj.insert("Layout", qBound(0, settings.value("Layout",0).toInt(), 2));
    obj.insert("Style", qBound(0, settings.value("Style",0).toInt(), 2));
    obj.insert("Dimming", qBound(0, settings.value("Dimming",24).toInt(), 80));
    for (const auto key : {"ShowClock","Clock12","ShowPower","ShowAvatar"}) {
        const auto value = settings.value(key);
        obj.insert(key, value.metaType().id() == QMetaType::Bool ?
                         value.toBool() : QString::fromLatin1(key) != "Clock12");
    }
    obj.insert("Wallpaper", custom);
    // A profile may select a packaged wallpaper by ID, never by path.
    const auto id = QJsonValue::fromVariant(settings.value("Template")).toInt();
    if (!custom && id >= 1 && id <= 3) obj.insert("Template", id);
    if (!custom && (id == 1 || id == 2))
        obj.insert("Animated", QJsonValue::fromVariant(settings.value("Animated")).toBool(true));
    const auto enfield = settings.value("Enfield");
    if (custom && enfield.metaType().id() == QMetaType::Bool && enfield.toBool())
        obj.insert("Enfield", true);
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QByteArray LoginSettings::photo(const QString &url) {
    const QUrl source(url);
    if (!source.isLocalFile() || !source.authority().isEmpty()) return {};
    const QFileInfo input(source.toLocalFile());
    if (!input.isAbsolute() || !input.isFile() || input.isSymLink() ||
        input.size() <= 0 || input.size() > 64 * 1024 * 1024) return {};
    QFile file(input.filePath());
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto format = QImageReader::imageFormat(&file);
    if (format != "jpeg" && format != "png" && format != "webp") return {};
    QImageReader reader(&file, format);
    const auto size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 64000000) return {};
    if (size.width() > 3840 || size.height() > 2160)
        reader.setScaledSize(size.scaled(3840,2160,Qt::KeepAspectRatio));
    reader.setAutoTransform(true);
    const auto inputImage = reader.read();
    if (inputImage.isNull()) return {};
    // Repaint onto a new surface to discard metadata and transparency.
    QImage output(inputImage.size(), QImage::Format_RGB32);
    if (output.isNull()) return {};
    output.fill(Qt::black);
    QPainter(&output).drawImage(0,0,inputImage);
    QBuffer image;
    if (!image.open(QIODevice::WriteOnly) || !output.save(&image,"JPEG",89) ||
        image.size() > 12*1024*1024) return {};
    return image.data();
}

// Never create files in the display manager's namespace. The helper
// provisions these slots inside a root-owned, non-user-writable directory.
bool LoginSettings::writeFile(const QString &file, const QByteArray &bytes) {
    const int fd = ::open(QFile::encodeName(file).constData(),
                          O_WRONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat info{};
    bool ok = ::fstat(fd,&info) == 0 && S_ISREG(info.st_mode) &&
              info.st_uid == getuid() && info.st_nlink == 1 &&
              ::flock(fd,LOCK_EX | LOCK_NB) == 0 && ::ftruncate(fd,0) == 0;
    qsizetype count = 0;
    while (ok && count < bytes.size()) {
        const auto wrote = ::write(fd,bytes.constData()+count,bytes.size()-count);
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote <= 0) ok = false;
        else count += wrote;
    }
    return ::close(fd) == 0 && ok;
}

void LoginSettings::done(const QString &result) {
    working = false;
    feedback = result;
    emit changed();
}

void LoginSettings::refreshSpotlight() const {
    if (!owner()) return;
    const auto raw = config(path("appearance.ini"));
    const auto prefs = QJsonDocument::fromJson(QByteArray::fromPercentEncoding(raw.mid(raw.indexOf('=')+1))).object();
    if (prefs.value("Template").toInt() != 3 || prefs.value("Wallpaper").toBool(true)) return;
    const QFileInfo slot(path("spotlight.jpg"));
    if (!slot.isFile() || slot.isSymLink() || slot.ownerId() != getuid()) return;
    const qint64 age = slot.lastModified().secsTo(QDateTime::currentDateTime());
    if (slot.size() > 0 && age >= 0 && age < 86400) return;
    QProcess::startDetached(QCoreApplication::applicationDirPath() + "/luma-spotlight", QStringList{});
}

void LoginSettings::sync(const QVariantMap &settings) {
    // A profile can adjust colors and layout, but never expose a picture.
    if (working || !owner()) return;
    // Auto-sync must neither opt into a theme nor discard one already applied.
    auto current = settings;
    const auto raw = config(path("appearance.ini"));
    const auto appearance = QJsonDocument::fromJson(QByteArray::fromPercentEncoding(raw.mid(raw.indexOf('=')+1)));
    current.insert("Enfield",appearance.object().value("Enfield").toBool());
    const auto data = encoded(current,sharedPhoto());
    if (data == sent) return;
    if (!writeFile(path("appearance.ini"),profileBytes(data))) {
        if (feedback != "Could not sync the sign-in screen.")
            done("Could not sync the sign-in screen.");
        return;
    }
    sent = data;
    refreshSpotlight();
}

void LoginSettings::apply(const QVariantMap &settings) {
    if (working) return;
    if (!available()) return done("The Luma SDDM theme and helper must be installed first.");
    pending = settings;
    working = true;
    feedback.clear();
    emit changed();
    const auto url = settings.value("Wallpaper").toString();
    if (url.isEmpty()) return owner() ? save({}) : runHelper(true);
    auto image = std::make_shared<QByteArray>();
    const auto enfield = settings.value("Enfield");
    const bool motion = enfield.metaType().id() == QMetaType::Bool && enfield.toBool();
    pending.insert("Enfield", motion);
    auto ready = std::make_shared<bool>(!motion);
    auto *worker = QThread::create([url,image,ready,motion]{
        *image = photo(url);
        // Reuse the helper's fixed Enfield 1.0.1 assets only when intact.
        if (motion && !image->isEmpty()) {
            *ready = checkedAsset("/var/lib/luma-login/bg.mp4", 10860752,
                                  "9243c65e9d201565df02d4588614707b7d9a2be75721242c635d1863302c4a74") &&
                     checkedAsset("/var/lib/luma-login/Orbitron-VariableFont_wght.ttf", 38548,
                                  "46eefc7084fd9abffd87547c47f729b6071c7f7a8d5af281266bb09e5461c435");
        }
    });
    connect(worker,&QThread::finished,this,[this,image,ready]{
        if (image->isEmpty()) return done("Choose a local PNG, JPEG or WebP picture under 64 MB.");
        if (owner() && *ready) save(*image);
        else runHelper(true,*image);
    });
    connect(worker,&QThread::finished,worker,&QObject::deleteLater);
    worker->start();
}

void LoginSettings::save(const QByteArray &image) {
    sent.clear();
    const auto data = encoded(pending,!image.isEmpty());
    if (!owner() || !writeFile(path("background.jpg"),image) ||
        !writeFile(path("appearance.ini"),profileBytes(data)))
        return done("Could not update the sign-in screen. Apply again.");
    sent = data;
    refreshSpotlight();
    done("Saved for the next sign-in.");
}

void LoginSettings::restore() {
    if (working || !active() || !available()) return;
    working = true;
    feedback.clear();
    emit changed();
    runHelper(false);
}

void LoginSettings::runHelper(bool enable, const QByteArray &image) {
    auto *proc = new QProcess(this);
    connect(proc,&QProcess::errorOccurred,this,[this,proc](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        proc->deleteLater();
        done("Could not open administrator authorization.");
    });
    connect(proc,&QProcess::finished,this,[this,enable,proc,image](int rc,QProcess::ExitStatus status) {
        proc->deleteLater();
        if (status != QProcess::NormalExit || rc) {
            if (rc == 126) return done("Authorization cancelled.");
            if (rc == 127) return done("Administrator authorization is required.");
            const auto detail = QString::fromUtf8(proc->readAllStandardError()).trimmed().right(300);
            return done(detail.isEmpty() ? QStringLiteral("Could not update SDDM.") : detail);
        }
        if (enable) save(image);
        else {
            sent.clear();
            done("Previous sign-in theme restored for the next sign-in.");
        }
    });
    if (enable && pending.value("Enfield").toBool()) {
        proc->start("/usr/local/lib/luma-0.15.0/bin/luma-store",QStringList{"--activate-enfield"});
        return;
    }
    proc->start("/usr/bin/pkexec",{"--disable-internal-agent",helper,enable ? "activate" : "restore"});
}
