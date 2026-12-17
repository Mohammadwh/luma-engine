#include "Plugins.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>

namespace {
constexpr int maxBytes = 8192;
constexpr int maxUserFiles = 32;
constexpr int maxStateEntries = 128;
const QRegularExpression token(R"(\{(workspace|windows|monitors|layout|version|backend)\})");

bool validId(const QString &id) {
    static const QRegularExpression pattern(R"(\A[a-z][a-z0-9-]{0,47}\z)");
    return pattern.match(id).hasMatch();
}

bool validText(const QString &text, int limit) {
    static const QRegularExpression invalid(
        R"([<>\x00-\x1f\x7f-\x9f\x{2028}-\x{202e}\x{2066}-\x{2069}])");
    return !text.isEmpty() && text.size() <= limit && text == text.trimmed() &&
           !invalid.match(text).hasMatch();
}

QJsonObject load(const QString &path, QString &why) {
    const QFileInfo info(path);
    QFile file(path);
    if (info.isSymLink() || !info.isFile() || !file.open(QIODevice::ReadOnly)) {
        why = "Expected a readable regular file";
        return {};
    }
    const auto bytes = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > maxBytes) {
        why = "Read failed or file exceeds 8 KiB";
        return {};
    }
    QJsonParseError err;
    const auto doc = QJsonDocument::fromJson(bytes, &err);
    if (!doc.isObject() || doc.object().value("version").toInt() != 1) {
        why = err.error == QJsonParseError::NoError
                  ? "Expected an object with version 1"
                  : QString("JSON at byte %1: %2").arg(err.offset).arg(err.errorString());
        return {};
    }
    return doc.object();
}

QVariantMap manifest(const QString &path, QString &why) {
    const auto doc = load(path, why);
    if (doc.isEmpty())
        return {};
    const auto id = doc.value("id").toString();
    if (!validId(id) || QFileInfo(path).fileName() != id + ".json") {
        why = "Use a lowercase ID matching the filename";
        return {};
    }
    const auto format = doc.value("format").toString();
    if (doc.size() != 5 || !validText(doc.value("name").toString(), 48) ||
        !validText(doc.value("description").toString(), 160) || !validText(format, 80)) {
        why = "Expected only version, id, name, description and format with valid plain text";
        return {};
    }
    QString literals = format;
    literals.remove(token);
    if (literals.contains('{') || literals.contains('}')) {
        why = "Unknown or incomplete template field";
        return {};
    }
    return doc.toVariantMap();
}

bool readState(const QString &path, QStringList &enabled, QString &why) {
    if (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink())
        return true;
    const auto doc = load(path, why);
    if (doc.isEmpty())
        return false;
    if (doc.size() != 2 || !doc.value("enabled").isArray()) {
        why = "Expected version and enabled array";
        return false;
    }
    const auto entries = doc.value("enabled").toArray();
    for (const auto &entry : entries) {
        const auto id = entry.toString();
        if (!validId(id) || enabled.contains(id) || enabled.size() >= maxStateEntries) {
            why = "Invalid, repeated or excessive widget IDs";
            return false;
        }
        enabled.append(id);
    }
    return true;
}

QString expand(const QString &format, const QVariantMap &runtime, const QVariantMap &values) {
    auto fields = token.globalMatch(format);
    QString output;
    qsizetype from = 0;
    while (fields.hasNext()) {
        const auto field = fields.next();
        output += format.mid(from, field.capturedStart() - from);
        const auto key = field.captured(1);
        if (key == "layout")
            output += values.value(key).toString();
        else if (key == "version")
            output += QCoreApplication::applicationVersion();
        else if (key == "backend")
            output += runtime.value(key, "Preview").toString();
        else if (!runtime.value("connected").toBool() || !runtime.contains(key) ||
                 (key == "workspace" && runtime.value(key).toInt() <= 0))
            output += QStringLiteral("–");
        else
            output += QString::number(runtime.value(key).toInt());
        from = field.capturedEnd();
    }
    return output + format.mid(from);
}
} // namespace

Plugins::Plugins(const QString &directory, QObject *parent)
    : QObject(parent), m_directory(QFileInfo(directory).absoluteFilePath()),
      m_statePath(QFileInfo(m_directory).absolutePath() + "/plugins-state.json") {
    m_debounce.setInterval(130);
    m_debounce.setSingleShot(true);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Plugins::reload);
    if (!QFileInfo::exists(m_directory) && !QFileInfo(m_directory).isSymLink())
        QDir().mkpath(m_directory);
    reload();
}

void Plugins::publish(const QVariantList &items, const QString &error) {
    if (items != m_items || m_error != error) {
        m_items = items;
        m_error = error;
        emit changed();
    }
}

void Plugins::reload() {
    m_debounce.stop();
    // Editors use rename(2). Reattach file watches as well as watching the parent.
    if (!m_watch.files().isEmpty())
        m_watch.removePaths(m_watch.files());
    if (!m_watch.directories().isEmpty())
        m_watch.removePaths(m_watch.directories());
    QStringList paths, errors, enabled, ids;
    const auto parentDir = QFileInfo(m_directory).absolutePath();
    if (QDir(parentDir).exists())
        paths << parentDir;
    const QFileInfo state(m_statePath);
    if (state.isFile() && !state.isSymLink())
        paths << m_statePath;
    QString problem;
    if (!readState(m_statePath, enabled, problem)) {
        enabled.clear();
        errors << "plugins-state.json: " + problem;
    }
    QVariantList items;
    for (bool bundled : {true, false}) {
        const QDir source(bundled ? QStringLiteral(":/plugins") : m_directory);
        if (!bundled) {
            if (!source.exists() || !source.isReadable() || QFileInfo(m_directory).isSymLink()) {
                errors << "The plug-in directory must be a readable local directory";
                continue;
            }
            paths << m_directory;
        }
        const auto files = source.entryInfoList({"*.json"}, QDir::Files | QDir::System, QDir::Name);
        int count = 0;
        for (const auto &info : files) {
            if (!bundled && ++count > maxUserFiles) {
                errors << "Only the first 32 local manifests can be loaded";
                break;
            }
            if (!bundled && !info.isSymLink() && info.isFile())
                paths << info.absoluteFilePath();
            QString why;
            auto item = manifest(info.filePath(), why);
            const auto id = item.value("id").toString();
            if (item.isEmpty() || ids.contains(id)) {
                errors << info.fileName() + ": " + (item.isEmpty() ? why : "Bundled ID is reserved");
                continue;
            }
            ids << id;
            item["bundled"] = bundled;
            item["enabled"] = enabled.contains(id);
            items << item;
        }
    }
    if (!paths.isEmpty() && !m_watch.addPaths(paths).isEmpty())
        errors << "Could not watch all plug-in files";
    publish(items, errors.join('\n'));
}

bool Plugins::setEnabled(const QString &id, bool enabled) {
    bool found = false;
    for (const auto &item : m_items)
        if (item.toMap().value("id").toString() == id)
            found = true;
    auto fail = [this](const QString &why) {
        publish(m_items, why);
        return false;
    };
    if (!found)
        return fail("Unknown plug-in ID");
    QLockFile lock(m_statePath + ".lock");
    if (!lock.tryLock(250))
        return fail("Cannot lock plug-in state");
    QStringList ids;
    QString why;
    if (!readState(m_statePath, ids, why))
        return fail("plugins-state.json: " + why);
    if (ids.contains(id) != enabled) {
        if (enabled && ids.size() >= maxStateEntries)
            return fail("Too many saved IDs");
        if (enabled)
            ids.append(id);
        else
            ids.removeAll(id);
        ids.sort();
        const QJsonObject state{{"version", 1}, {"enabled", QJsonArray::fromStringList(ids)}};
        const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Indented);
        QSaveFile file(m_statePath);
        file.setDirectWriteFallback(false);
        if (bytes.size() > maxBytes || !file.open(QIODevice::WriteOnly) ||
            file.write(bytes) != bytes.size() || !file.commit())
            return fail("Could not save plug-in state");
    }
    lock.unlock();
    reload();
    return true;
}

QString Plugins::render(const QString &id, const QVariantMap &runtime, const QVariantMap &values) const {
    for (const auto &value : m_items) {
        const auto item = value.toMap();
        if (item.value("id").toString() == id)
            return expand(item.value("format").toString(), runtime, values);
    }
    return {};
}

QVariantList Plugins::renderEnabled(const QVariantMap &runtime, const QVariantMap &values) const {
    QVariantList out;
    for (const auto &value : m_items) {
        const auto item = value.toMap();
        if (item.value("enabled").toBool())
            out << QVariantMap{{"id", item.value("id")},
                               {"name", item.value("name")},
                               {"text", expand(item.value("format").toString(), runtime, values)}};
    }
    return out;
}
