#if __has_include(<toml++/toml.hpp>)
#include <toml++/toml.hpp>
#else
#include <toml++/toml.h>
#endif

#include "Config.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <cmath>

namespace {
constexpr int maxSize = 64 * 1024;
const QVariantMap defaults{{"layout", "floating"}, {"gap", 12},          {"radius", 14},
                           {"accent", "#276EF1"},  {"animations", true}, {"duration", 220},
                           {"panel", true},        {"dock", true},       {"widget", "workspaces"}};

// The schema is shared by the external TOML reader and QML/CLI edits. Keep
// JSON/QML integral numbers usable, but never coerce "false" or 1 to a bool.
bool merge(QVariantMap &out, const QVariantMap &patch, QString &why) {
    static const QRegularExpression rgb(R"(\A#[0-9a-fA-F]{6}\z)");
    for (auto it = patch.cbegin(); it != patch.cend(); ++it) {
        const auto &key = it.key();
        const auto &v = it.value();
        const int type = v.typeId();
        if (!defaults.contains(key)) {
            why = QString("Unknown option '%1'").arg(key);
            return false;
        }
        switch (defaults.value(key).typeId()) {
        case QMetaType::Bool:
            if (type != QMetaType::Bool) {
                why = key + " must be true or false";
                return false;
            }
            break;
        case QMetaType::Int: {
            const int limit = key == "gap" ? 32 : key == "radius" ? 28 : 600;
            const bool number = type == QMetaType::Int || type == QMetaType::UInt ||
                                type == QMetaType::LongLong || type == QMetaType::ULongLong ||
                                type == QMetaType::Double || type == QMetaType::Float;
            const double n = number ? v.toDouble() : -1;
            if (!(n >= 0 && n <= limit && std::trunc(n) == n)) {
                why = QString("%1 must be an integer from 0 to %2").arg(key).arg(limit);
                return false;
            }
            out[key] = static_cast<int>(n);
            continue;
        }
        default: {
            const QString text = type == QMetaType::QString ? v.toString() : QString();
            if (key == "accent" && !rgb.match(text).hasMatch()) {
                why = "accent must be #RRGGBB";
                return false;
            }
            if (key == "layout" && text != "classic" && text != "floating" && text != "tiling") {
                why = "layout must be classic, floating or tiling";
                return false;
            }
            if (key == "widget" && text != "clock" && text != "workspaces" && text != "system") {
                why = "widget must be clock, workspaces or system";
                return false;
            }
            break;
        }
        }
        out[key] = v;
    }
    return true;
}

bool decode(const QByteArray &bytes, QVariantMap &out, QString &why) {
    QVariantMap fields;
    try {
        const auto root = toml::parse(std::string_view(bytes.constData(), size_t(bytes.size())));
        const auto version = root["version"].as_integer();
        if (!version || version->get() != 1) {
            why = "Expected version = 1";
            return false;
        }
        for (const auto &[name, value] : root) {
            const auto key = QString::fromStdString(std::string(name.str()));
            if (key == "version")
                continue;
            if (const auto s = value.as_string())
                fields[key] = QString::fromStdString(s->get());
            else if (const auto b = value.as_boolean())
                fields[key] = b->get();
            else if (const auto n = value.as_integer())
                fields[key] = static_cast<qlonglong>(n->get());
            else {
                why = QString("Invalid TOML type for '%1'").arg(key);
                return false;
            }
        }
    } catch (const toml::parse_error &e) {
        why = QString("TOML line %1, column %2: %3")
                  .arg(e.source().begin.line)
                  .arg(e.source().begin.column)
                  .arg(QString::fromUtf8(e.what()));
        return false;
    }

    QVariantMap candidate;
    if (!merge(candidate, fields, why))
        return false;
    // A partially saved file is not a request to revert the missing fields.
    for (auto it = defaults.cbegin(); it != defaults.cend(); ++it) {
        if (!candidate.contains(it.key())) {
            why = QString("Missing option '%1'").arg(it.key());
            return false;
        }
    }
    out = candidate;
    return true;
}

// Only validated enums/colors can enter quoted fields in the v1 format.
QByteArray encode(const QVariantMap &values) {
    QByteArray result = "version = 1\n";
    for (const auto key :
         {"layout", "gap", "radius", "accent", "animations", "duration", "panel", "dock", "widget"}) {
        const auto v = values.value(key);
        result += key;
        result += " = ";
        if (v.typeId() == QMetaType::QString)
            result += '"' + v.toString().toUtf8() + '"';
        else
            result += v.toString().toUtf8();
        result += '\n';
    }
    return result;
}

bool readBytes(const QString &path, QByteArray &bytes, QString &why) {
    const QFileInfo info(path);
    QFile file(path);
    if (info.isSymLink() || !info.isFile()) {
        why = "Expected a regular file at " + path;
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        why = file.errorString();
        return false;
    }
    bytes = file.read(maxSize + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > maxSize) {
        why = bytes.size() > maxSize ? QString("Config exceeds 64 KiB") : file.errorString();
        return false;
    }
    return true;
}

bool saveBytes(const QString &path, const QByteArray &bytes, QString &why) {
    const QFileInfo info(path);
    if (info.isSymLink() || (info.exists() && !info.isFile())) {
        why = "Refusing to replace non-regular file " + path;
        return false;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        why = file.errorString();
        return false;
    }
    return true;
}
} // namespace

Config::Config(const QString &path, QObject *parent)
    : QObject(parent), m_path(QFileInfo(path).absoluteFilePath()), m_values(defaults) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(100);
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this] { m_timer.start(); });
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_timer.start(); });
    connect(&m_timer, &QTimer::timeout, this, [this] {
        // Editors and QSaveFile frequently replace the inode. Reattach even
        // when only the inode changed. Ignore our own writes and lock files.
        rewatch();
        QByteArray bytes;
        QString why;
        if (!readBytes(m_path, bytes, why) || bytes != m_seen)
            reload();
    });

    const QFileInfo info(m_path);
    QString why;
    if (!info.exists() && !info.isSymLink()) {
        if (!QDir().mkpath(info.absolutePath()) || !saveBytes(m_path, encode(defaults), why)) {
            rewatch();
            publish(defaults, why.isEmpty() ? "Cannot create config directory" : why);
            return;
        }
    } else {
        QByteArray saved;
        if (readBytes(m_path + ".last-good", saved, why))
            decode(saved, m_values, why);
    }
    reload();
}

bool Config::validate(const QString &path, QString *why) {
    QByteArray bytes;
    QString problem;
    QVariantMap ignored;
    const bool valid = readBytes(path, bytes, problem) && decode(bytes, ignored, problem);
    if (why)
        *why = problem;
    return valid;
}

void Config::rewatch() {
    const QFileInfo file(m_path);
    const auto dir = file.absolutePath();
    if (!m_watch.directories().contains(dir) && QDir(dir).exists())
        m_watch.addPath(dir);
    if (!m_watch.files().contains(m_path) && !file.isSymLink() && file.isFile())
        m_watch.addPath(m_path);
}

bool Config::publish(const QVariantMap &values, const QString &error) {
    if (m_values != values || m_error != error) {
        m_values = values;
        m_error = error;
        emit changed();
    }
    return error.isEmpty();
}

bool Config::accept(const QVariantMap &values, const QByteArray &source) {
    m_seen = source;
    const QString backup = m_path + ".last-good";
    QByteArray old;
    QString why;
    if ((!readBytes(backup, old, why) || old != source) && !saveBytes(backup, source, why))
        return publish(values, "Valid configuration, but backup failed: " + why);
    return publish(values, {});
}

bool Config::reload() {
    rewatch();
    QByteArray bytes;
    QVariantMap candidate;
    QString why;
    if (!readBytes(m_path, bytes, why) || !decode(bytes, candidate, why)) {
        m_seen = bytes;
        return publish(m_values, why);
    }
    return accept(candidate, bytes);
}

bool Config::apply(const QVariantMap &patch) { return update(patch, false); }

bool Config::reset() { return update({}, true); }

bool Config::update(const QVariantMap &patch, bool reset) {
    // Serialize Luma writers and merge into the latest disk version. Never
    // overwrite a malformed external edit implicitly, even during debounce.
    QLockFile lock(m_path + ".lock");
    if (!lock.tryLock(200))
        return publish(m_values, "Cannot lock configuration");
    QByteArray bytes;
    QString why;
    QVariantMap candidate = defaults;
    if (!reset && (!readBytes(m_path, bytes, why) || !decode(bytes, candidate, why)))
        return publish(m_values, why);
    const auto previous = candidate;
    if (!merge(candidate, patch, why))
        return publish(m_values, why);
    if (reset || candidate != previous) {
        bytes = encode(candidate);
        if (!saveBytes(m_path, bytes, why))
            return publish(m_values, why);
    }
    lock.unlock();
    rewatch();
    return accept(candidate, bytes);
}
