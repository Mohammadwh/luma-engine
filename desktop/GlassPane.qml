pragma ComponentBehavior: Bound
import QtQuick

// The compositor supplies the live backdrop. Send only a local tint and
// highlights for real surfaces. Miniatures can still simulate a wallpaper.
Image {
    id: glass
    property bool forced: false
    property bool previewBackdrop: false
    property bool rim: true
    property color surface: Theme.panel
    property real corner: parent?.radius || 0
    property real strength: (Theme.options.glassStrength ?? 65) / 100
    property real frost: (Theme.options.glassFrost ?? 48) / 100
    property real rimStrength: (Theme.options.glassRim ?? 68) / 100
    readonly property real amount: Math.max(0, Math.min(1, strength))
    anchors.fill: parent
    visible: Theme.liquid || forced
    asynchronous: true
    smooth: true
    opacity: Theme.contrast ? 1 : .86 + .085 * frost - .06 * amount
    function hex(value: color): string { return value.toString().slice(-6) }
    function wallpaper() {
        return Qt.btoa(encodeURIComponent(Theme.wallpaperUrl.toString())).replace(/\+/g,"-").replace(/\//g,"_");
    }
    function percent(x) { return Math.round(100*x) }
    function placement() {
        const win = glass.Window.window;
        const sw = Math.max(1, Screen.width), sh = Math.max(1, Screen.height);
        // Layer surfaces have known anchors. A regular Wayland client has no
        // access to its global origin, so use a centred crop for its material.
        const ww = win?.width || width, wh = win?.height || height;
        const rail = Math.min(ww, wh) <= 90;
        const vertical = rail && ww < wh;
        const dx = rail ? (Theme.barEdge === 3 ? sw - ww : 0) : (sw-ww)/2;
        const dy = rail ? (Theme.barEdge === 0 ? sh - wh : 0) : (sh-wh)/2;
        const centre = mapToItem(null, width/2, height/2);
        return [Math.round(1000*(dx+centre.x)/sw), Math.round(1000*(dy+centre.y)/sh),
                Math.round(1000*width/(vertical ? sh : sw)), Math.round(1000*height/(vertical ? sw : sh)),
                vertical ? 1 : 0];
    }
    // Retain the last frame during a drag. Regenerate once the geometry or
    // material settles, instead of allocating a new texture on every frame.
    readonly property string request: !visible || width < 2 || height < 2 ? "" :
        "image://lumaglass/frost/" + [
            hex(surface), hex(Theme.accent), Math.round(corner), previewBackdrop ? Theme.options.wallpaperMode || 0 : 1,
            hex(previewBackdrop ? Theme.options.desktopColor || Theme.base : surface), hex(Theme.options.gradientColor || Theme.accent),
            Theme.options.gradientDirection || 0, Theme.options.dim || 0, Theme.options.wallpaperFit || 0,
            !previewBackdrop || Theme.options.wallpaperMode ? "-" : wallpaper(),
            Math.round(width), Math.round(height), percent(amount), percent(frost), rim ? percent(rimStrength) : 0
        ].concat(previewBackdrop ? placement() : [500, 500, 1000, 1000, 0]).join("/")
    property bool ready: false
    Timer { id: refresh; interval: 65; onTriggered: glass.source = glass.request }
    onRequestChanged: {
        if (!ready) return;
        if (!request || !source.toString()) {
            refresh.stop();
            source = request;
        } else {
            refresh.restart();
        }
    }
    Component.onCompleted: {
        if ("retainWhileLoading" in glass) glass["retainWhileLoading"] = true;
        ready = true;
        source = request;
    }
}
