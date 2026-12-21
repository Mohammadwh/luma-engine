#pragma once

#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QSharedPointer>

// Read-only virtual directory. An extracted scene uses loose files, while
// package lookups are confined to the indexed payload, with no disk fallback.
class SceneArchive {
public:
    bool open(const QString &path);
    bool contains(const QString &relative) const;
    QByteArray read(const QString &relative, qint64 maxBytes = 128LL * 1024 * 1024) const;
    QString error() const { return problem; }

private:
    struct Entry { qint64 offset, size; };
    QHash<QString, Entry> index;
    QSharedPointer<QFile> package;
    QString directory;
    QString problem;
};
