#include "Config.h"
#include "Layout.h"
#include "Plugins.h"
#include "Windows.h"
#include <QFileInfo>
#include <QEventLoop>
#include "Runtime.h"
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <memory>

namespace {
int fail(const QString &message) {
    QTextStream(stderr) << message << Qt::endl;
    return 2;
}

void json(const QVariantMap &data) {
    const auto bytes = QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact);
    fwrite(bytes.data(), 1, bytes.size(), stdout);
    fputc('\n', stdout);
    fflush(stdout);
}
} // namespace
int main(int argc, char **argv) {
    const QStringList commands{"runtime-json", "watch",         "check",         "show",    "set",
                               "plan",         "reset",         "waybar",        "windows", "window",
                               "plugins",      "enable-plugin", "disable-plugin"};
    bool headless = false;
    for (int i = 1; i < argc; ++i) {
        const auto token = QString::fromLocal8Bit(argv[i]).section('=', 0, 0);
        headless |= (token.startsWith("--") && commands.contains(token.mid(2))) || token == "--help" ||
                    token == "-h" || token == "--version";
        if (token == "--render") {
            qputenv("QT_QPA_PLATFORM", "offscreen");
            qputenv("QT_QUICK_BACKEND", "software");
        }
    }
    std::unique_ptr<QCoreApplication> app;
    if (headless)
        app = std::make_unique<QCoreApplication>(argc, argv);
    else
        app = std::make_unique<QGuiApplication>(argc, argv);
    app->setApplicationName("luma");
    app->setApplicationVersion("0.2.0");
    QCommandLineParser cli;
    cli.setApplicationDescription(
        "Luma layout engine and Studio. Window placement requires an explicit target and action.");
    cli.addHelpOption();
    cli.addVersionOption();
    cli.addOptions(
        {{{"c", "config"},
          "TOML settings file.",
          "file",
          QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/luma/config.toml"},
         {"show", "Print effective settings as JSON."},
         {"check", "Validate TOML without writing anything."},
         {"set", "Apply one key=value. Repeat for an atomic batch.", "key=value"},
         {"reset", "Replace the selected configuration with defaults."},
         {"plan", "Compute layout as JSON in logical pixels, e.g. 1920x1080.", "WxH"},
         {"runtime-json", "Print read-only compositor status. Does not read the config."},
         {"watch", "Stream newline-delimited JSON on settings or workspace changes."},
         {"waybar", "Stream Waybar custom module JSON for the active workspace."},
         {"windows", "List addressable Hyprland windows without titles."},
         {"window", "Choose an opaque window key from --windows.", "key"},
         {"action", "Apply focus, left, right, center, fill, float or tile to --window.", "action"},
         {"plugins", "List available panel widgets."},
         {"enable-plugin", "Enable a panel widget.", "id"},
         {"disable-plugin", "Disable a panel widget.", "id"},
         {"render-page", "Page for --render (studio, windows, plugins).", "page", "studio"},
         {"render", "Render a preview to an image using the offscreen platform.", "image.png"}});
    cli.process(*app);
    int modes = cli.isSet("render");
    for (const auto &command : commands)
        modes += cli.isSet(command);
    if (modes > 1 || !cli.positionalArguments().isEmpty())
        return fail("Use one action per call. See luma --help.");
    if (cli.isSet("window") != cli.isSet("action") || cli.values("window").size() > 1 ||
        cli.values("action").size() > 1)
        return fail("Specify one --window KEY and one --action ACTION.");
    const auto page = QStringList{"studio", "windows", "plugins"}.indexOf(cli.value("render-page"));
    if (page < 0 || (cli.isSet("render-page") && !cli.isSet("render")))
        return fail("Use --render-page studio|windows|plugins with --render FILE.");
    const auto file = cli.value("config");
    if (cli.isSet("runtime-json")) {
        json(Runtime::snapshot());
        return 0;
    }
    if (file.isEmpty())
        return fail("Config path is required.");
    if (cli.isSet("check")) {
        QString why;
        if (!Config::validate(file, &why))
            return fail(why);
        QTextStream(stdout) << "Valid: " << file << Qt::endl;
        return 0;
    }
    Config config(file);
    Layout layout;
    if (cli.isSet("set") || cli.isSet("reset") || cli.isSet("show") || cli.isSet("plan")) {
        if (cli.isSet("reset") && !config.reset())
            return fail(config.error());
        if (!config.error().isEmpty())
            return fail(config.error());
        if (cli.isSet("set")) {
            QVariantMap changes;
            for (const auto &kv : cli.values("set")) {
                const auto eq = kv.indexOf('=');
                const auto key = kv.left(eq);
                const auto text = kv.mid(eq + 1);
                if (eq <= 0 || changes.contains(key))
                    return fail("Expected unique key=value arguments.");
                QVariant value(text);
                if (text == "true" || text == "false")
                    value = (text == "true");
                else if (QRegularExpression("^-?[0-9]+$").match(text).hasMatch()) {
                    bool ok = false;
                    value = text.toInt(&ok);
                    if (!ok)
                        return fail("Invalid integer");
                }
                changes[key] = value;
            }
            if (!config.apply(changes))
                return fail(config.error());
        }
        if (cli.isSet("plan")) {
            auto m = QRegularExpression("^([0-9]+)x([0-9]+)$").match(cli.value("plan"));
            auto plan = layout.plan(config.values(), m.captured(1).toInt(), m.captured(2).toInt());
            if (plan.isEmpty())
                return fail("Expected WIDTHxHEIGHT from 480x320 to 32768x32768.");
            json(plan);
        } else
            json(config.values());
        return 0;
    }
    Windows windows;
    if (cli.isSet("windows") || cli.isSet("window")) {
        QEventLoop loop;
        QObject::connect(&windows, &Windows::changed, &loop, [&] {
            if (!windows.busy())
                loop.quit();
        });
        if (cli.isSet("window")) {
            if (!config.error().isEmpty())
                return fail(config.error());
            windows.run(cli.value("window"), cli.value("action"), config.values().value("gap").toInt());
        } else
            windows.refresh();
        if (windows.busy())
            loop.exec();
        if (!windows.error().isEmpty())
            return fail(windows.error());
        json({{"windows", windows.items()}, {"notice", windows.notice()}});
        return 0;
    }
    Plugins plugins(QFileInfo(file).absolutePath() + "/plugins");
    if (cli.isSet("plugins") || cli.isSet("enable-plugin") || cli.isSet("disable-plugin")) {
        for (const auto &flag : QStringList{"enable-plugin", "disable-plugin"}) {
            if (cli.isSet(flag) && !plugins.setEnabled(cli.value(flag), flag == "enable-plugin"))
                return fail(plugins.error());
        }
        json({{"plugins", plugins.items()}, {"error", plugins.error()}});
        return 0;
    }
    Runtime runtime;
    if (cli.isSet("watch") || cli.isSet("waybar")) {
        const bool bar = cli.isSet("waybar");
        auto send = [&] {
            auto data = runtime.data();
            if (bar) {
                bool live = data.value("connected").toBool();
                auto id = data.value("workspace").toInt();
                json({{"text",
                       live ? (id ? QString("WS %1").arg(id) : QString("Named")) : QString("Luma")},
                      {"class", live ? "online" : "preview"},
                      {"tooltip", live ? QString("%1 windows · %2 displays")
                                             .arg(data["windows"].toInt())
                                             .arg(data["monitors"].toInt())
                                       : data["status"].toString()}});
            } else {
                json({{"runtime", data},
                      {"values", config.values()},
                      {"error", config.error()},
                      {"plugins", plugins.renderEnabled(data, config.values())},
                      {"pluginError", plugins.error()}});
            }
        };
        QObject::connect(&runtime, &Runtime::changed, app.get(), send);
        QObject::connect(&config, &Config::changed, app.get(), send);
        if (!bar)
            QObject::connect(&plugins, &Plugins::changed, app.get(), send);
        send();
        return app->exec();
    }
    if (headless)
        return fail("Invalid arguments. See luma --help.");
    QGuiApplication::setDesktopFileName("luma");
    QGuiApplication::setApplicationDisplayName("Luma Studio");
    QGuiApplication::setWindowIcon(QIcon(":/assets/luma.svg"));
    QQuickStyle::setStyle("Basic");
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("configStore", &config);
    engine.rootContext()->setContextProperty("runtimeSource", &runtime);
    engine.rootContext()->setContextProperty("layoutEngine", &layout);
    engine.rootContext()->setContextProperty("windowController", &windows);
    engine.rootContext()->setContextProperty("pluginsStore", &plugins);
    engine.load(QUrl("qrc:/qml/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 3;
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!win)
        return 3;
    if (cli.isSet("render")) {
        win->setProperty("page", int(page));
        QTimer::singleShot(650, win, [&] {
            auto frame = win->grabWindow();
            app->exit(!frame.isNull() && frame.save(cli.value("render"), "PNG") ? 0 : 4);
        });
    }
    return app->exec();
}
