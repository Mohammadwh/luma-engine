pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: editor
    objectName: "widget-editor"
    spacing: 10
    property real viewportHeight: 650
    readonly property bool split: width >= Math.max(900,Theme.px(865))
    function find() { findWidget.forceActiveFocus(); findWidget.selectAll(); }
    onResultsChanged: if (wheel && shelf) {
        wheel.stop();
        shelf.cancelFlick();
        shelf.contentY = 0;
    }
    signal browseStore()
    property int filterIndex: 0
    readonly property var kinds: WidgetCatalog.kinds
    readonly property var titles: WidgetCatalog.names
    readonly property var results: {
        const phrase = findWidget.text.trim().toLowerCase().replace(/\u200c/g," ");
        return WidgetCatalog.entries.filter(entry =>
            (!filterIndex || entry.group === filterIndex-1) &&
            (!phrase || [entry.name,entry.kind,entry.aliases,entry.description].join(" ").toLowerCase().includes(phrase)));
    }
    readonly property var entries: Array.from(Theme.options.desktopWidgets || [])
    readonly property var styles: ["Glass","Surface","Minimal"]
    property int current: 0
    readonly property int selected: Math.max(0,Math.min(current,entries.length - 1))
    readonly property var active: entries[selected] || null
    readonly property var optionsSpec: WidgetCatalog.resolved(active)
    readonly property bool full: entries.length >= 16
    readonly property bool narrow: width < 490
    readonly property int edge: Theme.barEdge
    readonly property int bar: Theme.options.barHeight ?? 48

    function save(list,slot) {
        if (!Theme.store || !Theme.store.apply({desktopWidgets:list})) return false;
        current = Math.max(0,slot);
        return true;
    }
    // Search from the top right to leave room for the desktop file column.
    function vacant(spec) {
        const placed = entries.map(e=>canvas.position(e));
        let best = {x: .97,y:.04}, score = Infinity;
        for (let col=0;col<=10;++col) {
            for (let row=0;row<=12;++row) {
                const p = {x:.97-col*.094, y:.04+row*.076};
                const r = canvas.position(Object.assign({},spec,p));
                let overlap = 0;
                for (const b of placed) {
                    const dx = Math.min(r.x+r.width,b.x+b.width)-Math.max(r.x,b.x)+18;
                    const dy = Math.min(r.y+r.height,b.y+b.height)-Math.max(r.y,b.y)+18;
                    overlap += Math.max(0,dx)*Math.max(0,dy);
                }
                if (!overlap) return p;
                if (overlap < score) { score = overlap; best = p; }
            }
        }
        return best;
    }
    function addTemplate(spec) {
        if (!spec || !kinds.includes(spec.kind) || full) return false;
        if (spec.kind.startsWith("eq_") || WidgetCatalog.byKey[spec.kind]?.base === "dial")
            spec = Object.assign({style:2},spec);
        if (spec.kind === "goodnight" || spec.kind === "ryoku_clock") spec = Object.assign({scale:75,x:.5,y:.08,style:2},spec);
        if (spec.kind === "waveform" || spec.kind === "eq_line") spec = Object.assign({x:.52,y:.94,style:2},spec);
        const style = typeof spec.style === "string" ? ["glass","surface","minimal"].indexOf(spec.style) : spec.style;
        const item = {kind:spec.kind, style:style >= 0 ? style : 0,
                      color:spec.color || "", scale:spec.scale || 100, text:spec.text || ""};
        if (["nothing","mirrored"].includes(spec.design)) item.design = spec.design;
        const pos = vacant(item);
        item.x = spec.x ?? pos.x;
        item.y = spec.y ?? pos.y;
        return save(entries.concat([item]), entries.length);
    }
    function modify(patch) {
        if (!active) return;
        const list = entries.slice();
        // Preserve placement and finish, never carry private fields between types.
        const base = patch.kind ? {x:active.x,y:active.y,scale:active.scale,style:active.style,color:active.color} : active;
        list[selected] = Object.assign({},base,patch);
        save(list,selected);
    }
    function remove() {
        const list = entries.slice();
        list.splice(selected,1);
        save(list,Math.min(selected,list.length-1));
    }
    function nudge(dx,dy) {
        if (!active) return;
        modify({x:Math.max(0,Math.min(1,active.x+dx)), y:Math.max(0,Math.min(1,active.y+dy))});
    }
    GridLayout {
        width: parent.width
        columns: editor.narrow ? 2 : 3
        columnSpacing: 7
        rowSpacing: 7
        TextField {
            id: findWidget
            objectName: "widget-search"
            Layout.columnSpan: editor.narrow ? 2 : 1
            Layout.fillWidth: true
            Layout.minimumWidth: 70
            Layout.preferredHeight: 35
            leftPadding: 34; rightPadding: 30
            font.family: Theme.fontFamily
            font.pixelSize: Theme.px(14)
            color: Theme.text
            placeholderText: "Find a widget"
            placeholderTextColor: Theme.muted
            selectByMouse: true
            maximumLength: 100
            selectionColor: Theme.selection
            Keys.onEscapePressed: clear()
            background: Rectangle {
                radius: 7
                color: "#10ffffff"
                border.color: findWidget.activeFocus ? Theme.tint : Theme.line
            }
            Icon { name: "search"; size: 16; x: 10; anchors.verticalCenter: parent.verticalCenter }
            QuickButton {
                glyph: "x"; text: "Clear search"
                visible: !!findWidget.text
                iconSize: 13; width: 28; height: 28
                anchors.right: parent.right; anchors.rightMargin: 3
                anchors.verticalCenter: parent.verticalCenter
                onClicked: findWidget.clear()
            }
        }
        PreferenceSelect {
            objectName: "widget-category"
            Accessible.name: "Widget category"
            Layout.preferredWidth: Theme.px(185)
            Layout.fillWidth: editor.narrow
            Layout.minimumWidth: 72
            model: ["All widgets  (" + WidgetCatalog.entries.length + ")"].concat(WidgetCatalog.groups)
            currentIndex: editor.filterIndex
            onActivated: index => editor.filterIndex = index
        }
        QuickButton {
            objectName: "widget-store"
            text: "Browse Store"
            framed: true
            primary: true
            enabled: !editor.full
            onClicked: editor.browseStore()
        }
    }
    // The catalog scrolls independently so a selection never displaces the
    // desktop while choosing another card or narrowing the search.
    Item {
        width: parent.width
        height: editor.split ? Math.max(library.height,workspace.height) : workspace.y + workspace.height
        Rectangle {
            id: library
            objectName: "widget-library"
            width: editor.split ? Math.min(650,Math.round(parent.width*.41)) : parent.width
            height: editor.split ? Math.max(405,Math.min(842,editor.viewportHeight-103)) : header.height + choices.rowHeight + 36
            radius: 12
            color: "#09ffffff"
            border.color: Theme.line
            RowLayout {
                id: header
                x: 14; y: 10; height: 26; width: parent.width-28
                Icon { name: "grid"; size: 17; color: Theme.tint }
                QuickLabel {
                    text: "Add widgets"
                    font.pixelSize: Theme.px(15)
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
                QuickLabel {
                    text: editor.results.length + (editor.results.length === 1 ? " result" : " results")
                    font.pixelSize: Theme.px(12)
                    color: Theme.muted
                }
                QuickButton {
                    objectName: "widget-library-clear"
                    visible: !!editor.filterIndex || !!findWidget.text
                    text: "Clear filters"; glyph: "x"; iconSize: 14
                    Layout.preferredHeight: 24; Layout.preferredWidth: 26
                    onClicked: { findWidget.clear(); editor.filterIndex=0; }
                }
            }
            Flickable {
                id: shelf
                objectName: "widget-gallery"
                anchors.top: header.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                clip: true
                contentWidth: width
                contentHeight: choices.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.VerticalFlick
                ScrollBar.vertical: ScrollBar {
                    width: 7
                    policy: shelf.contentHeight > shelf.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    contentItem: Rectangle {
                        implicitWidth: 4; implicitHeight: 22; radius: 2
                        color: Qt.alpha(Theme.tint,.65)
                    }
                }
                SmoothWheel { id: wheel; view: shelf; step: choices.rowHeight+8 }
                Grid {
                    id: choices
                    objectName: "appearance-desktopWidgets"
                    width: parent.width-11
                    columns: Math.max(1,Math.floor((width+8)/Math.max(145,Theme.px(156))))
                    readonly property real cardWidth: Math.floor((width+8)/columns)-8
                    readonly property int artHeight: Math.round(Math.min(editor.split ? 108 : 82,cardWidth*.54))
                    readonly property int rowHeight: artHeight + Theme.px(52) + 10
                    spacing: 8
                    Repeater {
                        model: editor.visible ? editor.results : []
                        delegate: AbstractButton {
                            id: add
                            required property var modelData
                            objectName: "widget-add-" + modelData.kind
                            text: modelData.name
                            readonly property bool inUse: editor.entries.some(e => e.kind === modelData.kind)
                            readonly property bool hot: hovered || visualFocus
                            Accessible.name: "Add " + text
                            Accessible.description: modelData.description
                            ToolTip.visible: hovered
                            ToolTip.delay: 650
                            ToolTip.text: text + " · " + modelData.description
                            activeFocusOnTab: true
                            width: choices.cardWidth
                            height: choices.rowHeight
                            enabled: !editor.full
                            hoverEnabled: true
                            opacity: enabled ? 1 : .55
                            onClicked: editor.addTemplate({kind:modelData.kind})
                            Keys.onReturnPressed: clicked()
                            onVisualFocusChanged: if (visualFocus) {
                                wheel.stop();
                                if (y < shelf.contentY) shelf.contentY = y;
                                else if (y + height > shelf.contentY + shelf.height)
                                    shelf.contentY = y + height - shelf.height;
                            }
                            background: Rectangle {
                                radius: 10
                                color: add.down ? Theme.selection : add.hot ? Qt.tint(Theme.panel,Theme.hover) : Theme.panel
                                border.color: add.hot ? Theme.tint : Theme.line
                                Behavior on color { ColorAnimation { duration: Theme.ms(125) } }
                            }
                            contentItem: Item {
                                Rectangle {
                                    id: art
                                    x: 6; y: 6; width: parent.width - 12; height: choices.artHeight
                                    radius: 7
                                    gradient: Gradient {
                                        orientation: Gradient.Horizontal
                                        GradientStop { position: 0; color: Qt.tint(Theme.base,Qt.alpha(Theme.accent,.24)) }
                                        GradientStop { position: 1; color: Theme.base }
                                    }
                                    Loader {
                                        anchors.fill: parent
                                        active: editor.visible && add.y + add.height > shelf.contentY - 8 &&
                                                add.y < shelf.contentY + shelf.height + 8
                                        sourceComponent: Item {
                                            WidgetFace {
                                                preview: true
                                                spec: ({kind:add.modelData.kind,style:2})
                                                anchors.centerIn: parent
                                                scale: Math.min((parent.width-8)/width,(parent.height-4)/height)
                                            }
                                        }
                                    }
                                }
                                Column {
                                    x: 10; y: art.y + art.height + 6
                                    width: parent.width - 47
                                    spacing: 1
                                    QuickLabel {
                                        width: parent.width; text: add.text
                                        font.weight: Font.DemiBold; font.pixelSize: Theme.px(13)
                                        fontSizeMode: Text.HorizontalFit
                                        minimumPixelSize: Theme.px(11)
                                    }
                                    QuickLabel {
                                        width: parent.width
                                        text: WidgetCatalog.groups[add.modelData.group]
                                        color: Theme.muted
                                        font.pixelSize: Theme.px(11)
                                    }
                                }
                                Rectangle {
                                    x: parent.width-33; y: art.y + art.height + 10
                                    width: 24; height: width; radius: 12
                                    color: add.hot ? Theme.tint : Qt.alpha(Theme.tint,.13)
                                    Icon {
                                        anchors.centerIn: parent
                                        name: add.inUse && !add.hot ? "check" : "plus"
                                        size: 14; stroke: 2
                                        color: add.hot ? Theme.tintInk : Theme.tint
                                    }
                                }
                            }
                        }
                    }
                }
            }
            QuickLabel {
                anchors.centerIn: shelf
                visible: !editor.results.length
                text: "No widgets found. Try a different name or clear the filters."
                color: Theme.muted
                width: shelf.width-24
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
        }
        Column {
            id: workspace
            x: editor.split ? library.width+12 : 0
            y: editor.split ? 0 : library.height+10
            width: parent.width-x
            spacing: 9
            Rectangle {
                id: frame
                width: parent.width
                height: stage.height + helper.height + 70
                radius: 12
                color: "#09ffffff"
                border.color: Theme.line
                RowLayout {
                    x: 14; y: 10; width: parent.width-28; height: 26
                    Icon { name: "monitor"; size: 17; color: Theme.tint }
                    QuickLabel {
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: "Desktop layout"
                        font.weight: Font.DemiBold
                        font.pixelSize: Theme.px(15)
                    }
                    QuickLabel {
                        text: editor.entries.length + " / 16"
                        color: editor.full ? Theme.text : Theme.tint
                        font.pixelSize: Theme.px(13)
                    }
                }
                Rectangle {
                    id: stage
                    x: Math.round((parent.width-width)/2)
                    y: 46
                    width: Math.max(0,Math.min(parent.width-24,Math.round(maxHeight * screenBox.width / screenBox.height)+6))
                    readonly property real maxHeight: editor.split ? Math.max(246,editor.viewportHeight-400) : 250
                    height: Math.max(135,Math.min(maxHeight,Math.round((width-6) * screenBox.height / screenBox.width))) + 6
                    color: "#0b0c13"
                    radius: 9
                    activeFocusOnTab: !!editor.active
                    Accessible.name: "Widget layout. Use arrow keys to move the selected widget."
                    Keys.onLeftPressed: editor.nudge(-.01,0)
                    Keys.onRightPressed: editor.nudge(.01,0)
                    Keys.onUpPressed: editor.nudge(0,-.01)
                    Keys.onDownPressed: editor.nudge(0,.01)
                    Keys.onDeletePressed: if (editor.active) editor.remove()
                    Item {
                        id: screenBox
                        objectName: "widget-screen"
                        width: Math.max(320,Screen.width)
                        height: Math.max(240,Screen.height)
                        scale: Math.max(0,Math.min((stage.width - 6)/width, (stage.height - 6)/height))
                        anchors.centerIn: parent
                        clip: true
                        WallpaperView { anchors.fill: parent; sample:true }
                        Rectangle {
                            width: editor.edge >= 2 ? editor.bar : parent.width
                            height: editor.edge < 2 ? editor.bar : parent.height
                            y: editor.edge === 0 ? parent.height-height : 0
                            x: editor.edge === 3 ? parent.width-width : 0
                            color: Theme.taskbarGlass
                            border.color: Theme.line
                            Row {
                                rotation: editor.edge >= 2 ? 90 : 0
                                anchors.centerIn: parent
                                spacing: 16
                                Repeater {
                                    model: ["folder","terminal","photos","gear"]
                                    Image {
                                        required property string modelData
                                        source: Theme.icon(modelData)
                                        width: Math.min(editor.bar-12,34); height:width
                                        sourceSize: Qt.size(42,42)
                                        rotation: editor.edge >= 2 ? -90 : 0
                                    }
                                }
                            }
                        }
                        WidgetLayer {
                            id: canvas
                            editing: true
                            items: editor.entries
                            selected: editor.selected
                            onPicked: slot => { editor.current = slot; stage.forceActiveFocus(); }
                            onMoved: (slot,u,v) => { if (editor.selected === slot) editor.modify({x:u,y:v}); }
                        }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: !editor.active
                        width: Math.min(parent.width-28,342)
                        height: prompt.implicitHeight+30
                        radius: 12
                        color: Qt.alpha(Theme.panel,.9)
                        border.color: Theme.line
                        QuickLabel {
                            id: prompt
                            width: parent.width-20
                            anchors.centerIn: parent
                            text: "Select a widget to add it to your desktop."
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                        }
                    }
                    border.color: activeFocus ? Theme.tint : Theme.line
                }
                QuickLabel {
                    id: helper
                    x: 14; y: stage.y + stage.height + 8
                    width: parent.width-28
                    font.pixelSize: Theme.px(12)
                    color: Theme.muted
                    wrapMode: Text.Wrap
                    text: editor.full ? "All 16 slots are in use. Remove a widget to add another."
                        : "Drag a card or use the arrow keys to position it. Desktop widgets are display-only. Edit them here."
                }
            }
            Rectangle {
                width: parent.width
                radius: 12
                color: "#09ffffff"
                border.color: Theme.line
                visible: !!editor.active
                height: inspector.implicitHeight + 24
                Column {
                    id: inspector
                    x: 12; y: 12; width: parent.width-24
                    spacing: 9
                    readonly property bool compact: width < Theme.px(470)
                    RowLayout {
                        width: parent.width
                        spacing: 8
                        Icon {
                            name: WidgetCatalog.entries[editor.kinds.indexOf(editor.active?.kind)]?.icon || "grid"
                            size: 19; color: Theme.tint
                        }
                        QuickLabel {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            text: "Edit widget"
                            font.pixelSize: Theme.px(15)
                            font.weight: Font.DemiBold
                        }
                        QuickButton {
                            objectName: "widget-center"
                            text: "Center"
                            hint: "Center the selected widget"
                            framed: true
                            onClicked: editor.modify({x:.5,y:.5})
                        }
                        QuickButton {
                            objectName: "widget-remove"
                            glyph: "trash"
                            text: "Remove"
                            framed: true
                            onClicked: editor.remove()
                        }
                    }
                    GridLayout {
                        width: parent.width
                        visible: !!editor.active
                        columns: inspector.compact ? 2 : 3
                        columnSpacing: 8
                        rowSpacing: 7
                        PreferenceSelect {
                            objectName: "widget-selected"
                            Layout.columnSpan: inspector.compact ? 2 : 1
                            Accessible.name: "Select widget"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 65
                            model: editor.entries.map((e,i) => (i+1) + " · " + editor.titles[editor.kinds.indexOf(e.kind)])
                            currentIndex: editor.selected
                            onActivated: index => editor.current = index
                        }
                        PreferenceSelect {
                            objectName: "widget-replace"
                            Accessible.name: "Replace selected widget"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 65
                            model: editor.titles
                            currentIndex: editor.kinds.indexOf(editor.active?.kind)
                            displayText: "Replace…"
                            onActivated: index => {
                                if (editor.active && (editor.active.design || editor.active.kind !== editor.kinds[index]))
                                    editor.modify({kind:editor.kinds[index],text:""});
                            }
                        }
                        PreferenceSelect {
                            objectName: "widget-style"
                            Accessible.name: "Widget finish"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 65
                            model: editor.styles
                            currentIndex: editor.active?.style ?? 0
                            onActivated: index => editor.modify({style:index})
                        }
                    }
                    GridLayout {
                        visible: !!editor.active
                        width: parent.width
                        columns: inspector.compact ? 2 : 4
                        columnSpacing: 9
                        QuickLabel {
                            id: scaleLabel
                            text: "Size  " + Math.round(sizeSlider.value) + "%"
                            Layout.preferredWidth: Theme.px(76)
                        }
                        QuickSlider {
                            id: sizeSlider
                            objectName: "widget-size"
                            Accessible.name: "Widget size"
                            from: 65
                            to: 170
                            Layout.fillWidth: true
                            Layout.minimumWidth: 58
                            reading: editor.active?.scale ?? 100
                            onCommit: percent => editor.modify({scale:percent})
                        }
                        QuickButton {
                            objectName: "widget-color"
                            text: "Color…"
                            framed: true
                            width: 108
                            Layout.preferredWidth: 108
                            Layout.fillWidth: inspector.compact
                            onClicked: {
                                picker.selectedColor = editor.active.color || Theme.accent;
                                picker.open();
                            }
                            contentItem: Row {
                                spacing: 7
                                leftPadding: 9
                                Rectangle {
                                    color: editor.active?.color || Theme.accent
                                    width: 19; height: width; radius: width/2
                                    anchors.verticalCenter: parent.verticalCenter
                                    border.color: Theme.line
                                }
                                QuickLabel {
                                    text:"Color…"
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                        QuickButton {
                            text: "Use theme"
                            enabled: !!editor.active?.color
                            framed:true
                            Layout.fillWidth: inspector.compact
                            onClicked: editor.modify({color:""})
                        }
                    }
                    TextField {
                        id: note
                        objectName: "widget-text"
                        readonly property bool effect: !!editor.optionsSpec.faceId?.startsWith("easyeffects_preset")
                        visible: editor.optionsSpec.kind === "text" || effect
                        width: parent.width
                        height: 39
                        maximumLength: 120
                        placeholderText: effect ? "EasyEffects preset name" : "Write a note for your desktop"
                        text: editor.active?.text || ""
                        color: Theme.text
                        placeholderTextColor: Theme.muted
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.px(14)
                        leftPadding: 12
                        rightPadding: 12
                        selectByMouse:true
                        background: Rectangle {
                            color: Theme.panel; radius: 6
                            border.color: note.activeFocus ? Theme.tint : Theme.line
                        }
                        onEditingFinished: if (visible && editor.active && text !== editor.active.text) editor.modify({text:text})
                    }
                    Loader {
                        width: parent.width
                        visible: active && height > 0
                        readonly property string family: editor.optionsSpec.kind === "action" ? "Action" : WidgetCatalog.family(editor.active?.kind)
                        active: !!family
                        sourceComponent: ({Action: actionOptions, Capture: captureOptions, Media: mediaOptions, Photo: photoOptions, System: systemOptions, Planner: plannerOptions, Decor: decorOptions, Feed: feedOptions})[family] || null
                    }
                }
            }
        }
    }
    // The inspector's Loader is shared by every action card. Keep one window
    // per service so switching cards cannot reopen an unrelated private panel.
    readonly property var panels: ({})
    Component { id: chatWindow; ChatSidebar {} }
    Component { id: mailWindow; WidgetInbox {} }
    Component { id: effectWindow; EffectPresets {} }
    function openPanel(name, factory, provider, quick) {
        if (!provider) return
        if (!panels[name]) {
            const properties = {provider:provider,transientParent:null,objectName:"widget-panel-" + name}
            if (name === "effects") properties.quick = quick
            const win = factory.createObject(editor,properties)
            if (!win) return
            panels[name] = win
            win.closing.connect(function() {
                delete editor.panels[name]
                win.destroy()
            })
            win.show()
            if (name === "mail") win.refresh()
        }
        panels[name].showNormal()
        panels[name].requestActivate()
    }
    Component {
        id: actionOptions
        Column {
            id: actionSettings
            spacing: 8
            readonly property string key: editor.optionsSpec.faceId || ""
            readonly property var quick: typeof controls !== "undefined" ? controls : null
            readonly property var provider: typeof widgetData !== "undefined" ? widgetData : null
            readonly property bool effects: key === "easy_effects_pill" || key.startsWith("easyeffects_")
            readonly property bool launcher: ["search_pill","android_search_bar"].includes(key)
            readonly property bool capture: key === "screen_record_pill"
            readonly property bool quickPanel: key === "quick_actions"
            readonly property bool mail: key.startsWith("email_inbox")
            readonly property bool chat: key === "ai_chat"
            readonly property bool toggler: ["wifi_pill","bluetooth_pill","mic_pill","volume_mute_pill","dark_mode_pill"].includes(key)
            QuickLabel {
                visible: actionSettings.launcher || actionSettings.capture || actionSettings.quickPanel
                width: parent.width
                wrapMode: Text.Wrap
                color: Theme.muted
                text: actionSettings.launcher ? "This widget is display-only. Open Start to search apps."
                    : actionSettings.capture ? "This widget shows recording status. Use Print to open the capture tools."
                    : "Open Quick settings from the taskbar to manage your device."
            }
            RowLayout {
                width: parent.width
                visible: actionSettings.toggler || actionSettings.mail || actionSettings.chat || actionSettings.effects
                QuickButton {
                    objectName: "widget-action-run"
                    visible: actionSettings.toggler || actionSettings.mail || actionSettings.chat || actionSettings.effects
                    Layout.fillWidth: true
                    text: {
                        switch (actionSettings.key) {
                        case "wifi_pill": return actionSettings.quick?.wifi ? "Turn Wi-Fi off" : "Turn Wi-Fi on"
                        case "bluetooth_pill": return actionSettings.quick?.bluetooth ? "Turn Bluetooth off" : "Turn Bluetooth on"
                        case "mic_pill": return actionSettings.quick?.audio?.micMuted ? "Unmute microphone" : "Mute microphone"
                        case "volume_mute_pill": return actionSettings.quick?.muted ? "Unmute sound" : "Mute sound"
                        case "dark_mode_pill": return "Toggle app theme"
                        case "ai_chat": return "Open assistant"
                        case "easy_effects_pill": return "Toggle bypass"
                        default: return actionSettings.mail ? "Open inbox" : editor.optionsSpec.text ? "Apply preset" : "Manage presets"
                        }
                    }
                    enabled: actionSettings.toggler ? !!actionSettings.quick && !actionSettings.quick.busy
                        : actionSettings.effects ? !!actionSettings.quick?.hasTool("effects") : !!actionSettings.provider
                    framed: true
                    onClicked: {
                        const q = actionSettings.quick
                        switch (actionSettings.key) {
                        case "wifi_pill": q?.toggle("wifi"); break
                        case "bluetooth_pill": q?.toggle("bluetooth"); break
                        case "mic_pill": q?.audio?.toggleMic(); break
                        case "volume_mute_pill": q?.toggle("muted"); break
                        case "dark_mode_pill": q?.toggle("app-scheme"); break
                        case "ai_chat": editor.openPanel("chat",chatWindow,actionSettings.provider); break
                        case "email_inbox": case "email_inbox_2x1": editor.openPanel("mail",mailWindow,actionSettings.provider); break
                        case "easy_effects_pill": q?.openTool("effects-toggle"); break
                        default: if (editor.optionsSpec.text) q?.loadEffect(editor.optionsSpec.text); else editor.openPanel("effects",effectWindow,actionSettings.provider,actionSettings.quick)
                        }
                    }
                }
                QuickButton {
                    text: "Presets"
                    visible: actionSettings.effects && (actionSettings.key === "easy_effects_pill" || !!editor.optionsSpec.text)
                    enabled: !!actionSettings.quick?.hasTool("effects") && !!actionSettings.provider
                    framed: true
                    onClicked: editor.openPanel("effects",effectWindow,actionSettings.provider,actionSettings.quick)
                }
            }
        }
    }
    Component {
        id: captureOptions
        CaptureOptions { spec: editor.optionsSpec }
    }
    Component {
        id: mediaOptions
        MediaOptions { spec: editor.optionsSpec }
    }
    Component {
        id: photoOptions
        Column {
            spacing: 8
            PhotoOptions {
                width: parent.width
                spec: editor.optionsSpec
                onPatch: changes => editor.modify(changes)
            }
            FeedOptions {
                width: parent.width
                visible: ["photo_weather_2x1","photo_minimal_temp_2x1"].includes(editor.optionsSpec.faceId)
                spec: ({kind:"weather",text:editor.active?.city || ""})
                onPatch: changes => editor.modify({city:changes.text})
            }
        }
    }
    Component {
        id: systemOptions
        SystemOptions {
            spec: editor.optionsSpec
            onPatch: changes => editor.modify(changes)
        }
    }
    Component {
        id: plannerOptions
        PlannerOptions {
            spec: WidgetCatalog.plannerSpec(editor.optionsSpec)
            onPatch: changes => editor.modify(changes)
        }
    }
    Component {
        id: decorOptions
        DecorOptions {
            spec: editor.optionsSpec
            onPatch: changes => editor.modify(changes)
        }
    }
    Component {
        id: feedOptions
        FeedOptions {
            spec: editor.optionsSpec
            onPatch: changes => editor.modify(changes)
        }
    }
    AccentDialog {
        id: picker
        objectName: "widget-color-dialog"
        title: "Widget color"
        onAccepted: editor.modify({color:selectedColor.toString()})
    }
}
