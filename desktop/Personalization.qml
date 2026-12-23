pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore as Core

Column {
    id: page
    spacing: 9
    readonly property bool compact: width < 410
    signal navigate(real offset)
    property real viewportHeight: 630
    function back() {
        if (storeLoader.item?.back()) return;
        page.home();
    }
    property string active: ""
    readonly property var outputs: Array.from(Qt.application.screens).map(s => s.name).filter(Boolean)
    property string targetOutput: ""
    readonly property string selectedOutput: outputs.includes(targetOutput) ? targetOutput : ""
    readonly property string customWallpaper: Theme.options.outputWallpapers?.[selectedOutput] || ""
    readonly property string customUrl: String(Theme.store?.outputWallpaperUrls?.[selectedOutput] || "")
    onOutputsChanged: if (!outputs.includes(targetOutput)) targetOutput = ""
    property string confirmReset: ""
    readonly property var groups: Theme.store ? Theme.store.categories : []
    readonly property var current: groups.find(g => g.key === active) || null
    readonly property var presets: Theme.palettes
    readonly property bool overview: !active.length
    readonly property bool searching: overview && search.text.trim().length > 0
    readonly property var results: {
        const term = search.text.trim().toLowerCase();
        if (!term) return groups;
        return groups.filter(g => [g.label, g.description,
            g.key === "icons" ? "Custom Icon Pack SVG PNG آیکون ایکون آیکن بسته آیکون" : ""
        ].concat(g.rows.map(r => r.label)).join(" ").toLowerCase().includes(term));
    }
    readonly property var notes: ({
        "color": "Liquid glass applies to Luma windows and panels. Adjust the blur with Frost. Other apps keep their original colors.",
        "windows": "Corner radius applies to all windowed apps, even with glass off. Caption settings apply to Luma windows. Press Win + Z for snap layouts.",
        "taskbar": "Choose a layout, then drag pinned apps or tray icons to reorder them. Auto-hide controls visibility when windows are maximized.",
        "effects": Theme.animations ? "Try your settings by opening Files or minimizing a window. The desktop file list and pointer effects are optional."
                                    : "Interface animations are off. Enable them in Windows & motion to see motion effects.",
        "switcher": "Hold Alt and press Tab to switch windows. Try Shift + Tab to cycle back.",
        "previews": "Point to a taskbar button to try the new settings. Large groups can switch to a list.",
        "start": "Right-click an app in Start to pin it or remove it from the pinned list.",
        "tray": [Theme.shortcut(8) ? Theme.shortcut(8) + " opens hidden icons." : "",
                 Theme.shortcut(7) ? Theme.shortcut(7) + " opens notifications even if you hide the bell." : ""].join(" ").trim(),
        "files": "Preview and navigation settings are defaults. You can still change them in individual windows.",
        "alerts": "Apps can request their own duration. Message previews stay available in Notification Center.",
        "fonts": "Choose a font installed on this computer. Reopen other apps after installing a new font."
    })
    property string storeSection: ""
    property string storeError: ""
    readonly property var catalog: typeof lumaStore === "undefined" ? null : lumaStore
    Connections {
        target: page.catalog
        function onReady(spec) {
            if (page.active !== "store") return;
            if (spec.kind === "login") {
                const options = Object.assign({},spec,{loginTemplate:0});
                delete options.kind;
                if (Theme.store.apply(options)) page.openGroup("login");
                else page.storeError = "Could not save the login design.";
            } else if (widgets.addTemplate(spec)) {
                page.openGroup("widgets");
            } else {
                page.storeError = widgets.full ? "Your desktop is full. Remove a widget before adding another." : "Could not save the widget.";
            }
        }
    }
    function openGroup(key) {
        if (active === "store" && key !== active && catalog?.busy) catalog.cancel();
        if (key === "store") storeSection = active === "login" ? "Login screens" : active === "widgets" ? "Widgets" : "";
        storeError = "";
        confirmReset = "";
        active = key;
        forceActiveFocus();
        Qt.callLater(() => navigate(0));
    }
    function home() {
        search.clear();
        openGroup("");
    }
    function applyPreset(index) {
        return Theme.store.apply(Theme.paletteChange(index));
    }
    function changeColor(key, label, value) {
        picker.key = key;
        picker.title = label;
        picker.selectedColor = value;
        picker.open();
    }
    function resetSection() {
        if (confirmReset !== active + "-confirm") {
            confirmReset = active + "-confirm";
            confirmTimer.restart();
            return;
        }
        confirmReset = "";
        if (current) {
            const keys = current.rows.map(f => f.key).filter(k => k)
            if (current.key === "background") keys.push("outputWallpapers")
            if (current.key === "taskbar") keys.push("barTrayOrder")
            Theme.store.resetKeys(keys)
        }
        else Theme.store.reset();
    }
    Timer { id: confirmTimer; interval: 4200; onTriggered: page.confirmReset = "" }
    Shortcut { sequence: "Alt+Left"; enabled: !page.overview; onActivated: page.back() }
    Shortcut { sequence: "Ctrl+F"; onActivated: { if (storeLoader.item) storeLoader.item.find(); else if (page.active === "widgets") widgets.find(); else { page.home(); search.forceActiveFocus(); } } }
    Shortcut { sequence: "Ctrl+Z"; enabled: Theme.store && Theme.store.canUndo && !search.activeFocus && page.active !== "profiles" && !picker.opened; onActivated: Theme.store.undo() }
    readonly property var colors: [["Telegram Blue", "#2aabee"], ["Iris", "#733ed0"], ["Indigo", "#5149cc"], ["Ocean", "#226ccc"], ["Lagoon", "#037a98"], ["Jade", "#087860"], ["Fern", "#49772f"], ["Amber", "#b15819"], ["Coral", "#c63f50"], ["Peony", "#bc3579"], ["Slate", "#637388"]]

    function setOption(key, value) {
        const change = {};
        change[key] = value;
        Theme.store.apply(change);
    }

    AppMenu {
        id: menu
    }
    LumaPicker {
        id: fonts
        multiple: true
        acceptLabel: "Import"
        title: "Import Windows fonts"
        nameFilters: ["Font files (*.ttf *.TTF *.otf *.OTF)"]
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.DownloadLocation)
        onAccepted: fontStatus.text = lumaFonts.importFiles(selectedFiles)
    }
    LumaPicker {
        id: browse
        property string target: ""
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        title: "Choose a desktop background"
        nameFilters: ["Wallpapers (*.jpg *.jpeg *.png *.webp *.bmp *.tif *.tiff *.avif *.gif *.mp4 *.m4v *.mov *.mkv *.webm)", "Animated (*.gif *.webp *.mp4 *.m4v *.mov *.mkv *.webm)", "All files (*)"]
        onAccepted: target ? Theme.store.setOutputWallpaper(target, selectedFile) : Theme.store.setWallpaper(selectedFile)
    }
    AccentDialog {
        id: picker
        property string key: "accent"
        title: "Choose an accent color"
        onAccepted: page.setOption(key, selectedColor.toString())
    }

    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    component Section: Label {
        width: page.width
        height: 24
        font.weight: Font.DemiBold
        font.pixelSize: Theme.px(15)
    }
    component Action: AbstractButton {
        id: button
        property bool selected: false
        implicitWidth: textLabel.implicitWidth + 24
        opacity: enabled ? 1 : .48
        implicitHeight: 33
        hoverEnabled: true
        Accessible.name: text
        background: Rectangle {
            radius: 6
            color: button.selected ? Theme.selection : button.hovered ? Theme.hover : "#12ffffff"
            border.color: button.visualFocus ? Theme.text : button.selected ? Theme.tint : Theme.line
        }
        contentItem: Label {
            id: textLabel
            text: button.text
            font.pixelSize: Theme.px(13)
            horizontalAlignment: Text.AlignHCenter
        }
    }
    component Card: Rectangle {
        width: page.width
        radius: 9
        color: "#0affffff"
        border.color: Theme.line
    }

    RowLayout {
        width: parent.width
        spacing: 7
        Action {
            visible: !page.overview
            objectName: "appearance-back"
            text: page.compact ? "‹" : "‹  Back"
            Accessible.name: storeLoader.item?.inspecting ? "Back to results" : "Back to Personalization"
            onClicked: page.back()
        }
        Label {
            visible: !page.overview
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            font.pixelSize: Theme.px(17)
            font.weight: Font.DemiBold
            text: page.current ? page.current.label : ""
        }
        TextField {
            id: search
            objectName: "appearance-filter"
            visible: page.overview
            Layout.fillWidth: true
            Layout.minimumWidth: 30
            Layout.preferredHeight: 37
            leftPadding: 37; rightPadding: 27
            font.family: Theme.fontFamily
            font.pixelSize: Theme.px(14)
            color: Theme.text
            placeholderTextColor: Theme.muted
            placeholderText: page.compact ? "Search" : "Find a setting"
            selectByMouse: true
            selectionColor: Theme.selection
            onAccepted: if (page.results.length) page.openGroup(page.results[0].key)
            Keys.onEscapePressed: clear()
            background: Rectangle {
                radius: 7
                color: "#10ffffff"
                border.color: search.activeFocus ? Theme.tint : Theme.line
            }
            Icon { name: "search"; x: 11; size: 17; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter }
            AbstractButton {
                visible: search.text.length
                width: 28; height: 31
                anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right
                Accessible.name: "Clear search"
                onClicked: search.clear()
                Icon { anchors.centerIn: parent; name: "x"; size: 15 }
            }
        }
        Action {
            text: "Undo"
            objectName: "appearance-undo"
            enabled: Theme.store && Theme.store.canUndo
            visible: page.active !== "store" && (!page.compact || page.overview)
            onClicked: Theme.store.undo()
        }
        Action {
            objectName: "appearance-reset"
            visible: page.active !== "profiles" && page.active !== "store"
            text: page.confirmReset ? "Confirm" : page.overview && !page.compact ? "Reset all" : "Reset"
            onClicked: page.resetSection()
        }
    }
    Label {
        visible: !!text
        width: page.width
        text: Theme.store ? Theme.store.error : ""
        color: Theme.light ? "#a1172c" : "#ffb8ac"
        wrapMode: Text.Wrap
    }
    RowLayout {
        visible: (page.overview && !page.searching) || page.active === "color"
        width: page.width
        spacing: 14
        ThemePreview {
            visible: page.width >= 620
            Layout.preferredWidth: Math.round(page.width * .36)
            Layout.preferredHeight: choices.implicitHeight
        }
    GridLayout {
        id: choices
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        columns: page.width < 375 ? 2 : 4
        columnSpacing: 7
        rowSpacing: 6
        Repeater {
            model: page.presets
            delegate: AbstractButton {
                id: preset
                required property int index
                required property var modelData
                readonly property bool selected: index === Theme.palette
                objectName: "appearance-preset-" + index
                Accessible.name: modelData[0]
                Accessible.selected: selected
                hoverEnabled: true
                Layout.fillWidth: true
                Layout.preferredWidth: 110
                Layout.preferredHeight: page.compact ? 72 : 85
                padding: 0
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: mouse => menu.showAt(preset, mouse.x, mouse.y, [
                        ["check", "Apply theme", () => preset.clicked()],
                        ["image", "Keep my accent color", () => Theme.store.apply(Theme.paletteChange(preset.index, true))],
                        ["copy", "Copy accent color", () => appActions.copyText(preset.modelData[2])]
                    ])
                }
                onClicked: page.applyPreset(index)
                background: Rectangle {
                    radius: 9
                    color: preset.hovered ? Theme.hover : "#0affffff"
                    border.width: preset.selected || preset.visualFocus ? 2 : 1
                    border.color: preset.visualFocus ? Theme.text : preset.selected ? Theme.tint : Theme.line
                }
                contentItem: Item {
                    PalettePreview {
                        id: sample
                        presetIndex: preset.index
                        anchors.fill: parent
                        anchors.margins: 7
                        anchors.bottomMargin: 32
                    }
                    Label {
                        x: 7
                        y: sample.y + sample.height
                        text: preset.modelData[0]
                        width: parent.width - (preset.selected ? 27 : 12)
                        height: 30
                        font.pixelSize: page.width < 700 ? 11 : 12
                    }
                    Icon {
                        visible: preset.selected
                        name: "check"
                        size: 15
                        color: Theme.tint
                        x: parent.width - 21
                        y: parent.height - 24
                    }
                }
            }
        }
    }
    }

    Grid {
        id: navigation
        visible: page.overview
        columns: width < 535 ? 1 : 2
        spacing: 7
        width: page.width
        Repeater {
            model: page.results
            AbstractButton {
                id: link
                required property var modelData
                objectName: "category-" + modelData.key
                width: Math.floor((navigation.width - (navigation.columns - 1) * navigation.spacing) / navigation.columns)
                height: 59
                hoverEnabled: true
                Accessible.name: modelData.label
                onClicked: page.openGroup(modelData.key)
                background: Rectangle {
                    radius: 8
                    color: link.hovered ? Theme.hover : "#0effffff"
                    border.color: link.visualFocus ? Theme.tint : Theme.line
                }
                contentItem: RowLayout {
                    spacing: 12
                    Icon {
                        Layout.leftMargin: 14
                        name: link.modelData.icon
                        color: Theme.tint
                        size: 21
                    }
                    Column {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 2
                        Label {
                            width: parent.width
                            text: link.modelData.label
                            font.weight: Font.DemiBold
                            font.pixelSize: Theme.px(14)
                        }
                        Label {
                            width: parent.width
                            color: Theme.muted
                            font.pixelSize: Theme.px(12)
                            text: {
                                const term = search.text.trim().toLowerCase();
                                const f = term && link.modelData.rows.find(r => r.label.toLowerCase().includes(term));
                                return f ? f.label : link.modelData.description;
                            }
                        }
                    }
                    Icon {
                        Layout.rightMargin: 13
                        name: "chevron-right"
                        color: link.hovered ? Theme.text : Theme.muted
                        size: 15
                    }
                }
            }
        }
    }
    Label {
        visible: page.searching && !page.results.length
        text: "No settings found"
        color: Theme.muted
        width: page.width
        height: 70
        horizontalAlignment: Text.AlignHCenter
    }
    Card {
        visible: page.active === "color"
        height: accents.height + 56
        Label {
            x: 14
            y: 8
            height: 28
            text: "Accent color"
        }
        Action {
            x: parent.width - width - 12
            y: 6
            height: 29
            objectName: "appearance-custom"
            text: "Custom…"
            onClicked: {
                page.changeColor("accent","Choose an accent color",Theme.accent);
            }
        }
        Flow {
            id: accents
            x: 11
            y: 43
            width: parent.width - 20
            spacing: page.compact ? 6 : Math.max(4, Math.floor((width - 10 * 34) / 9))
            Repeater {
                model: page.colors
                delegate: AbstractButton {
                    id: swatch
                    required property int index
                    required property var modelData
                    readonly property bool selected: Theme.accent.toString() === modelData[1]
                    width: 34
                    height: 34
                    objectName: "appearance-accent-" + index
                    Accessible.name: modelData[0]
                    Accessible.selected: selected
                    ToolTip.visible: hovered
                    ToolTip.text: modelData[0]
                    hoverEnabled: true
                    onClicked: page.setOption("accent", modelData[1])
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onClicked: mouse => menu.showAt(swatch, mouse.x, mouse.y, [
                            ["check", "Use as accent", () => swatch.clicked()],
                            ["copy", "Copy " + swatch.modelData[1], () => appActions.copyText(swatch.modelData[1])],
                            ["restore", "Use theme default", () => page.setOption("accent", page.presets[Theme.palette][2])]
                        ])
                    }
                    background: Rectangle {
                        radius: width / 2
                        color: "transparent"
                        border.width: swatch.selected || swatch.visualFocus ? 2 : 1
                        border.color: swatch.selected || swatch.visualFocus ? Theme.text : swatch.hovered ? Theme.muted : "transparent"
                        Rectangle {
                            anchors.centerIn: parent
                            width: swatch.hovered ? 28 : 26
                            height: width
                            radius: width / 2
                            color: swatch.modelData[1]
                        }
                    }
                    contentItem: Item {
                        Icon {
                            visible: swatch.selected
                            name: "check"
                            color: "white"
                            size: 16
                            anchors.centerIn: parent
                        }
                    }
                }
            }
        }
    }


    RowLayout {
        visible: page.active === "background" && (page.outputs.length > 1 || Object.keys(Theme.options.outputWallpapers || {}).length > 0)
        width: page.width
        spacing: 12
        Label { text: "Apply to"; font.weight: Font.DemiBold }
        PreferenceSelect {
            objectName: "wallpaper-output"
            Accessible.name: "Background display"
            Layout.fillWidth: true
            model: ["Shared background"].concat(page.outputs)
            currentIndex: page.outputs.indexOf(page.selectedOutput) + 1
            onActivated: index => page.targetOutput = page.outputs[index-1] || ""
        }
    }
    Label {
        width: page.width
        visible: page.active === "background" && (page.outputs.length > 1 || !!page.selectedOutput)
        wrapMode: Text.Wrap
        color: Theme.muted
        text: page.selectedOutput ? "Choose a picture or video for this display, or let it follow the shared background."
                                  : "Displays with their own background keep it when the shared background changes."
    }
    Card {
        id: wallpaper
        visible: page.active === "background"
        height: 155
        RowLayout {
            anchors.fill: parent; anchors.margins: 12; spacing: 15
            WallpaperView {
                Layout.fillWidth: true
                Layout.minimumWidth: 42
                Layout.preferredHeight: 128
                livePreview: true
                outputName: page.selectedOutput
                sample: true
            }
            Column {
                Layout.preferredWidth: page.compact ? 115 : Math.min(270,page.width * .43)
                spacing: 8
                Label {
                    width: parent.width
                    text: page.customWallpaper ? page.customWallpaper.split("/").pop() : Theme.options.wallpaperMode === 1 ? "Solid color" : Theme.options.wallpaperMode === 2 ? "Gradient" : Theme.options.wallpaper ? Theme.options.wallpaper.split("/").pop() : "Eclipse"
                    font.weight: Font.DemiBold
                }
                Action {
                    objectName: "appearance-browse"
                    text: page.compact ? "Browse…" : "Picture or video…"
                    onClicked: { browse.target = page.selectedOutput; browse.open() }
                }
                Action {
                    text: page.selectedOutput ? "Use shared" : "Use default"
                    enabled: page.selectedOutput ? !!page.customWallpaper : !!Theme.options.wallpaper || !!Theme.options.wallpaperMode
                    onClicked: page.selectedOutput ? Theme.store.setOutputWallpaper(page.selectedOutput, "") : Theme.store.setWallpaper("")
                }
            }
        }
    }
    Loader {
        width: page.width
        active: page.active === "icons"
        visible: active
        sourceComponent: IconPackPanel {}
    }
    Loader {
        width: page.width
        active: page.active === "effects"
        visible: active
        sourceComponent: CursorPicker {}
    }
    Loader {
        width: page.width
        active: page.active === "background"
        visible: active
        sourceComponent: Column {
            id: windowsGallery
            spacing: 9
            readonly property var sets: [
                {name:"Bloom", family:"bloom", still:true, variations:["light","dark"]},
                {name:"Glow", family:"glow"},
                {name:"Captured Motion", family:"captured", still:true},
                {name:"Sunrise", family:"sunrise"},
                {name:"Flow", family:"flow"}
            ]
            property int section: 0
            readonly property var group: sets[section]
            readonly property string current: page.customUrl ||
                (Theme.options.wallpaperMode === 0 ? String(Theme.store?.wallpaperUrl || "") : "")
            function revealSelection() {
                const index = sets.findIndex(s => current.includes((s.still ? "/backgrounds/" : "/motion/") + "win-" + s.family + "-"));
                if (index >= 0) section = index;
            }
            onCurrentChanged: revealSelection()
            Component.onCompleted: revealSelection()
            QuickLabel {
                width: parent.width
                text: windowsGallery.group.still ? "Windows 11  ·  Pictures" : "Windows 11  ·  Animated backgrounds"
                font.pixelSize: Theme.px(16)
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: windowsGallery.sets
                    QuickButton {
                        required property int index
                        required property var modelData
                        objectName: "win-motion-" + index
                        text: modelData.name
                        framed: true
                        primary: windowsGallery.section === index
                        Accessible.selected: primary
                        onClicked: windowsGallery.section = index
                    }
                }
            }
            DesignShelf {
                width: parent.width
                category: windowsGallery.group.still ? "picture" : "motion"
                heading: ""
                entries: {
                    const set = windowsGallery.group;
                    return (set.variations || ["1","2","3","4"]).map(v => {
                        const path = (set.still ? "backgrounds/" : "motion/") + "win-" + set.family + "-" + v;
                        return {key: Qt.resolvedUrl(path + (set.still ? ".jpg" : ".mp4")).toString(),
                                icon: Qt.resolvedUrl(path + (set.still ? ".jpg" : ".webp")),
                                name: set.name + " " + v.charAt(0).toUpperCase() + v.slice(1)};
                    });
                }
                selected: windowsGallery.current
                onPick: entry => page.selectedOutput ? Theme.store.setOutputWallpaper(page.selectedOutput,entry.key) : Theme.store.setWallpaper(entry.key)
            }
        }
    }
    Loader {
        width: page.width
        active: page.active === "background"
        visible: active
        sourceComponent: DesignShelf {
            category: "motion"
            heading: "Luma Motion  ·  Animated backgrounds"
            entries: [["eclipse-night","Eclipse Night"],["blue-bloom","Blue Bloom"],
                      ["borealis","Northern Lights"],["eclipse","Eclipse Orbit"],["solstice","Solstice Lake"],["silk","Violet Silk"]].map(pair => ({
                key: Qt.resolvedUrl("motion/"+pair[0]+".mp4").toString(),
                icon: Qt.resolvedUrl("motion/"+pair[0]+".webp"), name:pair[1]
            }))
            selected: page.customUrl || (Theme.options.wallpaperMode===0 ? String(Theme.store?.wallpaperUrl || "") : "")
            onPick: entry => page.selectedOutput ? Theme.store.setOutputWallpaper(page.selectedOutput,entry.key) : Theme.store.setWallpaper(entry.key)
        }
    }
    Loader {
        width: page.width
        active: page.active === "background"
        visible: active
        sourceComponent: BackgroundGallery { outputName: page.selectedOutput }
    }
    Loader {
        width: page.width
        active: page.active === "quickshell"
        visible: active
        sourceComponent: Column {
            spacing: 12
            QuickPanelEditor { width: parent.width }
            QuickShellPage { width: parent.width }
        }
    }
    WidgetEditor {
        id: widgets
        viewportHeight: page.viewportHeight
        visible: page.active === "widgets"
        width: page.width
        onBrowseStore: page.openGroup("store")
    }
    Loader {
        width: page.width
        active: page.active === "login"
        visible: active
        sourceComponent: LoginEditor {}
    }
    Action {
        objectName: "login-store"
        visible: page.active === "login"
        text: "Browse login styles in Store"
        onClicked: page.openGroup("store")
    }
    Label {
        width: page.width
        visible: page.active === "store" && !!page.storeError
        color: Theme.tint; wrapMode: Text.Wrap; text: page.storeError
    }
    Loader {
        id: storeLoader
        width: page.width
        height: Math.max(238,page.viewportHeight - y)
        active: page.active === "store"
        visible: active
        sourceComponent: StorePage {
            initialSection: page.storeSection
            includeThemes: true
            includeWidgets: true
            onUseWidget: spec => {
                if (widgets.addTemplate(spec)) page.openGroup("widgets");
                else page.storeError = widgets.full ? "Your desktop is full. Remove a widget before adding another." : "Could not save the widget.";
            }
            onUseTheme: index => {
                if (page.applyPreset(index)) page.home();
                else page.storeError = "Could not apply the theme.";
            }
        }
    }
    TaskbarPreview {
        visible: page.active === "taskbar"
        width: page.width
    }
    Loader {
        width: page.width
        active: page.active === "taskbar"
        visible: active
        sourceComponent: StartLogoEditor {
            onEditColor: value => page.changeColor("barStartColor", "Start logo color", value)
        }
    }
    Label {
        width: page.width
        text: page.notes[page.active] || ""
        visible: !!text
        color: Theme.muted
        wrapMode: Text.Wrap
        font.pixelSize: Theme.px(13)
    }
    Column {
        width: parent.width
        spacing: 4
        Repeater {
            model: page.current ? page.current.rows.filter(r => !r.key.startsWith("barStart") && !["barHeight","barFinish","iconPack","loginTemplate"].includes(r.key) && ["color","choice","toggle","slider","font"].includes(r.kind)) : []
            PreferenceRow {
                required property var modelData
                field: modelData
                width: page.width
                onEditColor: (key, label, value) => page.changeColor(key,label,value)
                visible: {
                    if (page.active === "background" && page.selectedOutput) return false;
                    switch (field.key) {
                    case "gradientColor": case "gradientDirection": return Theme.options.wallpaperMode === 2;
                    case "wallpaperFit": return Theme.options.wallpaperMode === 0;
                    case "loginAccent": case "loginSurface": return !Theme.options.loginFollow;
                    case "loginMotion": return !Theme.options.loginPicture && [1,2].includes(Theme.options.loginTemplate);
                    case "loginClock12": return Theme.options.loginClock;
                    case "glassFrost": case "glassRim": case "glassStrength":
                        return Theme.liquid || Theme.options.barFinish === 3 || Theme.trayFrost(Theme.options);
                    case "barHideDelay": case "barRevealDelay": return !!Theme.options.barAutoHide;
                    case "barPillWidth": case "barPillHeight": case "barPillDuration":
                        return !!Theme.options.barElastic && Theme.options.barIndicator !== 2;
                    case "pointerSize": return !!Theme.options.cursorTheme;
                    case "cursorDuration": case "cursorStrength": return !!Theme.options.cursorMode;
                    case "marqueeDuration": case "marqueeInactive": return !!Theme.options.marqueeFade;
                    case "scrollDuration": return !!Theme.options.smoothScroll;
                    case "borderWidth": case "borderAccent": return !Theme.borderless;
                    case "previewSingles": return !!Theme.options.hoverPreviews;
                    case "previewThreshold": return Theme.options.previewStyle === 2;
                    case "previewScale": return Theme.options.previewStyle !== 1 && !Theme.options.previewSizing;
                    case "previewWidth": case "previewHeight": return Theme.options.previewStyle !== 1 && Theme.options.previewSizing === 1;
                    case "previewSizing": case "previewLayout": case "previewFit": case "previewRefresh": return Theme.options.previewStyle !== 1;
                    case "filesSelectionRadius": case "filesSelectionColor": return !!Theme.options.filesItemStyle;
                    case "filesNavColor": return !!Theme.options.filesNavStyle;
                    case "filesDriveColor": case "filesDriveTrack": case "filesDriveLowColor": case "filesDriveRadius": return !!Theme.options.filesDriveStyle;
                    case "barLabelWidth": return !!Theme.options.barLabels;
                    case "barSearch": return Theme.showSearch;
                    case "barPercent": return !!Theme.options.showQuick && !!Theme.options.barBattery;
                    case "barClock": return !!Theme.options.showClock && !!Theme.options.showDate;
                    case "hoverDelay": return Theme.options.hoverPreviews;
                    case "motionSpeed": return Theme.animations;
                    case "clock12": case "clockSeconds": case "showDate": return Theme.options.showClock;
                    case "clockDateFormat": return Theme.options.showClock && Theme.options.showDate;
                    case "filesSidebarWidth": return Theme.options.filesNavigation;
                    case "toastActions": return !Theme.options.toastPrivate;
                    default: return true;
                    }
                }
            }
        }
    }
    Section {
        visible: page.active === "windows"
        text: "Title bars in other apps"
    }
    Card {
        visible: page.active === "windows"
        height: captionPanel.height + 24
        Column {
            id: captionPanel
            x: 12
            y: 12
            width: parent.width - 24
            spacing: 9
            readonly property string app: ["firefox", "gtk3", "gtk4", "code", "oss", "codium"][captionTarget.currentIndex] || ""
            readonly property bool editor: captionTarget.currentIndex >= 3
            readonly property string styleName: ["Windows", "Compact", "Traffic lights"][Theme.options.captionStyle || 0]
            property bool busy: false
            property string pending: ""
            property string result: ""
            function clear() { pending = ""; result = ""; }
            onAppChanged: clear()
            onStyleNameChanged: clear()
            Connections {
                target: Theme.store
                function onAppCaptionsDone(message) {
                    captionPanel.result = message
                    captionPanel.busy = false
                }
            }
            PreferenceSelect {
                id: captionTarget
                objectName: "caption-target"
                Accessible.name: "Choose an application"
                width: parent.width
                enabled: !captionPanel.busy
                model: ["Firefox", "GTK 3 apps", "GTK 4 and libadwaita", "Visual Studio Code", "Code - OSS", "VSCodium"]
            }
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                font.pixelSize: Theme.px(13)
                color: Theme.muted
                text: captionPanel.editor
                    ? "Close the editor first. Use its native title bar setting so Luma can draw the controls. This affects your user settings across desktops."
                    : (captionPanel.app === "firefox"
                        ? "Close Firefox first. This enables custom stylesheets in the default profile. Removing the style keeps that preference enabled."
                        : "Overrides only window buttons in your user GTK stylesheet. Reopen apps to see the change.")
                      + " Applies " + captionPanel.styleName + " on all desktops. The app keeps its button positions."
            }
            Flow {
                width: parent.width
                spacing: 7
                enabled: !captionPanel.busy && !!captionPanel.app
                Action {
                    objectName: "caption-apply"
                    visible: !captionPanel.pending
                    text: captionPanel.editor ? "Use native title bar" : "Apply button style"
                    onClicked: { captionPanel.clear(); captionPanel.pending = "apply"; }
                }
                Action {
                    visible: !captionPanel.pending
                    objectName: "caption-remove"
                    text: "Remove Luma style"
                    onClicked: { captionPanel.clear(); captionPanel.pending = "remove"; }
                }
                Action {
                    visible: !!captionPanel.pending
                    selected: true
                    text: captionPanel.pending === "remove" ? "Confirm removal" : "Confirm change"
                    onClicked: {
                        captionPanel.busy = Theme.store.setAppCaptions(captionPanel.app, captionPanel.pending === "remove")
                        captionPanel.pending = ""
                        if (!captionPanel.busy) captionPanel.result = "A change is already in progress."
                    }
                }
                Action {
                    visible: !!captionPanel.pending
                    text: "Cancel"
                    onClicked: captionPanel.clear()
                }
            }
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                font.pixelSize: Theme.px(13)
                visible: !!text
                color: Theme.tint
                text: captionPanel.busy ? "Updating title bars…" : captionPanel.result
            }
        }
    }
    Loader {
        active: page.active === "keys" || page.active === "profiles"
        visible: active
        width: page.width
        source: page.active === "keys" ? "ShortcutEditor.qml" : "ProfileManager.qml"
    }
    Section {
        visible: fontCard.visible
        text: "Fonts"
    }
    Card {
        id: fontCard
        visible: page.active === "fonts" && typeof lumaFonts !== "undefined"
        height: fontStack.height + 24
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onClicked: mouse => menu.showAt(fontCard, mouse.x, mouse.y, [
                ["folder", "Import fonts…", () => fonts.open()],
                ["copy", "Copy font names", () => appActions.copyText(lumaFonts.uiFamily + "\n" + lumaFonts.monoFamily)]
            ])
        }
        Column {
            id: fontStack
            x: 14
            y: 12
            width: parent.width - 28
            spacing: 7
            RowLayout {
                width: parent.width
                Column {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 3
                    Label {
                        objectName: "font-current"
                        width: parent.width
                        text: Theme.fontFamily
                        font.weight: Font.DemiBold
                        font.pixelSize: Theme.px(16)
                    }
                    Label {
                        width: parent.width
                        text: fontCard.visible ? lumaFonts.monoFamily : ""
                        font.family: text || Theme.fontFamily
                        color: Theme.muted
                        font.pixelSize: Theme.px(13)
                    }
                }
                Action {
                    objectName: "font-import"
                    text: page.compact ? "Import…" : "Import fonts…"
                    onClicked: fonts.open()
                }
            }
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                text: "Add your licensed Segoe UI and Consolas files (.ttf or .otf)."
                font.pixelSize: Theme.px(13)
                color: Theme.muted
            }
            Label {
                id: fontStatus
                visible: !!text
                width: parent.width
                wrapMode: Text.Wrap
                font.pixelSize: Theme.px(13)
                color: Theme.tint
            }
        }
    }
}
