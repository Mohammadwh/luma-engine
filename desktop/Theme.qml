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
        ["Onyx", "#08090b", "#404c64", "#15171b"],
        ["Windows 11 Light", "#f3f5fa", "#0067c0", "#ffffff"],
        ["Windows 11 Dark", "#202126", "#4cc2ff", "#2c2d33"]
    ]
    readonly property var preset: palettes[palette] || palettes[0]
    readonly property string name: preset[0]
    // Keep the user's surface intact and adapt foregrounds to its luminance.
    function linear(c: real): real {
        return c <= .04045 ? c / 12.92 : Math.pow((c + .055) / 1.055, 2.4);
    }
    function luminance(c: color): real {
        return .2126 * linear(c.r) + .7152 * linear(c.g) + .0722 * linear(c.b);
    }
    function isLight(c: color): bool { return luminance(c) > .179; }
    function inkFor(c: color): color {
        const l = luminance(c);
        return l < .179 ? "#ffffff" : l < .25 ? "#000000" : "#16181d";
    }
    function surface(c: color): color { return c; }
    readonly property bool contrast: options.highContrast ?? false
    readonly property color base: options.baseColor || preset[1]
    readonly property bool light: isLight(base)
    readonly property color panel: options.panelColor || (isLight(preset[3]) === light
        ? preset[3] : light ? "#ffffff" : "#24262d")
    readonly property bool panelLight: isLight(panel)
    readonly property color line: light ? (contrast ? "#90242c38" : "#220e182a")
                                       : (contrast ? "#70dae2f4" : "#29ccc9e1")
    readonly property color accent: options.accent ?? preset[2]
    readonly property color folder: options.folderColor || accent
    readonly property color text: contrast ? (light ? "#000000" : "#ffffff")
                                           : light ? inkFor(base) : "#f4f2ff"
    readonly property color muted: contrast ? text : light ? Qt.alpha(text,.75) : "#bcbfce"
    readonly property color panelText: panelLight === light ? text : inkFor(panel)
    readonly property color panelMuted: panelLight === light ? muted : Qt.alpha(panelText,.76)
    // Names starting with on + capital letter are reserved for QML handlers.
    readonly property color accentInk: inkFor(accent)
    readonly property color tintInk: inkFor(tint)
    function barSurface(values): color {
        if (values.barColor) return values.barColor;
        if (values.barAppearance === 1) return "#edf3fc";
        if (values.barAppearance === 2) return "#202124";
        return base;
    }
    function barForeground(values): color {
        return values.barInk || inkFor(barSurface(values));
    }
    function barHighlight(values): color {
        return values.barPillColor || (isLight(barSurface(values)) ? "#0067c0" :
               values.barAppearance === 2 ? "#60cdff" : (light ? "#9cdcff" : tint));
    }
    function paletteChange(index, keepAccent = false) {
        const patch = {palette:index, baseColor:"", panelColor:"", barColor:"", barInk:""};
        if (!keepAccent) patch.accent = palettes[index][2];
        if (options.barAppearance && index >= 8) patch.barAppearance = index === 8 ? 1 : 2;
        return patch;
    }
    readonly property bool gaming: typeof desk !== "undefined" && !!desk && desk.gameModeActive === true
    readonly property bool liquid: !gaming && !!store && !!options.liquidGlass
    // Match the bar-only compositor request in Desk::setInputPreferences.
    function darkRail(values) {
        return values.barAppearance === 2 && !values.barShape && !values.barFinish &&
               !values.barTrayStyle && !contrast && !liquid;
    }
    function railTint(values): color {
        return Qt.alpha(barSurface(values), .965 * (values.barOpacity ?? 98) / 100);
    }
    function trayFrost(values) {
        const style = values.barTrayStyle ?? 0;
        return !gaming && !contrast && values.barShape !== 4 &&
               (style === 3 || (style === 0 && !values.barFinish && !darkRail(values)));
    }
    readonly property real intensity: liquid ? (options.glassStrength ?? 65) / 100 : 0
    function opacityFor(percent) {
        if (!liquid) return percent / 100;
        // The local surface supplies the tint and the compositor refracts
        // the visible stack beneath each window.
        return Math.max(contrast ? .90 : light ? .72 : .08, percent / 100 * (.76 - .58 * intensity));
    }
    readonly property color glass: Qt.rgba(panel.r, panel.g, panel.b, opacityFor(options.panelOpacity ?? 98))
    readonly property color barColor: barSurface(options)
    readonly property color taskbarGlass: darkRail(options) ? railTint(options)
        : Qt.rgba(barColor.r, barColor.g, barColor.b, opacityFor(options.barOpacity ?? 98))
    readonly property color rim: contrast ? text : light ? "#34000000" : Qt.tint(panel, "#605c5a72")
    readonly property color hover: Qt.rgba(tint.r, tint.g, tint.b, contrast ? .24 : .13)
    readonly property color tint: {
        const h = Math.max(0, accent.hslHue), s = accent.hslSaturation
        if (!light) return Qt.hsla(h, s, Math.max(.77, accent.hslLightness), 1)
        // Keep readable accents intact. Darken bright custom hues so filled
        // controls can carry white lettering, including their hover state.
        let level = Math.max(.18, accent.hslLightness)
        let fill = Qt.hsla(h, s, level, 1)
        while (luminance(fill) > .14 && level > .18) {
            level = Math.max(.18, level - .025)
            fill = Qt.hsla(h, s, level, 1)
        }
        return fill
    }
    readonly property color selection: Qt.hsla(Math.max(0, accent.hslHue), accent.hslSaturation, light ? .9 : Math.max(.21, Math.min(.41, accent.hslLightness)), 1)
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
