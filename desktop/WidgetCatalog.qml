pragma Singleton
import QtQuick

// Widgets and the Store share the same local templates and search vocabulary.
// The first seven entries keep the original replacement menu order.
QtObject {
    readonly property var groups: ["Time & date", "Planning", "System", "Media", "Design", "Information","ii","iRiS","Python","Desktop"]
    function entry(kind, name, icon, group, section, description, aliases) {
        return {kind, name, icon, group, section, description, aliases}
    }
    readonly property var nativeCards: typeof lumaFaces === "undefined" ? [] : lumaFaces
    readonly property var byKey: { const map = {}; for (const f of nativeCards) map[f.key]=f; return map }
    readonly property var modes: ["Line","Bars","Split","Dots","Segments","Wave","Ribbon","Curtain","Frame","Radial","Orb","Spiral","Aura"]
    function polar(k) { return ["eq_radial","eq_orb","eq_spiral","eq_aura"].includes(k) }
    readonly property var entries: [
        entry("clock","Clock","clock",0,"Clocks","Local time and date with a day or night indicator.","digital ساعت"),
        entry("calendar","Month calendar","grid",0,"Calendars","Add events or subscribe to a calendar in Desktop widgets.","month تقویم"),
        entry("spectrum","Visualizer","mixer",3,"Music & audio","A live audio spectrum using CAVA.","equalizer spectrum اکولایزر"),
        entry("system","System monitor","monitor",2,"System & devices","Live CPU and memory usage.","usage cpu ram مانیتور"),
        entry("media","Now playing","music",3,"Music & audio","Control playback and view lyrics in Desktop widgets.","media controls music آهنگ موزیک"),
        entry("text","Notes","edit",1,"Productivity","Write a note in Desktop widgets and display it on the desktop.","sticky note یادداشت"),
        entry("analog","Analog clock","clock",0,"Clocks","An analog clock with a running second hand.","ساعت عقربه ای"),
        entry("weather","Weather","sun",5,"Weather","Choose a city and enable live weather in Desktop widgets.","forecast هواشناسی آب و هوا"),
        entry("image","Custom image","image",4,"Styles","Frame a local photo. Choose the file and fit in Desktop widgets.","picture photo عکس تصویر"),
        entry("converter","Image converter","camera",3,"Tools","Choose a picture and save a converted copy from the editor.","convert png jpeg تبدیل عکس"),
        entry("battery","Battery","battery",2,"System & devices","Battery level and power status on supported hardware.","charge power باتری"),
        entry("events","Upcoming events","list",1,"Calendars","Keep a list of upcoming events with dates and times.","agenda calendar رویداد"),
        entry("todo","To-do list","check",1,"Productivity","Add, edit or finish tasks in Desktop widgets.","todo tasks کارها"),
        entry("timer","Timer","clock",1,"Productivity","Start, pause or reset the timer in Desktop widgets.","timer countdown تایمر زمان سنج"),
        entry("shape","Decorative shape","grid",4,"Styles","Choose a shape and pair it with your accent color.","decor art شکل"),
        entry("date","Date badge","list",0,"Calendars","A compact typographic date card.","today تاریخ"),
        entry("editorial","Editorial","font",4,"Styles","Personalize a typographic desktop headline.","type تیتر"),
        entry("uptime","System uptime","monitor",2,"System & devices","See how long this system has been running.","boot آپتایم"),
        entry("news","News ticker","globe",5,"Tools","Choose a feed and enable live headlines in Desktop widgets.","headlines rss اخبار"),
        entry("japanese","Japanese type","font",4,"Styles","Make a Japanese typography composition with your own text.","japanese typography ژاپنی"),
        entry("world","World clock","globe",0,"Clocks","Show the time in a second time zone.","timezone ساعت جهانی"),
        entry("user","User card","user",2,"System & devices","A personal profile card with a customizable display name.","profile account کاربر"),
        entry("controls","Controls","mixer",2,"System & devices","Adjust volume and system controls in Desktop widgets.","quick controls تنظیمات"),
        entry("screen","Screen time","monitor",2,"System & devices","Session activity while this widget is tracking time.","usage screen time زمان استفاده"),
        entry("day","Day progress","sun",0,"Clocks","See how much of today has passed.","progress روز"),
        entry("goodnight","Good Night","clock",0,"Clocks","Time-aware greeting, weekday, date and clock.","goodnight ryoku greeting ساعت"),
        entry("waveform","Line Visualizer","mixer",3,"Music & audio","A continuous 64-point wave from desktop playback.","ryoku line waveform scope ویژوالایزر"),
        entry("captures","Capture Conveyor","camera",5,"Tools","Luma adaptation. See the latest six PNG screenshots. In Desktop widgets, open a capture, copy its path or reveal it in Files.","screenshot recent history capture conveyor اسکرین شات عکس صفحه")
    ].concat(modes.map(m => entry("eq_"+m.toLowerCase(),m+" Equalizer","mixer",3,"Music & audio",
        "Live desktop audio · "+m+" spectrum","ryoku visualizer cava اکولایزر "+(m==="Line"?"خطی":""))),
        nativeCards.map(f => {
            const g = 6+["ii","iris","python","native"].indexOf(f.family)
            return entry(f.key,f.name+" · "+["ii","iRiS","Python","Desktop"][g-6],"grid",g,"Tools",
                "Built into Luma. Add it to the desktop and customize its placement and color.", "ryoku "+f.id+" "+f.base)
        }))
    readonly property var kinds: entries.map(e => e.kind)
    readonly property var names: entries.map(e => e.name)
    // A pastel accent works for the artwork, but washes out small type on
    // light surfaces. Keep its hue and limit luminance, including yellow/green.
    function heading(bright: color): color {
        if (Theme.contrast) return Theme.text
        if (!Theme.light) return bright
        const hue = Math.max(0, bright.hslHue)
        const saturation = Math.min(.83, bright.hslSaturation)
        const ink = Qt.hsla(hue, saturation, .21, 1)
        return Theme.luminance(ink) > .06 ? Qt.hsla(hue, saturation, .15, 1) : ink
    }
    function faceWidth(kind) { if (byKey[kind]) return byKey[kind].w; if (kind?.startsWith("eq_")) return kind==="eq_line" ? 1056 : polar(kind) ? 268 : 520; return kind === "goodnight" ? 431 : kind === "waveform" ? 1056 : 288 }
    function faceHeight(kind) { if (byKey[kind]) return byKey[kind].h; if (kind?.startsWith("eq_")) return kind==="eq_line" ? 100 : polar(kind) ? 268 : 144; return kind === "goodnight" ? 765 : kind === "waveform" ? 86 : kind === "calendar" ? 242 : 150 }
    function resolved(spec) {
        const item = byKey[spec?.kind]
        if (!item) return spec || {}
        return Object.assign({},spec,{kind:item.base,faceId:item.id})
    }
    function plannerSpec(spec) {
        return spec?.kind === "calendar" ? Object.assign({},spec,{kind:"events"}) : spec
    }
    function family(kind) {
        kind = byKey[kind]?.base || kind
        if (kind === "github") return "Feed";
        if (kind === "captures") return "Capture";
        if (kind === "media") return "Media";
        if (["weather","news"].includes(kind)) return "Feed";
        if (["image","converter"].includes(kind)) return "Photo";
        if (["timer","todo","events","calendar"].includes(kind)) return "Planner";
        if (["battery","world","uptime","screen","controls","user"].includes(kind)) return "System";
        if (["shape","date","day","editorial","japanese"].includes(kind)) return "Decor";
        return "";
    }
}
