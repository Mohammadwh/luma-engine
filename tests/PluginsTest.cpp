#include "Plugins.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>

#define CHECK(expr)                                                                                     \
    do {                                                                                                \
        if (!(expr)) {                                                                                  \
            qCritical() << "Failed at" << __LINE__ << #expr;                                            \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)

namespace {
template <typename F> bool eventually(F check) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!check() && elapsed.elapsed() < 2800) {
        QCoreApplication::processEvents();
        QThread::msleep(8);
    }
    return check();
}

bool write(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QByteArray dump(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationVersion("0.2.0");
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString dir = tmp.filePath("plugins");
    const QString state = tmp.filePath("plugins-state.json");
    const QString file = dir + "/demo.json";
    Plugins host(dir);
    CHECK(host.directory() == dir);
    CHECK(host.error().isEmpty());
    CHECK(host.items().size() == 2);
    CHECK(QDir(dir).entryList(QDir::Files).isEmpty());
    CHECK(!QFileInfo::exists(state));
    const QVariantMap actual{
        {"workspace", 4}, {"windows", 3}, {"monitors", 2}, {"connected", true}, {"backend", "Hyprland"}};
    const QVariantMap prefs{{"layout", "floating"}};
    CHECK(host.renderEnabled(actual, prefs).isEmpty());
    CHECK(host.render("desk-stats", actual, prefs) == "Windows 3 · Displays 2");
    CHECK(host.render("layout-label", actual, prefs) == "floating · Hyprland");
    CHECK(host.render("missing", actual, prefs).isEmpty());
    CHECK(!host.setEnabled("missing", true));
    CHECK(!QFileInfo::exists(state));
    CHECK(host.setEnabled("layout-label", true));
    CHECK(host.error().isEmpty());
    CHECK(host.renderEnabled(actual, prefs).size() == 1);
    CHECK(Plugins(dir).renderEnabled(actual, prefs).size() == 1);

    QJsonObject valid{{"version", 1},
                      {"id", "demo"},
                      {"name", "Demo"},
                      {"description", "A local example."},
                      {"format", "{workspace} · {layout} · {version}"}};
    CHECK(write(file, dump(valid)));
    CHECK(eventually([&] { return host.items().size() == 3; }));
    CHECK(!host.items().last().toMap().value("bundled").toBool());
    CHECK(!host.items().last().toMap().value("enabled").toBool());
    CHECK(host.render("demo", actual, prefs) == "4 · floating · 0.2.0");
    CHECK(host.render("demo", {}, prefs) == "– · floating · 0.2.0");
    CHECK(host.setEnabled("demo", true));
    CHECK(host.renderEnabled(actual, prefs).size() == 2);

    Plugins second(dir);
    CHECK(second.setEnabled("desk-stats", true));
    CHECK(host.setEnabled("demo", false));
    CHECK(eventually([&] { return second.renderEnabled(actual, prefs).size() == 2; }));
    CHECK(host.renderEnabled(actual, prefs).size() == 2);
    CHECK(second.renderEnabled(actual, prefs) == host.renderEnabled(actual, prefs));
    valid["format"] = "WS {workspace}";
    CHECK(write(file, dump(valid)));
    CHECK(eventually([&] { return host.render("demo", actual, prefs) == "WS 4"; }));

    const QList<QPair<QString, QJsonValue>> invalid{
        {"id", "layout-label"},   {"version", 2},
        {"format", "{title}"},    {"format", "{windows"},
        {"format", "{windows}}"}, {"format", "<img>"},
        {"format", "two\nlines"}, {"name", 123},
        {"exec", "forbidden"},    {"description", QString(170, 'x')}};
    for (const auto &field : invalid) {
        QJsonObject bad = valid;
        bad[field.first] = field.second;
        CHECK(write(file, dump(bad)));
        host.reload();
        CHECK(host.items().size() == 2);
        CHECK(!host.error().isEmpty());
        CHECK(host.renderEnabled(actual, prefs).size() == 2);
    }
    CHECK(write(file, QByteArray(8193, ' ')));
    host.reload();
    CHECK(host.items().size() == 2 && !host.error().isEmpty());
    CHECK(write(file, "{"));
    host.reload();
    CHECK(host.items().size() == 2 && !host.error().isEmpty());
    CHECK(write(file, dump(valid)));
    CHECK(eventually([&] { return host.items().size() == 3 && host.error().isEmpty(); }));
    CHECK(QFile::remove(file));
    CHECK(eventually([&] { return host.items().size() == 2; }));

    auto shadow = valid;
    shadow["id"] = "desk-stats";
    const auto reserved = dir + "/desk-stats.json";
    CHECK(write(reserved, dump(shadow)));
    host.reload();
    CHECK(host.items().size() == 2 && !host.error().isEmpty());
    CHECK(host.render("desk-stats", actual, prefs) == "Windows 3 · Displays 2");
    CHECK(QFile::remove(reserved));
    CHECK(write(tmp.filePath("other"), dump(valid)));
    CHECK(QFile::link(tmp.filePath("other"), file));
    host.reload();
    CHECK(host.items().size() == 2 && !host.error().isEmpty());
    CHECK(QFile::remove(file));

    CHECK(write(state, "{\"version\":1,\"enabled\":[\"desk-stats\",4]}"));
    host.reload();
    CHECK(host.renderEnabled(actual, prefs).isEmpty() && !host.error().isEmpty());
    CHECK(!host.setEnabled("desk-stats", true));
    CHECK(!host.error().isEmpty());
    CHECK(QFile::remove(state));
    CHECK(eventually([&] { return host.error().isEmpty(); }));
    CHECK(host.renderEnabled(actual, prefs).isEmpty());
    CHECK(QFile::link(tmp.filePath("other"), state));
    CHECK(!host.setEnabled("desk-stats", true));
    CHECK(QFileInfo(state).isSymLink());
    return 0;
}
