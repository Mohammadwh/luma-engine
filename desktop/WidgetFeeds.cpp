#include "WidgetFeeds.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <cmath>

namespace {
const QHash<QString,QString> news{
    {"ISNA Persian", "https://www.isna.ir/rss"},
    {"Arch Linux", "https://archlinux.org/feeds/news/"}
};
constexpr int limit = 512 * 1024;
QVariantMap failure(const QString &message) { return {{"message",message}}; }

QString condition(int code) {
    if (code == 0) return "Clear";
    if (code == 1) return "Mostly clear";
    if (code == 2) return "Partly cloudy";
    if (code == 3) return "Overcast";
    if (code == 45 || code == 48) return "Fog";
    if (code >= 51 && code <= 57) return "Drizzle";
    if (code >= 61 && code <= 67) return "Rain";
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "Snow";
    if (code >= 80 && code <= 82) return "Showers";
    if (code >= 95 && code <= 99) return "Thunderstorms";
    return "Current temperature";
}
}

WidgetFeeds::WidgetFeeds(QObject *parent)
    : QObject(parent),
      permissions(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                  + "/luma/widget-feeds.ini",QSettings::IniFormat) {}

QString WidgetFeeds::token(const QString &kind, const QString &source) {
    if (kind == "github") {
        static const QRegularExpression account("^[a-zA-Z0-9][a-zA-Z0-9-]{0,38}$");
        if (!account.match(source).hasMatch()) return {};
    } else if (kind == "news") {
        if (!news.contains(source)) return {};
    } else if (kind == "weather") {
        if (source.size() < 2 || source.size() > 100 || source != source.simplified()
            || source.contains('/') || source.contains(':')) return {};
    } else return {};
    return kind + "/" + QString::fromLatin1(
        QCryptographicHash::hash(source.toUtf8(),QCryptographicHash::Sha256).toHex());
}

bool WidgetFeeds::allowed(const QString &kind, const QString &source) {
    const auto key = token(kind,source);
    if (key.isEmpty()) return false;
    permissions.sync();
    return permissions.status() == QSettings::NoError && permissions.value(key,false).toBool();
}

bool WidgetFeeds::approve(const QString &kind, const QString &source, bool enable) {
    const auto key = token(kind,source);
    if (key.isEmpty()) return false;
    if (enable) permissions.setValue(key,true);
    else permissions.remove(key);
    permissions.sync();
    cache.remove(key);
    ++version;
    emit changed();
    return permissions.status() == QSettings::NoError;
}

QVariantMap WidgetFeeds::snapshot(const QString &kind, const QString &source) const {
    return cache.value(token(kind,source)).data;
}

QUrl WidgetFeeds::weatherUrl(const QByteArray &geo, QString *name) {
    const auto results = QJsonDocument::fromJson(geo).object()["results"].toArray();
    if (results.isEmpty()) return {};
    const auto place = results.at(0).toObject();
    const double lat = place["latitude"].toDouble(999);
    const double lon = place["longitude"].toDouble(999);
    if (std::abs(lat)>90 || std::abs(lon)>180) return {};
    *name = place["name"].toString().simplified().left(65);
    const auto country = place["country_code"].toString().left(2);
    if (!country.isEmpty()) *name += ", " + country;
    QUrl endpoint("https://api.open-meteo.com/v1/forecast");
    QUrlQuery query;
    query.addQueryItem("latitude",QString::number(lat,'f',4));
    query.addQueryItem("longitude",QString::number(lon,'f',4));
    query.addQueryItem("current","temperature_2m,weather_code");
    query.addQueryItem("hourly","temperature_2m");
    query.addQueryItem("daily","temperature_2m_max");
    query.addQueryItem("timezone","auto");
    query.addQueryItem("forecast_days","4");
    endpoint.setQuery(query);
    return endpoint;
}

QVariantMap WidgetFeeds::forecast(const QByteArray &data, const QString &place) {
    const auto root=QJsonDocument::fromJson(data).object();
    const auto current = root["current"].toObject();
    const auto temp = current["temperature_2m"].toDouble(999);
    if (!std::isfinite(temp) || temp < -100 || temp > 80) return failure("Weather unavailable");
    auto series = [&](QString key, QString field, int start) {
        const auto part=root[key].toObject();
        const auto times=part["time"].toArray(), values=part[field].toArray();
        QStringList result;
        for (int i=start; i<start+4 && i<times.size() && i<values.size(); ++i) {
            if (!values[i].isDouble()) continue;
            const auto time=times[i].toString();
            const auto label=key=="daily" ? QDate::fromString(time,Qt::ISODate).toString("ddd") : time.mid(11,5);
            result << label + "  " + QString::number(qRound(values[i].toDouble())) + "°";
        }
        return result;
    };
    return {{"hours",series("hourly","temperature_2m",current["time"].toString().mid(11,2).toInt()+1)},
            {"days",series("daily","temperature_2m_max",0)},{"place",place},{"temperature",qRound(temp)},
            {"condition",condition(current["weather_code"].toInt(-1))}};
}

QStringList WidgetFeeds::headlines(const QByteArray &data) {
    QXmlStreamReader xml(data);
    QStringList titles;
    bool item = false;
    while (!xml.atEnd() && titles.size() < 12) {
        xml.readNext();
        if (xml.isDTD() || xml.isEntityReference()) return {};
        if (xml.isEndElement() && xml.name() == u"item") item = false;
        if (!xml.isStartElement()) continue;
        if (xml.name() == u"item") item = true;
        else if (item && xml.name() == u"title") {
            const auto title = xml.readElementText().simplified().left(220);
            if (!title.isEmpty() && !titles.contains(title)) titles.append(title);
        }
    }
    return xml.hasError() ? QStringList{} : titles;
}

void WidgetFeeds::finish(const QString &key, const QVariantMap &data) {
    auto &entry = cache[key];
    entry.data = data;
    entry.job = 0;
    entry.next = QDateTime::currentSecsSinceEpoch() + (data.contains("message") ? 180 : 1200);
    ++version;
    emit changed();
}

void WidgetFeeds::load(const QString &key, quint64 job, const QUrl &url,
                       std::function<void(const QByteArray &)> handle) {
    QNetworkRequest request(url);
    request.setTransferTimeout(12000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setHeader(QNetworkRequest::UserAgentHeader,"LumaDesktop/1");
    auto *reply = network.get(request);
    reply->setReadBufferSize(limit+1);
    connect(reply,&QNetworkReply::readyRead,reply,[reply] {
        if (reply->bytesAvailable() > limit) reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,key,job,reply,handle] {
        reply->deleteLater();
        if (cache.value(key).job != job) return;
        permissions.sync();
        if (permissions.status() != QSettings::NoError || !permissions.value(key,false).toBool()) {
            cache.remove(key);
            ++version;
            emit changed();
            return;
        }
        if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > limit ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
            return finish(key,failure("Unavailable · retrying shortly"));
        handle(reply->readAll());
    });
}

void WidgetFeeds::refresh(const QString &kind, const QString &source) {
    const auto key = token(kind,source);
    if (key.isEmpty()) return;
    if (!allowed(kind,source)) {
        if (cache.remove(key)) { ++version; emit changed(); }
        return;
    }
    auto &entry = cache[key];
    if (entry.job || entry.next > QDateTime::currentSecsSinceEpoch()) return;
    const auto job = entry.job = ++sequence;
    if (entry.data.isEmpty()) entry.data = failure("Updating…");
    if (kind == "github") {
        load(key,job,QUrl("https://api.github.com/users/"+source+"/events/public?per_page=50"),
             [this,key](const QByteArray &data) {
            const auto events=QJsonDocument::fromJson(data);
            if (!events.isArray()) return finish(key,failure("Activity unavailable"));
            QVariantList days;
            for (int i=0;i<28;++i) days << 0;
            const auto today=QDate::currentDate();
            for (const auto &value : events.array()) {
                const auto date=QDateTime::fromString(value.toObject()["created_at"].toString(),Qt::ISODate).toLocalTime().date();
                const auto index=date.daysTo(today);
                if (date.isValid() && index>=0 && index<28) days[27-index]=days[27-index].toInt()+1;
            }
            finish(key,{{"activity",days}});
        });
    } else if (kind == "news") {
        load(key,job,QUrl(news.value(source)),[this,key](const QByteArray &data) {
            const auto titles = headlines(data);
            if (titles.isEmpty()) return finish(key,failure("Headlines unavailable"));
            finish(key,{{"titles",titles}});
        });
    } else {
        const auto url = QUrl::fromEncoded("https://geocoding-api.open-meteo.com/v1/search?count=1&name="
                                          + QUrl::toPercentEncoding(source));
        load(key,job,url,[this,key,job](const QByteArray &geo) {
            QString place;
            const auto endpoint = weatherUrl(geo,&place);
            if (endpoint.isEmpty()) return finish(key,failure("Check the city name"));
            load(key,job,endpoint,[this,key,place](const QByteArray &data) {
                finish(key,forecast(data,place));
            });
        });
    }
    ++version;
    emit changed();
}
