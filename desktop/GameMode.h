#pragma once
#include <QVariantMap>

// Only derive temporary effects. The saved appearance and user's power
// profile must outlive a game, a monitor unplug and even a shell restart.
namespace GameMode {
inline bool active(const QVariantMap &prefs, bool fullscreen) {
    const int mode = prefs.value("gameMode", 0).toInt();
    return mode == 2 || (mode == 1 && fullscreen);
}
inline QVariantMap effective(QVariantMap prefs, bool enabled) {
    if (enabled) {
        prefs["liquidGlass"] = false;
        prefs["barFinish"] = 0;
        prefs["animations"] = false;
        prefs["cursorMode"] = 0;
        prefs["altMotion"] = 0;
    }
    return prefs;
}
}
