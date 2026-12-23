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
    readonly property color track: Theme.options.filesDriveTrack || Qt.tint(Theme.panel, Qt.alpha(Theme.panelText,.16))
    // Keep Files tied to the window palette. Taskbar appearance is independent.
    // An override on the menu surface must not invert the toolbar's contrast.
    readonly property color surface: Theme.panelLight === Theme.light ? Theme.panel : Theme.base
    readonly property color canvas: Theme.light && !Theme.options.baseColor ? Qt.lighter(Theme.base,1.06) : Theme.base
    readonly property color chrome: Qt.alpha(surface, Theme.liquid ? .17 : .62)
    readonly property color toolbar: Qt.alpha(surface, Theme.liquid ? .10 : .38)
    readonly property color field: Theme.light ? Qt.alpha(surface, .94) : Qt.alpha(Theme.text,.06)
    readonly property color preview: Theme.options.filesPreviewColor || Theme.panel
    readonly property bool previewLight: Theme.isLight(preview)
    readonly property color previewText: Theme.inkFor(preview)
    readonly property color previewMuted: Qt.alpha(previewText, Theme.contrast ? 1 : .77)
    readonly property color previewLine: Qt.alpha(previewText, Theme.contrast ? .55 : .16)
    readonly property color focus: Theme.contrast ? Theme.text : Theme.tint

    function fill(selected, hovered, sidebar = false) {
        if (!(sidebar ? navigation : items))
            return selected ? Theme.selection : hovered ? Theme.hover : "transparent";
        if (!selected) return hovered ? Theme.hover : "transparent";
        const source = sidebar ? nav : selection;
        const color = Qt.hsla(Math.max(0, source.hslHue), source.hslSaturation,
                              Math.max(.28, Math.min(.49, source.hslLightness)), 1);
        // Use a pale highlight behind dark labels, even for saturated custom accents.
        if (Theme.light)
            return Qt.tint(Theme.base, Qt.alpha(color, (hovered ? .22 : .14) + (Theme.contrast ? .05 : 0)));
        const fill = Qt.tint(surface, Qt.alpha(color, (hovered ? .82 : .66) + (Theme.contrast ? .15 : 0)));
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
        return ratio >= .90 ? (Theme.options.filesDriveLowColor || (Theme.light ? "#b31533" : "#fa7380")) : drive;
    }
}
