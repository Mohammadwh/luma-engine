#include "ArchiveIO.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <archive.h>
#include <archive_entry.h>
#include <memory>

namespace {
constexpr auto proceed = [](qint64, qint64) { return true; };

bool save(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size();
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

// Include hidden staging files, dangling links and other partial outputs.
QStringList contents(const QString &path) {
    return QDir(path).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                                QDir::Name);
}

struct Member {
    QByteArray name;
    QByteArray data;
    QByteArray link = {};
};

// Fixtures intentionally bypass the application's writer, including for entries
// that cannot be created as ordinary files under a single source directory.
void writeZip(const QString &path, const QList<Member> &members, bool encrypted = false) {
    std::unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(), archive_write_free);
    auto *out = writer.get();
    QVERIFY(out);
    QCOMPARE(archive_write_set_format_zip(out), ARCHIVE_OK);
    if (encrypted) {
        if (archive_write_set_format_option(out, "zip", "encryption", "zipcrypt") != ARCHIVE_OK)
            QSKIP("This libarchive build cannot create encrypted ZIP fixtures");
        QCOMPARE(archive_write_set_passphrase(out, "correct-key"), ARCHIVE_OK);
    }
    QCOMPARE(archive_write_open_filename(out, QFile::encodeName(path).constData()), ARCHIVE_OK);
    for (const auto &member : members) {
        std::unique_ptr<archive_entry, decltype(&archive_entry_free)> item(archive_entry_new(),
                                                                         archive_entry_free);
        QVERIFY(item);
        archive_entry_set_pathname(item.get(), member.name.constData());
        archive_entry_set_filetype(item.get(), member.link.isEmpty() ? AE_IFREG : AE_IFLNK);
        archive_entry_set_perm(item.get(), 0644);
        archive_entry_set_size(item.get(), member.data.size());
        if (!member.link.isEmpty())
            archive_entry_set_symlink(item.get(), member.link.constData());
        QCOMPARE(archive_write_header(out, item.get()), ARCHIVE_OK);
        if (!member.data.isEmpty())
            QCOMPARE(archive_write_data(out, member.data.constData(), member.data.size()), member.data.size());
        QCOMPARE(archive_write_finish_entry(out), ARCHIVE_OK);
    }
    QCOMPARE(archive_write_close(out), ARCHIVE_OK);
}
} // namespace

class ArchiveIOTest : public QObject {
    Q_OBJECT

  private slots:
    void recursiveZipRoundTrip() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QDir dir(tmp.path());
        QVERIFY(dir.mkpath("پروژه/متن‌ها/خالی"));
        QVERIFY(dir.mkpath("پروژه/.hidden"));
        const auto note = QStringLiteral("پروژه/متن‌ها/گزارش نهایی.txt");
        const auto text = QStringLiteral("سلام، دنیا!\n").toUtf8();
        const QByteArray binary("abc\0\xff", 5);
        QVERIFY(save(dir.filePath(note), text));
        QVERIFY(save(dir.filePath("پروژه/.hidden/.config"), "hidden"));
        QVERIFY(save(dir.filePath("photo.bin"), binary));
        const auto requested = dir.filePath("آرشیو.zip");
        QVERIFY(save(requested, "keep"));
        const auto zip = ArchiveIO::compress({dir.filePath("پروژه"), dir.filePath("photo.bin")},
                                             requested, proceed);
        QVERIFY2(zip.error.isEmpty(), qPrintable(zip.error));
        QCOMPARE(zip.paths.size(), 1);
        const auto source = zip.paths.first();
        QVERIFY(source != requested);
        QCOMPARE(readFile(requested), "keep");
        QVERIFY(readFile(source).startsWith("PK\x03\x04"));

        const auto existing = dir.filePath("extracted");
        QVERIFY(dir.mkdir("extracted"));
        QVERIFY(save(existing + "/keep", "original"));
        const auto result = ArchiveIO::extract(source, existing, false, {}, proceed);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.paths.size(), 1);
        QDir output(result.paths.first());
        QVERIFY(output.absolutePath() != existing);
        QCOMPARE(QFileInfo(output.path()).absolutePath(), dir.absolutePath());
        QCOMPARE(contents(existing), QStringList{"keep"});
        QCOMPARE(readFile(existing + "/keep"), "original");
        QCOMPARE(contents(output.path()), QStringList({"photo.bin", "پروژه"}));
        QCOMPARE(readFile(output.filePath(note)), text);
        QCOMPARE(readFile(output.filePath("photo.bin")), binary);
        QCOMPARE(readFile(output.filePath("پروژه/.hidden/.config")), "hidden");
        QVERIFY(QFileInfo(output.filePath("پروژه/متن‌ها/خالی")).isDir());
        QVERIFY(contents(output.filePath("پروژه/متن‌ها/خالی")).isEmpty());
    }

    void extractHerePreservesExistingFilesAndFolders() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto zip = tmp.filePath("files.zip");
        writeZip(zip, {{"note.txt", "new"}, {"docs/item", "inside"}});
        const QDir output(tmp.filePath("out"));
        QVERIFY(output.mkpath("docs"));
        QVERIFY(save(output.filePath("note.txt"), "old"));
        QVERIFY(save(output.filePath("docs/item"), "old item"));
        const auto result = ArchiveIO::extract(zip, output.path(), true, {}, proceed);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.paths.size(), 2);
        QCOMPARE(contents(output.path()).size(), 4);
        QCOMPARE(readFile(output.filePath("note.txt")), "old");
        QCOMPARE(readFile(output.filePath("docs/item")), "old item");
        int files = 0;
        for (const auto &path : result.paths) {
            QCOMPARE(QFileInfo(path).absolutePath(), output.absolutePath());
            if (QFileInfo(path).isDir()) {
                QCOMPARE(readFile(path + "/item"), "inside");
            } else {
                ++files;
                QCOMPARE(readFile(path), "new");
            }
        }
        QCOMPARE(files, 1);
    }

    void compressionRejectsSelfInclusionAndLinks() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QVERIFY(root.mkpath("folder"));
        QVERIFY(save(root.filePath("original"), "unchanged"));
        const auto folder = root.filePath("folder");
        const auto nested = ArchiveIO::compress({folder}, root.filePath("folder/archive.zip"), proceed);
        QVERIFY(!nested.error.isEmpty());
        QVERIFY(nested.paths.isEmpty());
        QVERIFY(contents(folder).isEmpty());

        const auto link = root.filePath("folder/link");
        QVERIFY(QFile::link(root.filePath("original"), link));
        const auto before = contents(tmp.path());
        const auto linked = ArchiveIO::compress({folder}, root.filePath("archive.zip"), proceed);
        QVERIFY(!linked.error.isEmpty());
        QVERIFY(linked.paths.isEmpty());
        QCOMPARE(contents(tmp.path()), before);
        QVERIFY(QFileInfo(link).isSymLink());
        QCOMPARE(readFile(root.filePath("original")), "unchanged");
    }

    void rejectedArchive_data() {
        QTest::addColumn<QByteArray>("kind");
        for (const QByteArray kind : {"parent", "backslash", "absolute", "symlink", "duplicate", "corrupt"})
            QTest::newRow(kind.constData()) << kind;
    }

    void rejectedArchive() {
        QFETCH(QByteArray, kind);
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QVERIFY(root.mkpath("out"));
        QVERIFY(root.mkpath("outside"));
        const auto zip = root.filePath("bad.zip");
        const auto escaped = QFile::encodeName(root.filePath("outside/escape"));
        QList<Member> members{{"first.txt", "must not appear"}};
        if (kind == "corrupt") {
            QVERIFY(save(zip, QByteArray::fromHex("504b030414000000")));
        } else {
            if (kind == "parent")
                members.append(Member{"../outside/escape", "bad"});
            else if (kind == "backslash")
                members.append(Member{"..\\outside\\escape", "bad"});
            else if (kind == "absolute")
                members.append(Member{escaped, "bad"});
            else if (kind == "duplicate")
                members.append(Member{"first.txt", "duplicate"});
            else {
                members.append(Member{"link", {}, QFile::encodeName(root.filePath("outside"))});
                members.append(Member{"link/escape", "bad"});
            }
            writeZip(zip, members);
        }
        const auto before = contents(root.path());
        for (const bool here : {true, false}) {
            const auto result = ArchiveIO::extract(zip, root.filePath(here ? "out" : "new"), here, {}, proceed);
            QVERIFY(!result.error.isEmpty());
            QVERIFY(!result.passwordRequired && !result.cancelled);
            QVERIFY(result.paths.isEmpty());
            QCOMPARE(contents(root.path()), before);
            QVERIFY(contents(root.filePath("outside")).isEmpty());
            QVERIFY(contents(root.filePath("out")).isEmpty());
        }
    }

    void encryptedZip() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto zip = tmp.filePath("private.zip");
        const auto output = tmp.filePath("out");
        writeZip(zip, {{"private.txt", "secret content"}}, true);
        if (QTest::currentTestFailed() || !QFileInfo::exists(zip)) // Fixture skipped before open.
            return;
        for (const auto &password : QStringList{"", "wrong-key"}) {
            const auto result = ArchiveIO::extract(zip, output, false, password, proceed);
            QVERIFY2(result.passwordRequired, qPrintable(result.error));
            QVERIFY(result.paths.isEmpty());
            QCOMPARE(contents(tmp.path()), QStringList{"private.zip"});
        }
        const auto result = ArchiveIO::extract(zip, output, false, "correct-key", proceed);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QVERIFY(!result.passwordRequired);
        QCOMPARE(readFile(output + "/private.txt"), "secret content");
    }

    void cancellationRollsBack() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto input = tmp.filePath("large.bin");
        const auto zip = tmp.filePath("cancel.zip");
        const QByteArray bytes(2 * 1024 * 1024, 'x');
        QVERIFY(save(input, bytes));
        const auto stopAfterWork = [](qint64 done, qint64) { return done == 0; };
        const auto cancelled = ArchiveIO::compress({input}, zip, stopAfterWork);
        QVERIFY2(cancelled.cancelled, qPrintable(cancelled.error));
        QVERIFY(cancelled.paths.isEmpty());
        QCOMPARE(contents(tmp.path()), QStringList{"large.bin"});
        QCOMPARE(readFile(input), bytes);
        writeZip(zip, {{"first.txt", "first"}, {"large.bin", bytes}});
        QVERIFY(QDir(tmp.path()).mkdir("out"));
        const auto before = contents(tmp.path());
        for (const bool here : {true, false}) {
            const auto result = ArchiveIO::extract(zip, tmp.filePath(here ? "out" : "new"), here, {},
                                                   stopAfterWork);
            QVERIFY2(result.cancelled, qPrintable(result.error));
            QVERIFY(result.paths.isEmpty());
            QCOMPARE(contents(tmp.path()), before);
            QVERIFY(contents(tmp.filePath("out")).isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(ArchiveIOTest)
#include "ArchiveIOTest.moc"
