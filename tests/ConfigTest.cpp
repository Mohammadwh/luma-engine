#include "Config.h"
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>

#define CHECK(condition)                                                                                \
    do {                                                                                                \
        if (!(condition)) {                                                                             \
            qCritical() << "Failed at" << __FILE__ << __LINE__ << #condition;                           \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)

static QByteArray contents(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

static bool replace(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

template <typename F> static bool eventually(F condition, int ms = 2500) {
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < ms) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    return condition();
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString file = dir.filePath("luma/config.toml");
    const QString backup = file + ".last-good";
    QString why;
    CHECK(!Config::validate(file, &why));
    CHECK(!why.isEmpty() && !QFile::exists(file));

    Config config(file);
    CHECK(config.path() == file && config.error().isEmpty());
    const auto initial = config.values();
    CHECK(initial.size() == 9 && initial.value("layout") == "floating");
    const auto original = contents(file);
    CHECK(original.startsWith("version = 1\n"));
    CHECK(Config::validate(file, &why) && why.isEmpty());
    CHECK(contents(backup) == original);

    // Every invalid patch must leave memory AND both files unchanged.
    const QList<QVariantMap> invalid{{{"layout", "freeform"}},
                                     {{"gap", 33}},
                                     {{"gap", -1}},
                                     {{"duration", 601}},
                                     {{"radius", 29}},
                                     {{"accent", "#00ffaa\n"}},
                                     {{"animations", "true"}},
                                     {{"widget", "shell"}},
                                     {{"panel", 1}},
                                     {{"unknown", "bad"}},
                                     {{"layout", "classic"}, {"radius", 4.5}}};
    for (const auto &patch : invalid) {
        CHECK(!config.apply(patch) && !config.error().isEmpty());
        CHECK(config.values() == initial);
        CHECK(contents(file) == original && contents(backup) == original);
    }

    CHECK(config.apply({{"layout", "classic"},
                        {"gap", 0.0},
                        {"radius", 28},
                        {"duration", 600},
                        {"accent", "#1a66DD"},
                        {"panel", false},
                        {"animations", false},
                        {"dock", false},
                        {"widget", "clock"}}));
    CHECK(config.error().isEmpty() && config.values().value("gap").toInt() == 0);
    CHECK(contents(backup) == contents(file) && Config::validate(file));
    CHECK(config.reset() && config.values() == initial && contents(file) == original);

    const QString scratch = dir.filePath("check.toml");
    const QList<QByteArray> malformed{"layout = [",
                                      original + "junk = 4\n",
                                      original + "dock = true\n",
                                      QByteArray(original).replace("version = 1", "version = 2"),
                                      QByteArray(original).replace("gap = 12", "gap = 12.0"),
                                      QByteArray(original).replace("panel = true", "panel = 1"),
                                      QByteArray(original).replace("dock = true", ""),
                                      QByteArray(65537, ' ')};
    for (const auto &sample : malformed) {
        CHECK(replace(scratch, sample));
        CHECK(!Config::validate(scratch, &why) && !why.isEmpty());
        CHECK(contents(scratch) == sample);
    }
    CHECK(!QFile::exists(scratch + ".last-good"));

    int changes = 0;
    QObject::connect(&config, &Config::changed, &app, [&changes] { ++changes; });
    const auto tiled = QByteArray(original).replace("floating", "tiling");
    CHECK(replace(file, tiled));
    CHECK(eventually([&] { return config.values().value("layout") == "tiling"; }));
    CHECK(changes == 1 && contents(backup) == tiled);
    const auto stable = config.values();
    const QByteArray broken = "layout = \n";
    CHECK(replace(file, broken));
    CHECK(eventually([&] { return !config.error().isEmpty(); }));
    CHECK(changes == 2 && config.values() == stable && contents(backup) == tiled);
    CHECK(!config.apply({{"radius", 5}}) && contents(file) == broken);
    {
        Config restarted(file);
        CHECK(restarted.values() == stable && !restarted.error().isEmpty());
        CHECK(contents(file) == broken && contents(backup) == tiled);
    }
    CHECK(replace(file, original));
    CHECK(eventually([&] { return config.values() == initial && config.error().isEmpty(); }));
    CHECK(changes == 3 && !eventually([&] { return changes > 3; }, 250));

    // An edit immediately before a GUI write is merged, never lost.
    CHECK(replace(file, tiled));
    CHECK(config.apply({{"widget", "system"}}));
    CHECK(config.values().value("layout") == "tiling");
    CHECK(config.values().value("widget") == "system");
    CHECK(config.reset() && config.values() == initial);
    CHECK(replace(file, broken));
    CHECK(!config.reload());
    CHECK(config.reset() && config.error().isEmpty() && contents(file) == original);

    const QString link = dir.filePath("link.toml");
    CHECK(QFile::link(file, link));
    Config linked(link);
    CHECK(!linked.error().isEmpty() && !linked.reset() && !Config::validate(link));
    CHECK(contents(file) == original);

    qInfo() << "Config: validation, atomic updates, recovery, live reload and symlinks passed";
    return 0;
}
