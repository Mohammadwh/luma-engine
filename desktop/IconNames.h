#pragma once
#include <QStringList>

// Only known Luma names are accepted when importing custom artwork.
inline const QStringList &lumaIconNames() {
    static const QStringList keys = {
        "access", "airplane", "apps", "archive", "arrow-down", "arrow-down-up", "arrow-left",
        "arrow-right", "arrow-up", "battery", "bell", "bluetooth", "browser",
        "camera", "check", "chevron-down", "chevron-left", "chevron-right", "chevron-up",
        "clipboard", "clock", "code", "console", "copy", "cube", "displays", "download",
        "edit", "ellipsis", "ethernet", "extract", "file", "folder",
        "font", "gamepad", "gear", "globe", "grid", "hard-drive",
        "headphones", "home", "image", "keyboard", "languages", "link", "list",
        "lock", "logout", "mail", "mic", "mic-off", "minus",
        "mixer", "monitor", "moon", "mouse", "music", "photos",
        "personalization", "planet", "plus", "plus-circle", "power", "refresh-cw", "rename",
        "restart", "restore", "saver", "scissors", "search", "settings",
        "speaker", "square", "sun", "terminal", "trash", "user",
        "video-camera", "volume-0", "volume-1", "volume-2", "volume-3", "volume-x",
        "wallpaper", "wifi", "wifi-low", "wifi-mid", "wifi-off", "x",
    };
    return keys;
}
