#include "LoginSettings.h"
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <unistd.h>

class LoginSettingsTest : public QObject {
    Q_OBJECT
private slots:
    void dataOnly() {
        QVariantMap values{{"Accent","#2C509B"},{"Surface","red\n[Theme]"},{"Layout",68},
            {"Dimming",-9},{"ShowPower",false},{"Session","private"},{"Wallpaper","file:///secret"}};
        const auto bytes = LoginSettings::encoded(values,true);
        QVERIFY(bytes.size() < 8192);
        QVERIFY(!bytes.contains("private") && !bytes.contains("secret"));
        const auto out = QJsonDocument::fromJson(bytes).object();
        QCOMPARE(out.size(),11);
        QCOMPARE(out.value("Accent").toString(),QString("#2c509b"));
        QCOMPARE(out.value("Surface").toString(),QString("#172533"));
        QCOMPARE(out.value("Layout").toInt(),2);
        QCOMPARE(out.value("Dimming").toInt(),0);
        QVERIFY(out.value("Wallpaper").toBool());
        QVERIFY(!out.value("ShowPower").toBool());
    }
    void packagedTemplates() {
        auto encode = [](QVariant id, bool custom = false) {
            return QJsonDocument::fromJson(LoginSettings::encoded({{"Template",id}},custom)).object();
        };
        for (int id : {1, 2, 3}) {
            QCOMPARE(encode(id).value("Template").toInt(),id);
            QVERIFY(!encode(id,true).contains("Template"));
        }
        for (const auto &bad : QVariantList{0,-1,4,true,1.5,QStringLiteral("file:///tmp/test.qml")})
            QVERIFY(!encode(bad).contains("Template"));
    }

    void templateMotion() {
        for (int id : {1,2}) {
            const auto payload = [&](bool on, bool custom) {
                return QJsonDocument::fromJson(LoginSettings::encoded({{"Template",id},{"Animated",on}},custom)).object();
            };
            QVERIFY(payload(true,false).value("Animated").toBool());
            QVERIFY(!payload(false,false).value("Animated").toBool(true));
            QVERIFY(!payload(true,true).contains("Animated"));
        }
    }

    void enfieldOptIn() {
        const auto profile = [](const QVariant &value, bool withPicture) {
            return QJsonDocument::fromJson(LoginSettings::encoded({{"Enfield", value}}, withPicture)).object();
        };
        QVERIFY(profile(true, true).value("Enfield").toBool());
        QVERIFY(!profile(false, true).contains("Enfield"));
        QVERIFY(!profile(true, false).contains("Enfield"));
        QVERIFY(!profile(QStringLiteral("true"), true).contains("Enfield"));
    }
    void image() {
        QTemporaryDir dir;
        const auto file = dir.filePath("input.png");
        QImage source(96,60,QImage::Format_RGB32);
        source.fill(Qt::blue);
        source.setText("Private","not_for_display");
        QVERIFY(source.save(file));
        const auto photo = LoginSettings::photo(QUrl::fromLocalFile(file).toString());
        QCOMPARE(QImage::fromData(photo,"JPEG").size(),source.size());
        QVERIFY(!photo.contains("not_for_display"));
        QVERIFY(LoginSettings::photo("https://example.invalid/sample").isEmpty());
        QVERIFY(LoginSettings::photo("file://server/image").isEmpty());
        QVERIFY(LoginSettings::photo("file:///dev/zero").isEmpty());
    }
    void fixedFiles() {
        QTemporaryDir dir;
        const auto name = dir.filePath("appearance.json");
        QVERIFY(!LoginSettings::writeFile(name,"data"));
        QFile file(name);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QVERIFY(LoginSettings::writeFile(name,"hello"));
        const auto alias = dir.filePath("symlink");
        QVERIFY(QFile::link(name,alias));
        QVERIFY(!LoginSettings::writeFile(alias,"ignored"));
        const auto hard = dir.filePath("hardlink");
        QCOMPARE(::link(QFile::encodeName(name).constData(),QFile::encodeName(hard).constData()),0);
        QVERIFY(!LoginSettings::writeFile(name,"bad"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(),QByteArray("hello"));
    }
};

QTEST_GUILESS_MAIN(LoginSettingsTest)
#include "LoginSettingsTest.moc"
