pragma Singleton
import QtQuick

QtObject {
    id: theme
    readonly property var store: typeof lumaAppearance !== "undefined" ? lumaAppearance : null
    readonly property var options: store ? store.options : ({})
    readonly property int palette: options.palette ?? 0
    // title, surface, accent, floating panels
    readonly property var palettes: [
        ["Eclipse", "#0e1722", "#2aabee", "#172533"],
        ["Midnight", "#0d1523", "#226ccc", "#1a2538"],
        ["Graphite", "#17181c", "#637388", "#25262b"],
        ["Forest", "#0e1c1b", "#087860", "#1b2f2d"],
        ["Rose", "#21151e", "#bd3f78", "#331e2a"],
        ["Tide", "#081c26", "#057e96", "#132d3c"],
        ["Ember", "#241713", "#ba571a", "#37231c"],
        ["Onyx", "#08090b", "#404c64", "#15171b"]
    ]
    readonly property var preset: palettes[palette] || palettes[0]
    readonly property string name: preset[0]
    // Limit the surface brightness so text, disabled labels and dividers
    // stay readable even if a profile includes a pure white background.
    function surface(value: color): color {
        if (value.hslLightness <= .245) return value;
        return Qt.hsla(Math.max(0,value.hslHue), value.hslSaturation, .245, 1);
    }
    readonly property color base: surface(options.baseColor || preset[1])
    readonly property color panel: surface(options.panelColor || preset[3])
    readonly property bool contrast: options.highContrast ?? false
    readonly property color line: contrast ? "#70dae2f4" : "#29ccc9e1"
    readonly property color accent: options.accent ?? preset[2]
    readonly property color folder: options.folderColor || accent
    readonly property color text: contrast ? "#ffffff" : "#f4f2ff"
    readonly property color muted: contrast ? "#e1e5ee" : "#bcbfce"
    readonly property bool gaming: typeof desk !== "undefined" && !!desk && desk.gameModeActive === true
    readonly property bool liquid: !gaming && !!store && !!options.liquidGlass
    function trayFrost(values) {
        const style = values.barTrayStyle ?? 0;
        return !gaming && !contrast && values.barShape !== 4 &&
               (style === 3 || (style === 0 && !values.barFinish));
    }
    readonly property real intensity: liquid ? (options.glassStrength ?? 65) / 100 : 0
    function opacityFor(percent) {
        if (!liquid) return percent / 100;
        // The local surface supplies the tint and the compositor refracts
        // the visible stack beneath each window.
        return Math.max(contrast ? .90 : .08, percent / 100 * (.76 - .58 * intensity));
    }
    readonly property color glass: Qt.rgba(panel.r, panel.g, panel.b, opacityFor(options.panelOpacity ?? 98))
    readonly property color barColor: options.barColor ? surface(options.barColor) : base
    readonly property color taskbarGlass: Qt.rgba(barColor.r, barColor.g, barColor.b, opacityFor(options.barOpacity ?? 98))
    readonly property color rim: contrast ? "#a6ccd3ea" : Qt.tint(panel, "#605c5a72")
    readonly property color hover: Qt.rgba(tint.r, tint.g, tint.b, contrast ? .24 : .13)
    readonly property color tint: Qt.hsla(Math.max(0, accent.hslHue), accent.hslSaturation, Math.max(.77, accent.hslLightness), 1)
    readonly property color selection: Qt.hsla(Math.max(0, accent.hslHue), accent.hslSaturation, Math.max(.21, Math.min(.41, accent.hslLightness)), 1)
    readonly property string fontFamily: options.uiFont || (typeof lumaFonts !== "undefined" ? lumaFonts.uiFamily : Qt.application.font.family)
    function px(n) { return Math.round(n * (options.textScale ?? 100) / 100); }
    function ms(n) { return animations ? Math.round(n * 100 / (options.motionSpeed ?? 100)) : 0; }
    readonly property int radius: options.radius ?? 9
    readonly property bool material: !!store && !liquid && (options.material ?? true)
    readonly property real windowOpacity: opacityFor(options.opacity ?? 98)
    readonly property bool animations: !gaming && (options.animations ?? true)
    readonly property int barEdge: options.barEdge ?? (options.barTop ? 1 : 0)
    readonly property bool verticalBar: barEdge >= 2
    readonly property bool borderless: options.invisibleBorders ?? false
    readonly property bool taskbarLeft: options.taskbarLeft ?? false
    readonly property bool showSearch: options.showSearch ?? true
    readonly property url defaultWallpaper: Qt.resolvedUrl("wallpaper.png")
    readonly property bool videoBackground: /\.(mp4|m4v|mov|webm|mkv|html?|pkg|json)$/i.test(options.wallpaper || "")
    readonly property url wallpaperUrl: options.wallpaper && !videoBackground ? store.wallpaperUrl : defaultWallpaper
    readonly property real wallpaperDim: (options.dim ?? 0) / 100

    readonly property string shortcutKeys: options.shortcutKeys ?? "EIDRAMVNB-------"
    function shortcut(index, prefix = "") {
        const letter = shortcutKeys[index];
        return letter && letter !== "-" ? prefix + "Win+" + letter : "";
    }
    readonly property int iconPack: options.iconPack ?? 0

    function packToken(pack) {
        return pack === 2 && options.customIconPack ? options.customIconPack : "fluent";
    }

    function glyph(name, pack, color) {
        if (pack === 1 || typeof lumaIconKeys === "undefined" || lumaIconKeys[name] !== true)
            return "";
        return "image://lumaaccent/line/" + packToken(pack) + "/" + name + "/" + color.toString().slice(1);
    }

    function icon(name) { return packIcon(name, iconPack); }

    // Place artwork uses the same pack and content ID as application icons.
    // Keep the legacy Luma glyphs available when the Original pack is selected.
    function placeIcon(name) {
        if (iconPack === 1 || typeof lumaIconKeys === "undefined")
            return name === "folder" ? icon("folder") : "";
        return "image://lumaaccent/app/" + packToken(iconPack) + "/" + name;
    }

    function packIcon(name, pack) {
        return themedIcon(Qt.resolvedUrl("icons/" + name + ".svg"), pack);
    }

    function themedIcon(url, pack = iconPack) {
        if (!url || typeof lumaIconSources === "undefined")
            return url || "";
        const name = lumaIconSources[url.toString()];
        if (typeof name !== "string")
            return url;
        if (pack !== 1 && typeof lumaIconKeys !== "undefined")
            return Qt.resolvedUrl("image://lumaaccent/app/" + packToken(pack) + "/" + name);
        if (name !== "folder" && name !== "planet")
            return url;
        // Including the accent in the URL invalidates Qt Quick's image cache
        // as soon as the appearance store changes.
        return Qt.resolvedUrl("image://lumaaccent/" + name + "/" + (name === "folder" ? folder : accent).toString().slice(-6));
    }

    function texture(cornerRadius) {
        return "image://lumaglass/" + base.toString().slice(-6) + "/" + accent.toString().slice(-6) + "/" + cornerRadius;
    }
}
