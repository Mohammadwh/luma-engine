#include "WidgetFeeds.h"
#include <QTest>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <algorithm>

class WidgetFeedsTest final : public QObject {
    Q_OBJECT
private slots:
    void optIn() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto old = qgetenv("XDG_CONFIG_HOME");
        auto restore = qScopeGuard([&]{
            if (old.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME",old);
        });
        qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());
        WidgetFeeds settings, desk;
        QVERIFY(desk.permissions.fileName().startsWith(dir.path() + "/"));
        QVERIFY(!settings.allowed("weather","Berlin"));
        desk.refresh("weather","Berlin");
        desk.refresh("news","Arch Linux");
        QVERIFY(desk.cache.isEmpty());
        QVERIFY(!settings.approve("news","https://example.com",true));
        QVERIFY(!settings.approve("weather","https://example.com",true));
        QVERIFY(!settings.approve("shell","Berlin",true));
        QVERIFY(!settings.approve("github","user/path",true));
        QVERIFY(settings.approve("github","test-user",true));
        QVERIFY(desk.allowed("github","test-user"));
        QVERIFY(settings.approve("weather","Berlin",true));
        QVERIFY(desk.allowed("weather","Berlin"));
        QVERIFY(!desk.allowed("weather","Tehran"));
        QVERIFY(settings.approve("news","ISNA Persian",true));
        QVERIFY(desk.allowed("news","ISNA Persian"));
        QVERIFY(settings.approve("news","Arch Linux",true));
        QVERIFY(desk.allowed("news","Arch Linux"));
        QVERIFY(settings.approve("news","Arch Linux",false));
        QVERIFY(!desk.allowed("news","Arch Linux"));
        QVERIFY(desk.allowed("news","ISNA Persian"));
        QVERIFY(settings.approve("weather","Berlin",false));
        QVERIFY(!desk.allowed("weather","Berlin"));
    }

    void live() {
        if (qgetenv("LUMA_TEST_FEEDS") != "1") return;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto old = qgetenv("XDG_CONFIG_HOME");
        auto restore = qScopeGuard([&]{
            if (old.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME",old);
        });
        qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());
        WidgetFeeds desk;
        QVERIFY(desk.permissions.fileName().startsWith(dir.path() + "/"));
        for (const auto &source : QStringList{"Tehran", "ISNA Persian", "Arch Linux"}) {
            const QString kind = source == "Tehran" ? "weather" : "news";
            QVERIFY(desk.approve(kind,source,true));
            desk.refresh(kind,source);
        }
        QTRY_VERIFY_WITH_TIMEOUT(std::all_of(desk.cache.cbegin(),desk.cache.cend(),
            [](const auto &entry){ return entry.job == 0; }),35000);
        const auto weather = desk.snapshot("weather","Tehran");
        const auto isna = desk.snapshot("news","ISNA Persian");
        const auto arch = desk.snapshot("news","Arch Linux");
        qInfo() << "Weather available" << weather.contains("temperature")
                << "ISNA" << isna.value("titles").toStringList().size()
                << "Arch" << arch.value("titles").toStringList().size();
        QVERIFY(weather.contains("temperature"));
        QVERIFY(!isna.value("titles").toStringList().isEmpty());
        QVERIFY(!arch.value("titles").toStringList().isEmpty());
    }

    void weather() {
        QString name;
        QVERIFY(WidgetFeeds::weatherUrl("{}", &name).isEmpty());
        QVERIFY(WidgetFeeds::weatherUrl(R"({"results":[{"latitude":92,"longitude":3}]})", &name).isEmpty());
        auto url = WidgetFeeds::weatherUrl(
            R"({"results":[{"name":"Tehran","country_code":"IR","latitude":35.7,"longitude":51.3}]})",&name);
        QCOMPARE(name,QString("Tehran, IR"));
        QCOMPARE(url.host(),QString("api.open-meteo.com"));
        QCOMPARE(url.scheme(),QString("https"));
        QCOMPARE(QUrlQuery(url).queryItemValue("latitude"),QString("35.7000"));
        const auto report = WidgetFeeds::forecast(
            R"({"current":{"temperature_2m":-1.6,"weather_code":71}})",name);
        QCOMPARE(report.value("temperature").toInt(),-2);
        QCOMPARE(report.value("condition").toString(),QString("Snow"));
        QVERIFY(WidgetFeeds::forecast("{}",name).contains("message"));
    }

    void news() {
        const auto titles = WidgetFeeds::headlines(
            "<rss><channel><title>Channel</title><item><title>A &amp; B</title></item>"
            "<item><title><![CDATA[خبر]]></title></item></channel></rss>");
        QCOMPARE(titles,QStringList({"A & B","خبر"}));
        QVERIFY(WidgetFeeds::headlines("<!DOCTYPE rss><rss><item><title>ignored</title></item></rss>").isEmpty());
        QVERIFY(WidgetFeeds::headlines("broken").isEmpty());
    }
};
QTEST_GUILESS_MAIN(WidgetFeedsTest)
#include "WidgetFeedsTest.moc"
