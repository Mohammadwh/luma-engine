#pragma once
#include <QRegularExpression>
#include <QStringList>
#include <QVariantMap>

// The profile contains only the built-in name, size and optional tint.
// Fastfetch itself owns the glyphs and doesn't need any external files.
namespace FetchArt {
inline const QStringList names = {"arch","cachyos","nixos","debian","ubuntu","fedora",
                                  "manjaro","gentoo","linuxmint","opensuse","endeavouros","freebsd"};
inline bool valid(const QString &name, const QString &tint = {}) {
    static const QRegularExpression hex(R"(\A#[a-fA-F0-9]{6}\z)");
    return names.contains(name) && (tint.isEmpty() || hex.match(tint).hasMatch());
}

inline QVariantMap options(const QVariantMap &logo) {
    const auto type = logo.value("type").toString();
    const auto name = logo.value("source").toString().toLower();
    if ((type != "builtin" && type != "small") || !valid(name)) return {};
    const auto tint = logo.value("color").toMap().value("1").toString();
    return {{"builtin",name},{"small",type == "small"},{"tint",valid(name,tint) ? tint : QString()}};
}

inline QVariantMap logo(const QString &name, bool small, const QString &tint) {
    if (!valid(name,tint)) return {};
    QVariantMap result{{"type",small ? "small" : "builtin"},{"source",name}};
    if (!tint.isEmpty()) {
        QVariantMap colors;
        for (int i = 1; i <= 9; ++i) colors[QString::number(i)] = tint;
        result["color"] = colors;
    }
    return result;
}
}
