#include "PortalOptions.h"
#include <QDBusMetaType>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>

namespace Chooser {
QDBusArgument &operator<<(QDBusArgument &out, const Choice &v) {
    out.beginStructure();
    out << v.id << v.label << v.items << v.initial;
    out.endStructure();
    return out;
}
const QDBusArgument &operator>>(const QDBusArgument &in, Choice &v) {
    in.beginStructure();
    in >> v.id >> v.label >> v.items >> v.initial;
    in.endStructure();
    return in;
}
void registerTypes() {
    qDBusRegisterMetaType<Rule>();
    qDBusRegisterMetaType<QList<Rule>>();
    qDBusRegisterMetaType<Filter>();
    qDBusRegisterMetaType<QList<Filter>>();
    qDBusRegisterMetaType<Pair>();
    qDBusRegisterMetaType<QList<Pair>>();
    qDBusRegisterMetaType<Choice>();
    qDBusRegisterMetaType<QList<Choice>>();
    qDBusRegisterMetaType<QList<QByteArray>>();
}

namespace {
QString localName(QByteArray bytes) {
    if (bytes.endsWith('\0')) bytes.chop(1);
    if (bytes.contains('\0')) return {};
    const auto decoded = QFile::decodeName(bytes);
    return QFile::encodeName(decoded) == bytes ? decoded : QString();
}
bool leaf(const QString &value) {
    return !value.isEmpty() && value != "." && value != ".." && !value.contains('/')
        && !value.contains(QChar::Null) && QFile::encodeName(value).size() <= 255;
}
bool folder(const QString &path) {
    if (!QDir::isAbsolutePath(path)) return false;
    const QFileInfo info(path);
    return info.isDir() && info.isReadable() && info.isExecutable();
}
QString startDirectory(QString path, const QString &appId) {
    // Telegram sometimes offers its private profile directory as the starting
    // point. Do not present logs or session data as default attachments.
    if (appId == "org.telegram.desktop") {
        const auto internal = QDir::homePath() + "/.var/app/org.telegram.desktop/data/TelegramDesktop";
        const auto clean = QDir::cleanPath(path);
        if (clean == internal || clean == internal + "/tdata" || clean.startsWith(internal + "/tdata/"))
            path.clear();
    }
    if (folder(path)) return QDir::cleanPath(path);
    const auto downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return folder(downloads) ? downloads : QDir::homePath();
}
QString label(QString value) {
    // GTK-style mnemonics in portal labels use a single underscore.
    value.replace("__", QString(QChar::Null));
    value.remove('_');
    value.replace(QChar::Null, '_');
    return value.simplified().left(120);
}
template <typename T>
bool read(const QVariantMap &options, const QString &key, T &dest) {
    if (!options.contains(key)) return true;
    const auto value = options.value(key);
    if (value.metaType() == QMetaType::fromType<T>()) {
        dest = value.value<T>();
        return true;
    }
    if (value.metaType() != QMetaType::fromType<QDBusArgument>()) return false;
    const auto arg = value.value<QDBusArgument>();
    if (arg.currentSignature() != QDBusMetaType::typeToSignature(QMetaType::fromType<T>())) return false;
    arg >> dest;
    return true;
}
bool validChoice(const Choice &choice, const QString &value) {
    if (choice.items.isEmpty()) return value == "true" || value == "false";
    for (const auto &item : choice.items)
        if (item.first == value) return true;
    return false;
}
QString uri(const QString &path) {
    return QUrl::fromLocalFile(QDir::cleanPath(path)).toString(QUrl::FullyEncoded);
}
} // namespace

bool Options::parse(Mode action, const QString &appId, const QString &title, const QVariantMap &input) {
    mode = action;
    folders = mode == Mode::SaveMany || (mode == Mode::Open && input.value("directory").toBool());
    multiple = mode == Mode::Open && input.value("multiple").toBool();
    if (!read(input, "choices", choices) || choices.size() > 128) return false;
    if (!folders && (!read(input, "filters", filters) || filters.size() > 512)) return false;
    int index = 0;
    if (!folders && input.contains("current_filter")) {
        Filter current;
        if (!read(input, "current_filter", current)) return false;
        if (filters.isEmpty()) filters.append(current);
        index = qMax(0, int(filters.indexOf(current)));
    }
    QVariantList menu, controls;
    for (const auto &[name, rules] : filters) {
        QStringList globs, mimes;
        if (rules.size() > 4096) return false;
        for (const auto &[kind, pattern] : rules) {
            if (kind > 1 || pattern.size() > 4096) return false;
            (kind == 0 ? globs : mimes).append(pattern);
        }
        menu << QVariantMap{{"name", name}, {"globs", globs}, {"mimes", mimes}};
    }
    QSet<QString> identifiers;
    for (auto &choice : choices) {
        if (choice.id.isEmpty() || identifiers.contains(choice.id) || choice.items.size() > 512)
            return false;
        identifiers.insert(choice.id);
        QVariantList items;
        for (const auto &[id, text] : choice.items)
            items << QVariantMap{{"id", id}, {"label", label(text)}};
        if (!validChoice(choice, choice.initial))
            choice.initial = choice.items.isEmpty() ? QStringLiteral("false") : choice.items.first().first;
        controls << QVariantMap{{"id", choice.id}, {"label", label(choice.label)},
                                {"items", items}, {"initial", choice.initial}};
    }
    auto path = localName(input.value("current_folder").toByteArray());
    QString name;
    if (mode == Mode::Save) {
        const auto file = localName(input.value("current_file").toByteArray());
        if (QDir::isAbsolutePath(file)) {
            const QFileInfo proposed(file);
            path = proposed.absolutePath();
            name = proposed.fileName();
        }
        const auto hint = input.value("current_name").toString();
        if (leaf(hint)) name = hint;
        if (!leaf(name)) name.clear();
    } else if (mode == Mode::SaveMany) {
        QList<QByteArray> files;
        if (!read(input, "files", files) || files.isEmpty() || files.size() > 4096) return false;
        for (const auto &file : files) {
            const auto component = localName(file);
            if (!leaf(component)) return false;
            names.append(component);
        }
    }
    const QString fallback = folders ? "Select folder" : mode == Mode::Save ? "Save" : "Open";
    const auto button = label(input.value("accept_label").toString());
    ui = {{"appId", appId}, {"title", title.trimmed().isEmpty() ? fallback : title.simplified().left(240)},
          {"acceptLabel", button.isEmpty() ? fallback : button}, {"multiple", multiple},
          {"foldersOnly", folders}, {"save", mode == Mode::Save}, {"saveMany", mode == Mode::SaveMany},
          {"currentFolder", QUrl::fromLocalFile(startDirectory(path, appId))}, {"currentName", name},
          {"filters", menu}, {"filterIndex", index}, {"choices", controls},
          {"showReadOnly", mode == Mode::Open}, {"fileCount", int(names.size())}};
    return true;
}

std::optional<QVariantMap> Options::result(const QList<QUrl> &selected, int index,
                                            const QVariantMap &values, bool readOnly) const {
    if (selected.isEmpty() || (!multiple && selected.size() != 1)) return {};
    QStringList uris;
    bool writable = !readOnly;
    for (const auto &url : selected) {
        const auto path = url.toLocalFile();
        if (!url.isLocalFile() || !url.host().isEmpty() || url.hasQuery() || url.hasFragment()
            || !QDir::isAbsolutePath(path) || path.contains(QChar::Null)) return {};
        if (QDir::cleanPath(path) != path && QDir::cleanPath(path) + "/" != path) return {};
        const QFileInfo info(path);
        if (folders && !folder(path)) return {};
        if (mode == Mode::SaveMany) {
            if (!info.isWritable()) return {};
            QDir dest(path);
            QSet<QString> used;
            QHash<QString, int> next;
            for (const auto &name : names) {
                const auto dot = name.lastIndexOf('.');
                const auto stem = dot > 0 ? name.left(dot) : name;
                const auto suffix = dot > 0 ? name.mid(dot) : QString();
                QString candidate = name;
                int &serial = next[name];
                while (used.contains(candidate) || dest.exists(candidate) ||
                       QFileInfo(dest, candidate).isSymLink()) {
                    if (++serial > 10000) return {};
                    candidate = stem + " (" + QString::number(serial) + ")" + suffix;
                }
                if (!leaf(candidate)) return {};
                used.insert(candidate);
                uris << uri(dest.filePath(candidate));
            }
        } else {
            if (mode == Mode::Open) {
                if (!folders && (!info.isFile() || !info.isReadable())) return {};
                writable &= info.isWritable();
            } else if (!leaf(info.fileName()) || info.isSymLink()
                       || !QFileInfo(info.absolutePath()).isWritable()
                       || (info.exists() && (!info.isFile() || !info.isWritable()))) {
                return {};
            }
            uris << uri(path);
        }
    }
    QVariantMap results{{"uris", uris}};
    if (mode == Mode::Open) results.insert("writable", writable);
    if (!filters.isEmpty()) {
        if (index < 0 || index >= filters.size()) return {};
        results.insert("current_filter", QVariant::fromValue(filters.at(index)));
    }
    if (!choices.isEmpty()) {
        QList<Pair> answers;
        for (const auto &choice : choices) {
            const auto selectedValue = values.value(choice.id, choice.initial).toString();
            if (!validChoice(choice, selectedValue)) return {};
            answers.append({choice.id, selectedValue});
        }
        results.insert("choices", QVariant::fromValue(answers));
    }
    return results;
}
}
