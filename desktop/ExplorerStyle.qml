pragma Singleton
import QtQuick

// File lists and portal pickers share states, contrast and custom accents.
QtObject {
    readonly property bool items: Theme.options.filesItemStyle ?? true
    readonly property bool navigation: Theme.options.filesNavStyle ?? true
    readonly property bool progress: Theme.options.filesDriveStyle ?? true
    readonly property real radius: Theme.options.filesSelectionRadius ?? 6
    readonly property color selection: Theme.options.filesSelectionColor || Theme.accent
    readonly property color nav: Theme.options.filesNavColor || selection
    readonly property color drive: Theme.options.filesDriveColor || Theme.tint
    readonly property color track: Theme.options.filesDriveTrack || Qt.tint(Theme.panel, "#28ffffff")
    readonly property color preview: Theme.surface(Theme.options.filesPreviewColor || Theme.panel)
    readonly property color focus: Theme.contrast ? Theme.text : Theme.tint

    function fill(selected, hovered, sidebar = false) {
        if (!(sidebar ? navigation : items))
            return selected ? Theme.selection : hovered ? Theme.hover : "transparent";
        if (!selected) return hovered ? Theme.hover : "transparent";
        const source = sidebar ? nav : selection;
        const color = Qt.hsla(Math.max(0, source.hslHue), source.hslSaturation,
                              Math.max(.28, Math.min(.49, source.hslLightness)), 1);
        const fill = Qt.tint(Theme.panel, Qt.alpha(color, (hovered ? .82 : .66) + (Theme.contrast ? .15 : 0)));
        // Keep light labels readable even with a bright yellow or lime accent.
        const brightness = Math.sqrt(.2126 * fill.r ** 2 + .7152 * fill.g ** 2 + .0722 * fill.b ** 2);
        const limit = Theme.contrast ? .32 : .39;
        return brightness > limit ? Qt.darker(fill, brightness / limit) : fill;
    }
    function outline(selected, focused, sidebar = false) {
        if (focused) return focus;
        return selected && (sidebar ? navigation : items)
            ? Qt.alpha(Theme.text, Theme.contrast ? .65 : .14) : "transparent";
    }
    function driveFill(ratio) {
        if (!progress) return Theme.tint;
        return ratio >= .90 ? (Theme.options.filesDriveLowColor || "#fa7380") : drive;
    }
}
