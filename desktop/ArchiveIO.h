#pragma once
#include <QStringList>
#include <functional>

// Worker-side I/O only. Paths are absolute and progress runs off the GUI thread.
namespace ArchiveIO {
using Progress = std::function<bool(qint64 completed, qint64 total)>;
struct Result {
    QString error; // Empty on success.
    QStringList paths; // Published top-level outputs.
    bool passwordRequired = false;
    bool cancelled = false;
};

// With here=true, extract into an existing directory. Otherwise destination
// names a new folder (uniquify on collision). No overwrite in either mode.
Result extract(const QString &source, const QString &destination, bool here,
               const QString &password, const Progress &progress);
// Produce a ZIP file. Uniquify destination on collision.
Result compress(const QStringList &sources, const QString &destination, const Progress &progress);
}
