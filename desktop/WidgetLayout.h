#pragma once

#include <QVariant>
#include "NativeCatalog.h"
#include <QDir>
#include <QStringList>
#include <algorithm>
#include <cmath>

// Only accept fields consumed by the built-in WidgetFace components. Local
// profiles, imported templates and the live layout use this same contract.
namespace LumaWidgets {
inline QString label(const QVariant &value, int limit) {
    auto text = value.toString().simplified().left(limit);
    if (!text.isEmpty() && text.back().isHighSurrogate()) text.chop(1);
    return text;
}

inline QVariantList normalize(const QVariant &value) {
    static const QStringList kinds{"clock", "calendar", "spectrum", "system", "media", "text", "analog",
        "weather","image","converter","battery","events","todo","timer","shape","date",
        "editorial","uptime","news","japanese","world","user","controls","screen","day","captures","goodnight","waveform","eq_bars","eq_split","eq_dots","eq_segments","eq_wave","eq_ribbon","eq_curtain","eq_line","eq_frame","eq_radial","eq_orb","eq_spiral","eq_aura"};
    QVariantList clean;
    for (const auto &entry : value.toList()) {
        const auto map = entry.toMap();
        const auto keyName = map.value("kind").toString();
        const auto kind = widgetBase(keyName);
        if (!kinds.contains(keyName) && !nativeFaces().contains(keyName)) continue;
        const auto number = [&](const char *key, double fallback, double low, double high) {
            bool ok;
            const auto val = map.value(key).toDouble(&ok);
            return ok && std::isfinite(val) ? std::clamp(val, low, high) : fallback;
        };
        auto color = map.value("color").toString().toLower();
        if (color.size() != 7 || !color.startsWith('#') ||
            !std::all_of(color.cbegin() + 1,color.cend(), [](QChar c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            })) color.clear();
        int limit = 0;
        if (kind=="text" || kind=="editorial" || kind=="japanese") limit = 120;
        if (kind=="world" || kind=="weather" || kind=="news") limit = 100;
        if (kind=="user" || kind=="github") limit = 64;
        if (keyName.startsWith("ryoku_iiEasyeffectsPreset")) limit = 120;
        const auto text = label(map.value("text"),limit);
        QVariantMap widget{{"kind",keyName}, {"style",int(number("style",0,0,2))},
                           {"x",number("x",.95,0,1)}, {"y",number("y",.06,0,1)},
                           {"scale",int(number("scale",100,65,170))},
                           {"color",color}, {"text",text}};
        if (map.value("design").toString() == "nothing")
            widget.insert("design",QStringLiteral("nothing"));
        if (kind == "spectrum" && map.value("design").toString() == "mirrored")
            widget.insert("design",QStringLiteral("mirrored"));
        static const QMap<QString,int> variants{{"image",2},{"converter",2},{"shape",5},
            {"date",1},{"editorial",2},{"japanese",2},{"day",1}};
        if (variants.contains(kind)) widget.insert("variant",int(number("variant",0,0,variants[kind])));
        if (map.contains("city") && (keyName=="ryoku_iiPhotoWeather2x1" || keyName=="ryoku_iiPhotoMinimalTemp2x1"))
            widget["city"] = label(map.value("city"),100);
        if (kind=="image" || kind=="converter") {
            const auto path = map.value("picture").toString();
            if (path.size() < 4096 && path.startsWith('/') && !path.contains(QChar::Null))
                widget.insert("picture",QDir::cleanPath(path));
        }
        constexpr qint64 latest = 253402300799999LL;
        if (kind=="todo" || kind=="events" || kind=="calendar") {
            const bool tasks = kind=="todo";
            const QString key = tasks ? "tasks" : "events";
            QVariantList rows;
            for (const auto &raw : map.value(key).toList()) {
                const auto data = raw.toMap();
                const auto title = label(data.value("title"),100);
                if (title.isEmpty()) continue;
                QVariantMap row{{"title",title}};
                if (tasks) row["done"] = data.value("done").toBool();
                else {
                    const auto time = data.value("at").toLongLong();
                    if (time < 1 || time > latest) continue;
                    row["at"] = time;
                }
                rows << row;
                if (rows.size()==12) break;
            }
            widget.insert(key,rows);
        }
        if (kind=="timer") {
            const int duration = int(number("duration",1500,1,86400));
            widget.insert("duration",duration);
            widget.insert("seconds",int(number("seconds",duration,0,86400)));
            widget.insert("until",qint64(number("until",0,0,latest)));
        }
        clean << widget;
        if (clean.size() == 16) break;
    }
    return clean;
}
// Keep private content and file paths local. A shared theme only transfers
// layout and styling for widgets with private or network-dependent state.
inline QVariantList portable(const QVariantList &entries) {
    QVariantList result;
    for (const auto &value : entries) {
        auto row = value.toMap();
        const auto kind = widgetBase(row.value("kind").toString());
        row.remove("picture");
        row.remove("city");
        if (kind=="todo") row["tasks"]=QVariantList{};
        if (kind=="events" || kind=="calendar") row["events"]=QVariantList{};
        if (kind=="weather" || kind=="news" || kind=="user" || kind=="github") row["text"]=QString();
        if (kind=="timer") { row["until"]=0; row["seconds"]=row.value("duration"); }
        result << row;
    }
    return result;
}
} // namespace LumaWidgets
