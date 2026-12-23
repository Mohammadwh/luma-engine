#pragma once
#include "WidgetLayout.h"
#include "CursorThemes.h"
#include <QColor>
#include <QUrl>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>

// One catalogue drives both the controls and validation of user-edited profiles.
// "legacy" fields have their defaults and validation in Appearance.cpp.
namespace LumaOptions {
struct Field {
    QString key, label, kind;
    QVariant initial;
    int low = 0, high = 0;
    QString suffix;
    QStringList choices;
};
struct Section {
    QString id, label, icon, description;
    QList<Field> fields;
};
inline Field toggle(QString key, QString label, bool initial = true) {
    return {key, label, "toggle", initial};
}
inline Field slider(QString key, QString label, int initial, int low, int high, QString suffix = " px") {
    return {key, label, "slider", initial, low, high, suffix};
}
inline Field choice(QString key, QString label, QStringList labels, int initial = 0) {
    return {key, label, "choice", initial, 0, int(labels.size()) - 1, {}, labels};
}
inline Field color(QString key, QString label, QString initial = {}) {
    return {key, label, "color", initial};
}
inline const QList<Section> &sections() {
    const static QStringList motions{"Off","Fade","Zoom","Slide","Spring","Collapse","Flow"};
    static const QList<Section> all = {
        {"color", "Colors & themes", "sun", "Palette, accent, folders", {
            {"palette", "Theme", "preset", {}}, {"accent", "Accent color", "accent", {}},
            color("folderColor", "Folder color"), color("baseColor", "Window background"),
            color("panelColor", "Menu background"), color("barColor", "Taskbar color"),
            toggle("liquidGlass", "Liquid glass", false),
            slider("glassStrength","Glass intensity",65,10,100,"%"),
            slider("glassFrost","Frost",48,0,100,"%"),
            slider("glassRim","Edge lighting",68,0,100,"%"),
            toggle("highContrast", "Stronger text and dividers", false),
            slider("panelOpacity", "Menu opacity", 98, 80, 100, "%")
        }},
        {"background", "Background", "image", "Wallpapers, collections and slideshow", {
            choice("wallpaperMode","Background", {"Picture","Solid color","Gradient"}),
            {"wallpaper","Desktop picture","picture",{}},
            {"rotationEnabled","Slideshow","legacy",{}},
            {"rotationPeriod","Change picture every","legacy",{}},
            choice("wallpaperFit","Picture fit", {"Fill","Fit","Stretch","Center","Tile"}),
            color("desktopColor","Background color","#0e1722"),
            color("gradientColor","Gradient end","#215681"),
            choice("gradientDirection","Direction",{"Vertical","Horizontal"}),
            toggle("wallpaperAudio","React to system audio",false),
            slider("dim","Dimming",0,0,70,"%")
        }},
        {"icons", "Icon Pack", "grid", "Microsoft Fluent, Luma Original, custom icons", {
            choice("iconPack", "Icon Pack", {"Microsoft Fluent", "Luma Original", "Custom Icon Pack"})
        }},
        {"widgets","Desktop widgets","grid","Clock, weather, photos, tasks and more", {
            {"desktopWidgets","Desktop widgets","widgets",QVariantList{}},
            toggle("widgetSaver","Reduce widget refresh rates and image memory",false)
        }},
        {"login","Login screen","lock","Preview and customize SDDM", {
            {"loginPicture","Login wallpaper","picture",QStringLiteral("")},
            choice("loginTemplate","Sign-in template",{"Custom","Eclipse Night","Blue Bloom","Sunrise"}),
            toggle("loginMotion","Animate the sign-in and lock screen background",true),
            toggle("loginFollow","Use desktop colors"),
            color("loginAccent","Login accent"),
            color("loginSurface","Login background color"),
            choice("loginLayout","Sign-in position",{"Center","Left","Right"}),
            choice("loginStyle","Card style",{"Glass","Minimal","Solid"}),
            slider("loginDim","Dim wallpaper",24,0,80,"%"),
            toggle("loginClock","Show clock"),
            toggle("loginClock12","12-hour clock",false),
            toggle("loginAvatar","Show account picture"),
            toggle("loginPower","Show power controls")
        }},
        {"store","Store","download","Login screens, clocks, styles and widgets", {}},
        {"quickshell","QuickShell","mixer","Quick settings layout, tiles, local Quickshell profiles", {
            {"quickTiles","Tiles","legacy",{}},
            choice("quickColumns","Tile columns",{"Two","Three","Four"},1),
            toggle("quickLabels","Show tile labels"),
            slider("quickRadius","Tile corner radius",6,0,24),
            slider("quickIconSize","Tile icon size",21,15,28),
            toggle("quickVolume","Show volume slider"),
            toggle("quickBrightness","Show brightness slider")
        }},
        {"windows","Windows & motion","restore","Controls, borders, snapping", {
            choice("captionStyle", "Button style", {"Windows","Compact","Traffic lights"}),
            toggle("captionLeft", "Buttons on the left", false),
            slider("titleBarHeight", "Title bar height",50,44,64),
            slider("radius","Corner radius",9,0,18),
            toggle("invisibleBorders","Invisible window borders",false),
            slider("borderWidth","Border width",1,0,3),
            toggle("borderAccent", "Accent border", false),
            toggle("material","Shaded backgrounds"),
            slider("opacity","Window opacity",98,82,100,"%"),
            toggle("doubleClickMaximize", "Double-click title to maximize"),
            toggle("edgeSnap", "Snap windows at screen edges"),
            toggle("focusFollowsMouse","Focus follows pointer",false),
            choice("gameMode","Game Mode",{"Off","On fullscreen","Always on"}),
            toggle("animations","Interface animations"),
            slider("motionSpeed", "Animation speed",100,40,220,"%")
        }},
        {"effects","Motion & pointer","sun","Cursor themes, pointer size, trails and scrolling", {
            choice("windowOpen","Open a window",motions + QStringList{"Lift", "Focus"},2),
            choice("windowMinimize","Minimize and restore",motions,6),
            choice("windowClose","Close a window",motions + QStringList{"Lift", "Focus"},2),
            choice("windowSwitch","Switch and resize",motions,1),
            {"cursorTheme","Cursor theme","cursor",QString()},
            slider("pointerSize","Pointer size",24,16,64),
            choice("cursorMode","Pointer trail",{"Off","Motion blur","Afterimages","Both"}),
            slider("cursorDuration","Trail duration",110,30,300," ms"),
            slider("cursorStrength","Trail opacity",65,10,100,"%"),
            toggle("smoothScroll","Smooth wheel scrolling"),
            slider("scrollDuration","Scroll duration",170,60,600," ms"),
            toggle("desktopIcons","Show desktop files",false),
            toggle("marqueeFade","Fade selection rectangles"),
            slider("marqueeDuration","Selection fade time",220,40,1200," ms"),
            toggle("marqueeInactive","Fade faster on focus loss"),
            color("marqueeColor","Selection rectangle color")
        }},
        {"switcher","Alt + Tab","grid","Window carousel, grid, backdrop", {
            choice("altStyle","Window switcher",{"Carousel","Grid"}),
            slider("altSize","Preview scale",100,60,140,"%"),
            choice("altBackdrop","Background",{"Tinted panel","Dim screen","None"}),
            slider("altMotion","Transition duration",170,0,350," ms")
        }},
        {"taskbar", "Taskbar", "monitor", "Styles, position, groups, tray", {
            choice("barAppearance","Taskbar appearance",{"Use theme","Windows 11 Light","Windows 11 Dark"},1),
            choice("barEdge","Screen edge",{"Bottom","Top","Left","Right"}),
            choice("taskbarLeft","Icon alignment",{"Center","Start"}),
            choice("barAutoHide","Auto-hide",{"Never","When maximized","Always","When covered"}),
            slider("barHideDelay","Hide delay",460,0,2500," ms"),
            slider("barRevealDelay","Reveal delay",100,0,900," ms"),
            toggle("barTrayHover","Reveal status area on hover",false),
            toggle("barFinder","Finder-style menus",false),
            choice("barShape","Surface layout",{"Full length","Dock & tray","Separate groups","Individual tiles","Transparent"}),
            choice("barFinish","Surface finish",{"Flat","Soft glow","Gloss","Liquid glass","High relief"}),
            choice("barStart","Start logo",{"Windows","Orb","Start label","Luma","Custom"}),
            slider("barStartScale","Logo size",100,65,135,"%"),
            color("barStartColor","Logo color"),
            {"barStartPicture","Custom Start image","picture",QStringLiteral("")},
            slider("barHeight","Taskbar size",48,44,84),
            slider("barMargin","Floating margin",0,0,12),
            slider("barRadius","Corner radius",0,0,36),
            slider("barIconSize","Icon size",24,20,46),
            slider("barSpacing","Icon spacing",21,6,32),
            slider("barOpacity","Bar opacity",98,0,100,"%"),
            slider("barStroke","Surface outline",0,0,3),
            slider("barButtonRadius","Button radius",7,0,32),
            choice("barCombine","Combine window buttons", {"Always","When full","Never"}),
            toggle("barLabels","Show app and window titles",false),
            slider("barLabelWidth","Maximum button width with titles",158,100,240),
            toggle("barShowIdle","Show pinned apps when closed"),
            toggle("barCount","Window count badges",false),
            choice("barIndicator","Running apps", {"Underline","Dot","No indicator"}),
            toggle("barElastic","Elastic active indicator"),
            slider("barPillWidth","Indicator length",19,6,54),
            slider("barPillHeight","Indicator thickness",3,1,7),
            slider("barPillDuration","Slide duration",290,80,900," ms"),
            color("barPillColor","Indicator color"),
            color("barActiveColor","Active button color"),
            color("barInk","Text and status color"),
            toggle("showSearch","Search"),
            choice("barSearch","Search style", {"Box","Icon"},1),
            toggle("showTaskView","Task view"),
            toggle("showDesktopEdge","Show desktop corner"),
            choice("barClock","Date and time layout",{"Stacked","Side by side"}),
            choice("barTrayStyle","Tray style",{"Fluent + Minimal","Fluent","Minimal","Glass"}),
            choice("barTray","Tray spacing",{"Standard","Compact","Wide"}),
            toggle("barNetwork","Network icon"),
            toggle("barSound","Volume icon"),
            toggle("barBattery","Battery icon when available"),
            toggle("barPercent","Battery percentage",false)
        }},
        {"previews", "Window previews", "restore", "Taskbar thumbnails, size, list", {
            toggle("hoverPreviews","Show previews on hover"),
            toggle("previewSingles","Hover for single windows"),
            slider("hoverDelay","Preview delay",390,100,2000," ms"),
            choice("previewStyle","Window picker",{"Thumbnails","List","Adaptive"}),
            slider("previewThreshold","Switch to list at",6,2,16," windows"),
            choice("previewLayout","Layout",{"Follow taskbar","Row","Column","Grid"}),
            choice("previewSizing","Thumbnail size",{"Percentage","Pixels"}),
            slider("previewScale","Thumbnail scale",100,60,250,"%"),
            slider("previewWidth","Image width",222,128,640),
            slider("previewHeight","Image height",124,72,400),
            choice("previewFit","Image fit",{"Fit entire window","Fill and crop"}),
            choice("previewRefresh","Update thumbnails",{"Live","Power saver","On open"}),
            slider("previewLimit","Windows per page",8,1,8,""),
            choice("previewClose","Close buttons",{"Always","On hover","Hidden"}),
            toggle("previewMiddle","Middle-click to close")
        }},
        {"start", "Start menu", "grid", "Pinned apps, folders, layout", {
            choice("startAllApps","Open Start to", {"Pinned","All apps"}),
            slider("startColumns","Pinned columns",6,3,8,""),
            toggle("startPlaces","Show folders in Start")
        }},
        {"tray","Clock & tray","clock","Time, date, status icons", {
            toggle("showClock","Clock"),
            choice("clock12","Time format",{"24 hour","12 hour"}),
            toggle("clockSeconds","Seconds",false), toggle("showDate","Date"),
            choice("clockDateFormat","Date format",{"31/12/2026","2026-12-31","31 Dec","Thu 31 Dec"}),
            toggle("showTray","Hidden icons arrow"),
            toggle("showLanguage","Keyboard language"),
            toggle("showQuick","Quick settings"),
            toggle("showBell","Notification bell")
        }},
        {"files","File Explorer","folder","Views, spacing, selection", {
            slider("filesIconScale","Icon size",100,75,140,"%"),
            slider("filesRowHeight","Row height",39,30,58),
            slider("filesSidebarWidth","Sidebar width",242,164,300),
            slider("filesScrollSpeed","Scroll speed",100,50,250,"%"),
            choice("filesSingleClick","Open items",{"Double-click","Single click"}),
            toggle("filesExtensions","File extensions"),
            toggle("filesCheckboxes","Selection checkboxes",false),
            toggle("filesThumbnails","Image thumbnails"),
            toggle("filesNavigation","Show navigation pane"),
            toggle("filesPreview","Show preview pane",false),
            toggle("filesStatus","Show status bar"),
            toggle("filesItemStyle","Tint selected items"),
            color("filesSelectionColor","Selection color"),
            slider("filesSelectionRadius","Selection corners",6,0,15),
            toggle("filesNavStyle","Highlight active locations"),
            color("filesNavColor","Navigation highlight"),
            toggle("filesDriveStyle","Customize drive usage bars"),
            color("filesDriveColor","Drive usage color"),
            color("filesDriveTrack","Drive track color"),
            color("filesDriveLowColor","Low space warning"),
            slider("filesDriveRadius","Drive bar corners",4,0,4),
            color("filesPreviewColor","Preview background"),
            toggle("filesTextPreview","Plain text previews")
        }},
        {"fonts","Fonts & text","font","Typeface and text size", {
            {"uiFont","Interface font","font",QStringLiteral("")},
            slider("textScale","Text size",100,90,120,"%"),
            {"","Import fonts","fonts",{}}
        }},
        {"alerts","Notifications","bell","Placement, privacy, duration", {
            choice("toastPosition","Show banners",{"Follow taskbar","Top right","Top left","Bottom right","Bottom left"}),
            slider("toastDuration","Default duration",6,2,20," s"),
            slider("toastCount","Visible banners",3,1,4,""),
            toggle("toastPrivate","Hide message previews",false),
            toggle("toastActions","Show banner actions"),
            toggle("toastTime","Show timestamp")
        }},
        {"keys","Keyboard shortcuts","terminal","Customize Win shortcuts", {
            toggle("smartLanguage","Remember keyboard layout per app",true),
            {"shortcutKeys","Shortcuts","bindings",QStringLiteral("EIDRAMVNB-------")}
        }},
        {"profiles","Profiles","user","Save, import and export", {}}
    };
    return all;
}

inline bool binary(const QString &key) {
    return key == "barTop" || key == "taskbarLeft" || key == "startAllApps"
        || key == "clock12" || key == "filesSingleClick";
}

inline bool validKeys(const QString &keys) {
    if (keys.size() != 16) return false;
    for (const auto c : keys)
        if (c != '-' && (c < 'A' || c > 'Z' || c == 'S' || c == 'L' || c == 'Z' || keys.count(c) != 1))
            return false;
    return true;
}
} // namespace LumaOptions

inline QVariantList preferenceGroups() {
    QVariantList groups;
    for (const auto &s : LumaOptions::sections()) {
        QVariantList rows;
        for (const auto &f : s.fields)
            rows << QVariantMap{{"key",f.key},{"label",f.label},{"kind",f.kind},{"low",f.low},
                                {"high",f.high},{"unit",f.suffix},{"items",f.choices},
                                {"binary",LumaOptions::binary(f.key)}};
        groups << QVariantMap{{"key",s.id},{"label",s.label},{"icon",s.icon},
                               {"description",s.description},{"rows",rows}};
    }
    return groups;
}

inline void extendOptions(QVariantMap &out, const QVariantMap &in) {
    for (const auto &s : LumaOptions::sections()) {
        for (const auto &f : s.fields) {
            if (out.contains(f.key) || f.key.isEmpty()) continue;
            const auto v = in.value(f.key);
            QVariant result = f.initial;
            if (f.kind == "cursor") {
                if (CursorThemes::valid(v.toString())) result=v.toString();
            } else if (f.kind == "widgets") {
                result = LumaWidgets::normalize(v);
            } else if (f.kind == "picture") {
                const auto url = QUrl(v.toString());
                if (url.isLocalFile() && url.host().isEmpty() && url.toLocalFile().startsWith('/')
                    && !url.hasQuery() && !url.hasFragment() && !url.toLocalFile().contains(QChar::Null)
                    && v.toString().size() < 4096)
                    result = url.toString();
            } else if (f.kind == "toggle" || LumaOptions::binary(f.key)) {
                result = v.metaType().id() == QMetaType::Bool ? v.toBool() : f.initial.toBool();
            } else if (f.kind == "slider" || f.kind == "choice") {
                bool ok;
                const int value = v.toInt(&ok);
                if (ok) result = std::clamp(value, f.low, f.high);
            } else if (f.kind == "bindings") {
                // Preserve other assignments on profiles made before Snap Layouts.
                auto keys = v.toString().replace('Z', '-').replace('L', '-');
                if (keys == "EIDRAMVNBQ------") keys = "EIDRAMVNB-------";
                if (LumaOptions::validKeys(keys)) result = keys;
            } else if (f.kind == "font") {
                if (v.toString().size() <= 120 && v.metaType().id() == QMetaType::QString)
                    result = v.toString().simplified();
            } else if (f.kind == "color") {
                const QColor c(v.toString());
                if (c.isValid()) result = c.name();
                else if (!result.isValid() || result.isNull()) result = QStringLiteral("");
            }
            out.insert(f.key, result);
        }
    }
}
