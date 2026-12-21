pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Item {
    id: shellBar
    property var hintLayer: null
    property Item hintOwner: null
    readonly property string hintLabel: hintOwner?.wantsHint ? hintOwner.tip : ""
    onHintLabelChanged: {
        if (hintLayer) hintLayer.showHint(hintLabel, hintLabel ? bar.along(hintOwner, hintOwner.width/2) : 0);
    }
    readonly property int screenEdge: Theme.options.barEdge ?? (Theme.options.barTop ? 1 : 0)
    readonly property bool vertical: screenEdge >= 2
    readonly property alias iconSize: bar.iconSize
    readonly property alias timeFormat: bar.timeFormat
    readonly property alias previews: bar.previews
    readonly property alias hoveringTray: bar.trayVisible
    implicitHeight: vertical ? Screen.height : (Theme.options.barHeight ?? 48)
    implicitWidth: vertical ? (Theme.options.barHeight ?? 48) : Screen.width

    // The rail's x axis always points along the screen edge, including in
    // portrait mode. Orient the glyphs back towards the user independently.
    Item {
    id: bar
    readonly property bool vertical: shellBar.vertical
    anchors.centerIn: parent
    width: vertical ? parent.height : parent.width
    height: Math.max(40, vertical ? parent.width : parent.height)
    rotation: vertical ? 90 : 0
    readonly property int shape: Theme.options.barShape ?? 0
    readonly property int finish: Theme.gaming ? 0 : (Theme.options.barFinish ?? 0)
    readonly property int startStyle: Theme.options.barStart ?? 0
    readonly property int stroke: Theme.options.barStroke ?? 0
    readonly property int buttonRadius: Theme.options.barButtonRadius ?? 7
    readonly property bool finder: !!Theme.options.barFinder
    readonly property color ink: Theme.options.barInk || Theme.text
    readonly property color mutedInk: Theme.options.barInk ? Qt.alpha(ink, .72) : Theme.muted
    readonly property color activeFill: Theme.options.barActiveColor || Theme.selection
    readonly property color accent: Theme.options.barPillColor || Theme.tint
    readonly property var currentApp: Array.from(desk.tasks).find(t => t.active) || null
    readonly property bool reveal: !!Theme.options.barTrayHover
    readonly property bool trayVisible: !reveal || trayArea.hovered || linger.running || desk.recordingState > 0
                                        || ["tray","quick","calendar","notifications","context"].includes(desk.popup)
    function along(item, x) {
        return Math.round(item.mapToItem(bar, x, 0).x);
    }
    // Floating margins live inside the reserved area. Keep the entire last
    // pixel clickable even with the floating appearance enabled.
    readonly property int inset: Math.min(Theme.options.barMargin ?? 0, Math.max(0, (height - 40) / 2))
    readonly property int sideInset: width < 580 ? 0 : Math.min(40, 2 * (Theme.options.barMargin ?? 0))
    readonly property int innerHeight: height - 2 * inset
    component Segment: Rectangle {
        id: segment
        property bool tile: false
        radius: Math.min(height / 2, tile ? bar.buttonRadius : (Theme.options.barRadius ?? 0))
        readonly property bool glassy: bar.finish === 3 || Theme.liquid
        color: glassy ? Qt.alpha(Theme.barColor,Theme.contrast ? .95 : .27 * ((Theme.options.barOpacity ?? 98)/100)) : Theme.taskbarGlass
        border.width: bar.stroke || (glassy ? 0 : radius || bar.inset ? 1 : 0)
        border.color: bar.stroke ? Qt.alpha(bar.ink, bar.finish === 4 ? .52 : .27) : Theme.line
        GlassPane {
            forced: bar.finish === 3
            surface: Theme.barColor
            opacity: Theme.contrast ? .98 : (Theme.options.barOpacity ?? 98) / 100
        }
        Rectangle {
            visible: !segment.glassy && bar.finish > 0
            anchors.fill: parent
            radius: segment.radius
            opacity: (Theme.options.barOpacity ?? 98)/100
            gradient: Gradient {
                GradientStop { position: 0; color: ["transparent","#28ffffff","#6cffffff","#23ffffff","#8dffffff"][bar.finish] }
                GradientStop { position: .47; color: bar.finish === 2 ? "#28ffffff" : bar.finish === 3 ? Qt.alpha(bar.accent,.11) : "transparent" }
                GradientStop { position: .50; color: bar.finish === 2 ? "#40000000" : bar.finish === 3 ? Qt.alpha(bar.accent,.10) : "transparent" }
                GradientStop { position: 1; color: [ "transparent","#24000000","#0cffffff","#16ffffff","#85000000" ][bar.finish] }
            }
        }
    }
    readonly property int surfaceStart: bar.shape === 0 || bar.shape === 4 ? bar.sideInset : Math.max(0,strip.x-5)
    Segment {
        id: barSurface
        objectName: "bar-surface"
        visible: bar.shape <= 2
        x: bar.surfaceStart
        y: bar.inset
        width: bar.shape === 0 ? parent.width - x*2 : bar.shape === 1 ? strip.width+10 : Math.max(0,pins.x - strip.spacing + 7)
        height: bar.innerHeight
    }
    Segment {
        objectName: "bar-app-island"
        visible: bar.shape === 2 && pins.width > 0
        x: strip.x + pins.x - 2
        y: bar.inset
        width: pins.width + 4
        height: bar.innerHeight
    }
    Segment {
        visible: (bar.shape === 1 || bar.shape === 2) && tray.width > 0 && bar.trayVisible
        x: tray.x - 3
        y: bar.inset
        width: Math.max(0,parent.width - bar.sideInset - x)
        height: bar.innerHeight
    }
    readonly property bool compact: width < 1040
    readonly property bool atTop: shellBar.screenEdge === 1 || shellBar.screenEdge === 3
    readonly property bool previews: Theme.options.hoverPreviews ?? true
    readonly property int indicator: Theme.options.barIndicator ?? 0
    readonly property int iconSize: Math.min(Theme.options.barIconSize ?? 24, Math.max(16, innerHeight - 16), width < 580 ? 26 : 46)
    readonly property int buttonHeight: Math.min(innerHeight - 6, Math.max(46, iconSize + 15))
    // Keep the configured gap on a roomy display. Reduce padding before
    // shrinking artwork or turning the task strip into a scrollable list.
    readonly property int gap: Math.max(6, (Theme.options.barSpacing ?? 21) - (compact ? 7 : width < 1440 ? 5 : 0))
    readonly property int step: Math.max(32, iconSize + (width < 520 ? Math.min(gap, 8) : gap))
    readonly property int trayStyle: compact ? 1 : (Theme.options.barTray ?? 0)
    readonly property bool seconds: Theme.options.clockSeconds ?? false
    readonly property bool twelveHour: Theme.options.clock12 ?? false
    readonly property string timeFormat: (twelveHour ? "h:mm" : "HH:mm") + (seconds ? ":ss" : "") + (twelveHour ? " AP" : "")
    readonly property string dateFormat: ["dd/MM/yyyy", "yyyy-MM-dd", "d MMM", "ddd d MMM"][Theme.options.clockDateFormat ?? 0]
    property date now: new Date()
    Timer {
        interval: Math.max(100, (bar.seconds ? 1 : 60 - bar.now.getSeconds()) * 1000 - bar.now.getMilliseconds() + 30)
        repeat: true
        running: bar.visible
        onTriggered: bar.now = new Date()
    }
    onVisibleChanged: if (visible)
        now = new Date()

    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: bar.ink
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
    }
    component Click: AbstractButton {
        id: button
        property bool selected: false
        property bool hoverBadge: false
        property bool roundHighlight: hoverBadge
        property string tip: text
        property string contextTarget: ""
        MouseArea {
            anchors.fill: parent
            enabled: !!button.contextTarget
            acceptedButtons: Qt.RightButton
            onClicked: mouse => desk.contextMenu(button.contextTarget, mapToItem(shellBar, mouse.x, mouse.y))
        }
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        height: bar.buttonHeight
        padding: 0
        hoverEnabled: true
        Accessible.name: text
        readonly property bool wantsHint: hovered && !down && tip.length > 0 && !desk.popup.length
        onWantsHintChanged: {
            if (!wantsHint && shellBar.hintOwner === button) shellBar.hintOwner = null;
        }
        Timer {
            interval: 540
            running: button.wantsHint
            onTriggered: if (button.wantsHint) shellBar.hintOwner = button
        }
        // A button keeps its whole hit area. Its icon highlight uses the
        // smaller dimension, even in a spaced or vertically rotated strip.
        background: Item {
            anchors.fill: parent
            anchors.margins: bar.shape === 3 ? 1 : 0
            Rectangle {
                objectName: button.objectName + "-highlight"
                anchors.centerIn: parent
                width: button.hoverBadge ? Math.min(34, parent.width, parent.height)
                     : button.roundHighlight ? Math.min(parent.width,parent.height) : parent.width
                height: button.roundHighlight ? width : parent.height
                radius: button.roundHighlight ? width / 2 : bar.buttonRadius
                color: button.down ? Qt.lighter(bar.activeFill,1.15) : button.selected ? bar.activeFill :
                       button.hovered ? (bar.shape === 3 ? Qt.tint(Theme.barColor, Theme.hover) : Theme.hover) : "transparent"
                border.color: button.visualFocus ? bar.accent :
                              (button.hoverBadge ? button.hovered : button.selected) ? Theme.line : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.ms(110) } }
            }
            Segment {
                anchors.fill: parent
                tile: true
                visible: bar.shape === 3 && !button.hoverBadge && !(button.down || button.selected || button.hovered)
            }
        }
    }

    Rectangle {
        visible: !barSurface.glassy && bar.shape === 0 && !bar.inset && !barSurface.radius && !bar.sideInset
        width: parent.width
        y: bar.atTop ? parent.height - 1 : 0
        height: 1
        color: Theme.line
    }
    // Empty areas and the gaps around buttons are taskbar targets too.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onClicked: mouse => desk.contextMenu("taskbar", mapToItem(shellBar, mouse.x, mouse.y))
    }
    Row {
        id: strip
        height: parent.height
        spacing: bar.shape === 2 ? 10 : bar.compact ? 2 : 5
        readonly property int leftBound: bar.sideInset + (bar.compact ? 7 : 12)
        readonly property int room: Math.max(0, tray.x - leftBound - 13)
        x: Theme.taskbarLeft || bar.finder ? leftBound : Math.round(Math.max(leftBound, Math.min(leftBound+room-width,(bar.width-width)/2)))
        Click {
            id: start
            objectName: "bar-launcher"
            contextTarget: "start"
            readonly property bool word: bar.startStyle === 2 && !bar.vertical && strip.room >= 260
            width: word ? 95 : bar.step - 2
            text: "Start"
            selected: desk.popup === "launcher"
            onClicked: bar.finder ? desk.contextMenu("start", mapToItem(shellBar,width/2,height/2)) : desk.toggle("launcher")
            contentItem: Item {
                Rectangle {
                    anchors.fill: parent
                    radius: bar.buttonRadius
                    visible: start.word
                    color: bar.activeFill
                    border.color: "#50ffffff"
                }
                StartLogo {
                    objectName: "bar-start-logo"
                    rotation: -bar.rotation
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: start.word ? -25 : 0
                    width: Math.min(start.word ? 30 : parent.width - 4, parent.height - 4,
                                    Math.round(bar.iconSize * (Theme.options.barStartScale ?? 100) / 100))
                    height: width
                    scale: start.down ? .89 : start.hovered ? 1.05 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.ms(125) } }
                }
                Caption {
                    visible: start.word
                    x: 43
                    height: parent.height
                    text: "Start"
                    font.italic: true
                    font.weight: Font.Bold
                    color: "white"
                }
            }
        }
        Row {
            id: finder
            objectName: "bar-finder"
            height: parent.height
            visible: bar.finder && strip.room >= 240
            spacing: 1
            readonly property bool full: !bar.vertical && strip.room >= 775
            readonly property var labels: [
                [bar.currentApp?.label || "Finder", "app", "grid"],
                ["File", "finder-file", "file"],
                ["Go", "finder-go", "folder"],
                ["Window", "finder-window", "restore"],
                ["View", "finder-view", "monitor"]
            ]
            Repeater {
                model: !finder.visible ? 0 : finder.full ? finder.labels.length : strip.room > 550 ? 4 : 2
                Click {
                    id: command
                    required property int index
                    readonly property var entry: finder.labels[index]
                    objectName: "bar-finder-" + entry[1]
                    contextTarget: index ? entry[1] : "start"
                    text: entry[0]
                    tip: finder.full ? "" : text
                    width: finder.full ? (index ? Math.min(95,title.implicitWidth+20) : Math.min(142,title.implicitWidth+24)) : 36
                    onClicked: {
                        if (!index && bar.currentApp)
                            desk.taskMenu(bar.currentApp.app, bar.along(command,width/2),0);
                        else
                            desk.contextMenu(index ? entry[1] : "finder-go", mapToItem(shellBar,width/2,height/2));
                    }
                    contentItem: Item {
                        Caption {
                            id: title
                            visible: finder.full
                            anchors.fill: parent
                            anchors.margins: 5
                            text: command.text
                            font.weight: command.index ? Font.Normal : Font.DemiBold
                        }
                        Icon {
                            visible: !finder.full
                            name: command.entry[2]
                            rotation: -bar.rotation
                            anchors.centerIn: parent
                            size: 17
                            color: bar.ink
                        }
                    }
                }
            }
        }
        Click {
            id: search
            objectName: "bar-search"
            contextTarget: "search"
            visible: Theme.showSearch && strip.room > (bar.finder ? 700 : 420)
            width: bar.finder || bar.vertical || Theme.options.barSearch === 1 ? 38 : strip.room > 810 ? 211 : strip.room > 580 ? 158 : 38
            height: 36
            text: "Search"
            onClicked: desk.toggle("launcher")
            background: Rectangle {
                radius: 18
                color: search.down || search.hovered ? Theme.hover : Theme.panel
                border.color: search.visualFocus ? Theme.accent : Theme.line
            }
            contentItem: Item {
                Icon {
                    name: "search"
                    rotation: -bar.rotation
                    size: 18
                    color: bar.ink
                    x: parent.width > 40 ? 14 : 10
                    anchors.verticalCenter: parent.verticalCenter
                }
                Caption {
                    visible: parent.width > 40
                    x: 42
                    height: parent.height
                    text: search.text
                    color: bar.ink
                }
            }
        }
        Click {
            id: overview
            objectName: "bar-overview"
            contextTarget: "overview"
            visible: (Theme.options.showTaskView ?? true) && strip.room > (bar.finder ? 420 : 202)
            width: bar.step - 2
            text: "Task view · Win+Tab"
            onClicked: desk.overview()
            contentItem: Item {
                Item {
                    anchors.centerIn: parent
                    rotation: -bar.rotation
                    width: Math.round(bar.iconSize * .84)
                    height: width - 4
                    Rectangle {
                        x: 5
                        width: parent.width - 5
                        height: parent.height - 4
                        radius: 3
                        color: Theme.tint
                    }
                    Rectangle {
                        y: 4
                        width: parent.width - 5
                        height: parent.height - 4
                        radius: 3
                        color: bar.ink
                        border.color: Theme.base
                    }
                }
            }
        }
        ListView {
            id: pins
            height: Math.min(bar.height, bar.buttonHeight + 6)
            anchors.verticalCenter: parent.verticalCenter
            readonly property int available: Math.max(0, strip.room - start.width - (finder.visible ? finder.width + strip.spacing : 0) - (search.visible ? search.width : 0) - (overview.visible ? overview.width : 0) - strip.spacing * 3)
            // Keep desk.tasks grouped for the launcher and the preview provider.
            // Decide whether to combine from the full window count, never from
            // the projected model, so resizing cannot oscillate between modes.
            objectName: "bar-buttons"
            readonly property var groups: Array.from(desk.tasks).filter(t => t.windows.length || (Theme.options.barShowIdle ?? true))
            readonly property int expandedCount: groups.reduce((n, t) => n + Math.max(1, t.windows.length), 0)
            readonly property int combine: Theme.options.barCombine ?? 0
            readonly property int minStep: Math.min(bar.step, Math.max(36, bar.iconSize + 6))
            readonly property bool split: combine === 2 || (combine === 1 && expandedCount * (!bar.vertical && Theme.options.barLabels ? 96 : minStep) <= available)
            readonly property var buttons: {
                const separate = desk.splitApps || [];
                if (!split && !separate.length) return groups;
                const result = [];
                for (const group of groups) {
                    if (!group.windows.length || (!split && !separate.includes(group.app))) {
                        result.push(group);
                        continue;
                    }
                    for (const w of group.windows)
                        result.push({app: group.app, icon: group.icon, label: group.label, launch: group.launch,
                                     windows: [w], active: w.active, key: w.key, pinned: group.pinned});
                }
                return result;
            }
            property int dropIndex: -1
            readonly property int roomPerButton: Math.floor(available / Math.max(1, buttons.length))
            readonly property bool titles: !bar.vertical && !!Theme.options.barLabels && roomPerButton >= 96
            readonly property int step: titles ? Math.min(Theme.options.barLabelWidth ?? 158, roomPerButton)
                                               : Math.min(bar.step, Math.max(minStep, roomPerButton))
            width: Math.min(Math.floor(available / step), buttons.length) * step
            // Animate one persistent marker across all buttons. Its near and
            // far edges travel at different rates to stretch on departure,
            // then settle together. Tracking contentX keeps it attached
            // while a crowded strip is scrolled.
            readonly property int currentTask: buttons.findIndex(item => !!item.active)
            readonly property bool elastic: (Theme.options.barElastic ?? true) && bar.indicator !== 2
            readonly property int markerWidth: Math.min(step - 5, bar.indicator === 1 ?
                 Math.max(5,Theme.options.barPillHeight ?? 3) : (Theme.options.barPillWidth ?? 19))
            Rectangle {
                id: marker
                parent: pins
                objectName: "bar-elastic"
                visible: pins.elastic && pins.currentTask >= 0
                z: 20
                readonly property real destination: pins.step * (pins.currentTask + .5)
                readonly property int duration: Theme.ms(Theme.options.barPillDuration ?? 290)
                property real leading: destination
                property real trailing: destination
                property bool first: true
                Behavior on leading {
                    enabled: marker.visible && !marker.first
                    NumberAnimation { duration: marker.duration * .63; easing.type: Easing.OutCubic }
                }
                Behavior on trailing {
                    enabled: marker.visible && !marker.first
                    NumberAnimation { duration: marker.duration; easing.type: Easing.InOutCubic }
                }
                Component.onCompleted: first = false
                x: (bar.indicator === 1 ? leading : Math.min(leading,trailing)) - pins.contentX - pins.markerWidth/2
                y: bar.atTop ? 3 : parent.height - height - 3
                width: bar.indicator === 1 ? pins.markerWidth : Math.round(pins.markerWidth + Math.abs(leading-trailing))
                height: bar.indicator === 1 ? pins.markerWidth : Theme.options.barPillHeight ?? 3
                radius: height / 2
                color: bar.accent
            }
            orientation: ListView.Horizontal
            snapMode: ListView.SnapToItem
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            model: buttons
            interactive: contentWidth > width

            // Follow the pointer on the strip, not a delegate. A title change
            // may replace every delegate while the pointer stays still.
            HoverHandler { id: tracker }
            readonly property int hotIndex: tracker.hovered ? Math.floor((contentX + tracker.point.position.x) / step) : -1
            readonly property var hotButton: hotIndex >= 0 ? buttons[hotIndex] : null
            readonly property string hotApp: hotButton?.windows.length && ((Theme.options.previewSingles ?? true) || hotButton.windows.length > 1) ? hotButton.app : ""
            readonly property real hotKey: hotButton?.key || 0
            readonly property string hotTarget: hotApp + "/" + hotKey
            function preview(app, x, key) {
                previewDelay.stop();
                desk.taskPreview(app, Math.round(x), key);
                desk.previewHover(app, hotApp === app && hotKey === key, false);
            }
            onHotTargetChanged: {
                previewDelay.stop();
                const same = desk.popup === "preview" && hotApp === desk.selectedGroup && hotKey === (desk.selectedWindow || 0);
                if (desk.popup === "preview")
                    desk.previewHover(desk.selectedGroup, same, false);
                if (bar.previews && hotApp && (!desk.popup || (desk.popup === "preview" && !same))) {
                    previewDelay.interval = desk.popup ? 115 : (Theme.options.hoverDelay ?? 390);
                    previewDelay.start();
                }
            }
            Timer {
                id: previewDelay
                onTriggered: {
                    if (!bar.previews || !pins.hotApp || (desk.popup && desk.popup !== "preview") || typeof desk.taskPreview !== "function")
                        return;
                    const cx = pins.step * (pins.hotIndex + .5) - pins.contentX;
                    pins.preview(pins.hotApp, pins.mapToItem(bar, Math.max(0, Math.min(pins.width, cx)), 0).x, pins.hotKey);
                }
            }
            WheelHandler {
                enabled: pins.interactive
                onWheel: event => {
                    pins.contentX = Math.max(0, Math.min(pins.contentWidth - pins.width, pins.contentX - Math.sign(event.angleDelta.y || event.angleDelta.x) * pins.step));
                    event.accepted = true;
                }
            }
            delegate: Click {
                id: pin
                required property int index
                required property var modelData
                readonly property var windows: modelData.windows
                readonly property real key: modelData.key || 0
                readonly property string title: windows.length === 1 && windows[0].title ? windows[0].title : modelData.label
                objectName: key ? "bar-window-" + key : "bar-pin-" + modelData.app
                width: pins.step
                height: bar.buttonHeight
                roundHighlight: !pins.titles && (selected || bar.shape === 1 || bar.buttonRadius*2 >= Math.min(width,height))
                text: title.includes(modelData.label) ? title : modelData.label + " · " + title
                tip: windows.length && bar.previews ? "" : text
                selected: modelData.active || ((desk.popup === "tasks" || desk.popup === "preview")
                          && desk.selectedGroup === modelData.app && key === (desk.selectedWindow || 0))
                onPressed: previewDelay.stop()
                function menu() {
                    desk.taskMenu(modelData.app, Math.round(mapToItem(bar, width / 2, 0).x), key);
                }
                onClicked: {
                    if (windows.length > 1)
                        pins.preview(modelData.app, mapToItem(bar, width / 2, 0).x, key);
                    else if (windows.length)
                        desk.taskAction(windows[0].key, false);
                    else if (modelData.launch)
                        desk.launch(modelData.launch);
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton | Qt.MiddleButton
                    onPressed: previewDelay.stop()
                    onClicked: mouse => {
                        if (mouse.button === Qt.MiddleButton && pin.modelData.launch)
                            desk.newWindow(pin.modelData.launch);
                        else
                            pin.menu();
                    }
                }
                // Reorder whole pinned groups. Keep the model stable until
                // release so no delegate holding the grab gets destroyed.
                DragHandler {
                    id: reorder
                    enabled: !!pin.modelData.pinned
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                    target: null
                    xAxis.enabled: !bar.vertical
                    yAxis.enabled: bar.vertical
                    onActiveTranslationChanged: {
                        if (!active) return;
                        const ix = pin.index + Math.round((bar.vertical ? activeTranslation.y : activeTranslation.x) / pins.step);
                        const dst = pins.buttons[ix];
                        pins.dropIndex = dst?.pinned && dst.app !== pin.modelData.app ? ix : -1;
                    }
                    onActiveChanged: {
                        previewDelay.stop();
                        if (!active) {
                            const dst = pins.buttons[pins.dropIndex];
                            pins.dropIndex = -1;
                            if (dst?.pinned)
                                desk.moveTaskPin(pin.modelData.app, dst.app);
                        }
                    }
                    onCanceled: pins.dropIndex = -1
                }
                opacity: reorder.active ? .6 : 1
                Rectangle {
                    anchors.fill: parent
                    radius: 7
                    visible: pins.dropIndex === pin.index
                    color: Theme.hover
                    border.color: Theme.tint
                    border.width: 2
                }
                contentItem: Item {
                    Item {
                        id: artwork
                        rotation: -bar.rotation
                        anchors.verticalCenter: parent.verticalCenter
                        x: pins.titles ? 8 : Math.round((parent.width - width) / 2)
                        width: Math.min(bar.iconSize, parent.width - 6)
                        height: width
                        anchors.verticalCenterOffset: (bar.atTop ? -1 : 1) * (pin.down ? 0 : pin.hovered ? -3 : -1)
                        Behavior on anchors.verticalCenterOffset {
                            NumberAnimation {
                                duration: Theme.ms(140)
                                easing.type: Easing.OutCubic
                            }
                        }
                        Image {
                            id: art
                            anchors.fill: parent
                            fillMode: Image.PreserveAspectFit
                            source: Theme.themedIcon(pin.modelData.icon)
                            sourceSize: Qt.size(76, 76)
                        }
                        Rectangle {
                            visible: art.status !== Image.Ready
                            anchors.fill: parent
                            color: Theme.selection
                            radius: 7
                            Caption {
                                anchors.centerIn: parent
                                text: pin.modelData.label.slice(0, 1).toUpperCase()
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                    Caption {
                        objectName: "bar-title-" + (pin.key || pin.modelData.app)
                        visible: pins.titles
                        x: artwork.x + artwork.width + 8
                        height: parent.height
                        width: Math.max(0, parent.width - x - 8)
                        text: pin.title
                        font.pixelSize: Theme.px(13)
                        horizontalAlignment: Text.AlignLeft
                    }
                    Rectangle {
                        objectName: "bar-count-" + pin.modelData.app
                        rotation: -bar.rotation
                        visible: !!Theme.options.barCount && pin.windows.length > 1
                        x: artwork.x + artwork.width - width + 3
                        y: 0
                        width: Math.max(16, amount.implicitWidth + 7)
                        height: 16
                        radius: 8
                        color: Theme.tint
                        border.color: Theme.base
                        Caption {
                            id: amount
                            anchors.centerIn: parent
                            text: pin.windows.length > 99 ? "99+" : pin.windows.length
                            font.pixelSize: 10
                            font.weight: Font.Bold
                            color: Theme.base
                        }
                    }
                    Row {
                        objectName: "bar-indicator-" + (pin.key || pin.modelData.app)
                        visible: bar.indicator !== 2
                        anchors.bottom: bar.atTop ? undefined : parent.bottom
                        anchors.top: bar.atTop ? parent.top : undefined
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 3
                        Repeater {
                            model: Math.min(3, pin.windows.length)
                            Rectangle {
                                required property int index
                                readonly property bool active: !!pin.windows[index]?.active
                                visible: !(active && pins.elastic)
                                width: active ? pins.markerWidth : bar.indicator === 1 ? 5 : 6
                                height: bar.indicator === 1 ? width : active ? (Theme.options.barPillHeight ?? 3) : 3
                                radius: height / 2
                                color: active ? bar.accent : bar.mutedInk
                                Behavior on width {
                                    NumberAnimation {
                                        duration: Theme.ms(130)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Timer { id: linger; interval: 550 }
    Rectangle {
        visible: !bar.trayVisible
        objectName: "bar-tray-handle"
        anchors.right: tray.right
        anchors.rightMargin: bar.sideInset + 12
        anchors.verticalCenter: parent.verticalCenter
        width: 36; height: 4; radius: 2; color: Qt.alpha(bar.ink, .56)
    }
    Row {
        id: tray
        // Observe hover on the row so the individual controls also receive it.
        HoverHandler {
            id: trayArea
            enabled: bar.reveal
            margin: 12
            onHoveredChanged: {
                if (hovered) linger.stop();
                else if (bar.reveal) linger.restart();
            }
        }
        opacity: bar.trayVisible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.ms(150) } }
        anchors.right: parent.right
        anchors.rightMargin: edge.visible ? 0 : bar.sideInset
        height: parent.height
        spacing: [4, 1, 8][bar.trayStyle]
        Click {
            id: recorder
            objectName: "bar-recording"
            readonly property int hours: Math.floor(desk.recordingSeconds / 3600)
            readonly property string elapsed: (hours ? digits(hours) + ":" : "")
                + digits(Math.floor(desk.recordingSeconds / 60) % 60)
                + ":" + digits(desk.recordingSeconds % 60)
            readonly property bool saving: desk.recordingState === 2
            readonly property bool iconOnly: bar.vertical || bar.width < 520
            function digits(n) { return n < 10 ? "0" + n : String(n); }
            visible: desk.recordingState > 0
            enabled: desk.recordingState === 1 || desk.recordingState === 3
            text: desk.recordingState === 3 ? "Stop sharing · " + elapsed : saving ? "Saving recording…" : "Stop recording · " + elapsed
            tip: text + " · Win+Shift+S"
            // Fixed widths keep the stop target steady as the timer advances.
            width: iconOnly ? 36 : (bar.compact ? 79 : 116) + (hours ? 23 : 0)
            height: 35
            onClicked: desk.stopRecording()
            background: Rectangle {
                radius: 8
                color: recorder.saving ? Theme.panel : recorder.down ? "#9e1d2a" : recorder.hovered ? "#dc3246" : "#be2437"
                border.color: recorder.visualFocus ? "white" : "#37ffffff"
            }
            contentItem: Item {
                Row {
                    anchors.centerIn: parent
                    spacing: 7
                    Rectangle {
                        visible: !recorder.saving
                        width: 11
                        height: width
                        radius: 2
                        color: "white"
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Caption {
                        visible: !recorder.iconOnly && !bar.compact && !recorder.saving
                        text: desk.recordingState === 3 ? "End" : "Stop"
                        font.pixelSize: Theme.px(13)
                        font.weight: Font.DemiBold
                        color: "white"
                    }
                    Caption {
                        visible: !recorder.iconOnly || recorder.saving
                        text: recorder.saving ? (recorder.iconOnly ? "…" : "Saving…") : recorder.elapsed
                        font.pixelSize: Theme.px(13)
                        font.weight: Font.Medium
                        color: recorder.saving ? Theme.muted : "white"
                    }
                }
            }
        }
        Click {
            objectName: "bar-tray"
            visible: Theme.options.showTray ?? true
            contextTarget: "taskbar"
            width: [31, 25, 37][bar.trayStyle]
            text: "Show hidden icons"
            tip: "Show hidden icons" + Theme.shortcut(8, " · ")
            // The arrow already rotates to indicate an open panel.
            hoverBadge: true
            onClicked: desk.toggle("tray")
            contentItem: Item {
                Icon {
                    anchors.centerIn: parent
                    name: "chevron-up"
                    color: bar.ink
                    size: 17
                    rotation: (desk.popup === "tray") !== bar.atTop ? 180 : 0
                    Behavior on rotation { NumberAnimation { duration: Theme.ms(120) } }
                }
            }
        }
        Click {
            objectName: "bar-layout"
            hoverBadge: true
            visible: Theme.options.showLanguage ?? true
            contextTarget: "layout"
            width: [43, 34, 50][bar.trayStyle]
            id: languageBadge
            readonly property string code: (desk.inputLayouts ?? ["us","ir"])[desk.layoutIndex] || "us"
            text: code === "ir" ? "فارسی" : code === "us" ? "English" : code.toUpperCase()
            tip: text + " · Alt+Shift / Super+Space"
            onClicked: desk.switchLayout()
            contentItem: Caption {
                rotation: -bar.rotation
                text: languageBadge.code === "ir" ? "فا" : languageBadge.code === "us" ? "ENG" : languageBadge.code.toUpperCase()
                font.pixelSize: languageBadge.code === "ir" ? 17 : 12
                fontSizeMode: Text.Fit
                minimumPixelSize: 8
            }
        }
        Click {
            id: quick
            objectName: "bar-quick"
            readonly property bool network: Theme.options.barNetwork ?? true
            readonly property bool sound: Theme.options.barSound ?? true
            readonly property bool battery: desk.battery >= 0 && (Theme.options.barBattery ?? true)
            visible: (Theme.options.showQuick ?? true) && (network || sound || battery)
            text: "Quick settings"
            tip: [network ? (controls.wired ? "Ethernet" : controls.ssid || (controls.wifi ? "Wi-Fi" : "Offline")) : "",
                  sound ? (controls.muted ? "Muted" : controls.volume >= 0 ? controls.volume + "%" : "") : "",
                  battery ? "Battery " + desk.battery + "%" : "",
                  Theme.shortcut(4)].filter(x => x).join(" · ")
            selected: desk.popup === "quick"
            width: status.width + [22, 12, 28][bar.trayStyle]
            onClicked: desk.toggle("quick")
            contentItem: Item {
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: mouse => {
                        const x = mapToItem(status, mouse.x, mouse.y).x;
                        const area = quick.network && ((!quick.sound && !quick.battery) || x < wifiIcon.x + wifiIcon.width + status.spacing / 2)
                            ? "network" : quick.sound && (!quick.battery || x < soundIcon.x + soundIcon.width + status.spacing / 2)
                            ? "sound" : "battery";
                        desk.contextMenu(area, mapToItem(shellBar, mouse.x, mouse.y));
                    }
                }
                Row {
                    id: status
                    anchors.centerIn: parent
                    spacing: [12, 9, 16][bar.trayStyle]
                    Icon {
                        id: wifiIcon
                        rotation: -bar.rotation
                        visible: quick.network
                        objectName: "bar-network"
                        name: controls.wired ? "ethernet" : controls.ssid ? "wifi" : "globe"
                        color: controls.wired || controls.ssid ? bar.ink : bar.mutedInk
                        size: 20
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Icon {
                        id: soundIcon
                        rotation: -bar.rotation
                        visible: quick.sound
                        objectName: "bar-volume"
                        name: controls.muted || controls.volume <= 0 ? "volume-x" : "volume-2"
                        size: 19
                        color: controls.volume < 0 ? bar.mutedInk : bar.ink
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Item {
                        objectName: "bar-battery"
                        rotation: -bar.rotation
                        visible: quick.battery
                        width: 23
                        height: 13
                        anchors.verticalCenter: parent.verticalCenter
                        Accessible.name: "Battery " + desk.battery + "%"
                        Rectangle {
                            width: 20
                            height: 13
                            radius: 3
                            color: "transparent"
                            border.color: bar.ink
                            border.width: 1.5
                            Rectangle {
                                x: 3
                                y: 3
                                width: Math.round(Math.min(100, Math.max(0, desk.battery)) * 0.14)
                                height: 7
                                radius: 1
                                color: desk.battery < 15 ? "#ff756b" : bar.ink
                            }
                        }
                        Rectangle {
                            x: 21
                            y: 4
                            width: 2
                            height: 5
                            radius: 1
                            color: bar.ink
                        }
                    }
                    Caption {
                        objectName: "bar-battery-label"
                        rotation: -bar.rotation
                        anchors.verticalCenter: parent.verticalCenter
                        visible: quick.battery && !!Theme.options.barPercent && bar.width >= 680
                        text: desk.battery + "%"
                        font.pixelSize: 12
                    }
                }
            }
        }
        Click {
            id: clock
            objectName: "bar-clock"
            readonly property bool inlineDate: !bar.vertical && Theme.options.barClock === 1 && (Theme.options.showDate ?? true) && bar.width >= 720
            contextTarget: "clock"
            visible: (Theme.options.showClock ?? true) && bar.width >= 440
            width: bar.vertical ? ((Theme.options.showDate ?? true) ? 51 : 37) : inlineDate ? (bar.seconds ? 188 : 164) + (bar.twelveHour ? 25 : 0) : Math.max(bar.compact ? 74 : 92, bar.seconds && bar.twelveHour ? 108 : 0,
                            Theme.options.clockDateFormat === 3 && (Theme.options.showDate ?? true) ? 102 : 0)
            text: Qt.formatDate(bar.now, "dddd, d MMMM yyyy")
            selected: desk.popup === "calendar"
            onClicked: desk.toggle("calendar")
            contentItem: Item {
                Caption {
                    objectName: "bar-clock-label"
                    rotation: -bar.rotation
                    anchors.centerIn: parent
                    width: bar.vertical ? bar.height - 4 : parent.width
                    height: bar.vertical ? parent.width : parent.height
                    font.pixelSize: bar.compact ? 12 : 13
                    minimumPixelSize: 10
                    fontSizeMode: Text.Fit
                    text: Qt.formatTime(bar.now, bar.vertical && bar.height < 72 ? (bar.twelveHour ? "h:mm" : "HH:mm") : bar.timeFormat)
                        + ((Theme.options.showDate ?? true) ? (clock.inlineDate ? "  ·  " : "\n") + Qt.formatDate(bar.now, bar.vertical ? "dd/MM" : bar.dateFormat) : "")
                    horizontalAlignment: bar.vertical ? Text.AlignHCenter : Text.AlignRight
                    rightPadding: bar.vertical ? 0 : 8
                    lineHeight: 1.15
                }
            }
        }
        Click {
            id: bell
            objectName: "bar-notifications"
            visible: Theme.options.showBell ?? true
            contextTarget: "clock"
            width: bar.compact ? 26 : 32
            readonly property int unread: typeof notifications !== "undefined" && notifications ? notifications.unread || 0 : 0
            text: unread > 0 ? "Notifications (" + unread + " unread)" : "Notifications"
            tip: text + Theme.shortcut(7, " · ")
            hoverBadge: true
            onClicked: desk.toggle("notifications")
            contentItem: Item {
                Icon {
                    id: glyph
                    rotation: -bar.rotation
                    anchors.centerIn: parent
                    name: "bell"
                    color: bar.ink
                    size: 18
                }
                Rectangle {
                    visible: bell.unread > 0
                    x: glyph.x + glyph.width - 7
                    y: glyph.y - 1
                    width: 9
                    height: width
                    radius: width / 2
                    color: Theme.tint
                    border.color: Theme.base
                }
            }
        }
        // Keep the entire corner clickable, including the last physical pixel.
        // A MouseArea also reports both releases of a double click.
        MouseArea {
            id: edge
            objectName: "bar-show-desktop"
            visible: Theme.options.showDesktopEdge ?? true
            width: bar.sideInset + (bar.compact ? 14 : 18)
            height: tray.height
            hoverEnabled: true
            Accessible.name: "Show desktop" + Theme.shortcut(2, " · ")
            Accessible.role: Accessible.Button
            Accessible.onPressAction: desk.showDesktop()
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => {
                if (mouse.button === Qt.RightButton)
                    desk.contextMenu("edge", mapToItem(shellBar, mouse.x, mouse.y));
                else
                    desk.showDesktop();
            }
            // The input area reaches the physical corner. Draw only the
            // divider inside the tray, leaving the floating margins clear.
            Rectangle {
                objectName: "bar-show-desktop-line"
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: -bar.sideInset / 2 - (bar.compact ? 1 : 0)
                width: 2
                height: Math.min(edge.containsMouse ? 22 : 18, Math.round(bar.innerHeight * .45))
                radius: width / 2
                color: edge.pressed ? bar.ink : edge.containsMouse ? bar.accent : bar.mutedInk
                opacity: edge.containsMouse || edge.pressed ? 1 : .6
                Behavior on height { NumberAnimation { duration: Theme.ms(100) } }
                Behavior on color { ColorAnimation { duration: Theme.ms(90) } }
            }
        }
    }
    Connections {
        target: desk
        ignoreUnknownSignals: true
        function onLaunchNotice(message) {
            launchText.text = message;
            launchTimeout.restart();
        }
    }
    Timer {
        id: launchTimeout
        interval: 1750
    }
    Rectangle {
        id: launchNotice
        rotation: -bar.rotation
        readonly property int margin: 12
        readonly property real freeLeft: strip.x - margin * 2
        readonly property real freeRight: tray.x - strip.x - strip.width - margin * 2
        x: bar.vertical ? Math.round((bar.width-width)/2) : freeRight >= width ? tray.x - width - margin : freeLeft >= width ? margin : Math.round((parent.width - width) / 2)
        visible: launchTimeout.running && !desk.popup.length
        anchors.verticalCenter: parent.verticalCenter
        HoverHandler { onHoveredChanged: if (hovered) launchTimeout.stop() }
        height: Math.min(bar.height - 4, 44)
        width: Math.min(bar.vertical ? bar.height - 6 : parent.width - 18, launchText.implicitWidth + 36)
        radius: 11
        color: Theme.panel
        border.color: Theme.tint
        Caption {
            id: launchText
            anchors.centerIn: parent
            width: parent.width - 20
        }
    }
    }
}
