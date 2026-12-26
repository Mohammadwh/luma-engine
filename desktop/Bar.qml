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
    readonly property bool win11: !!Theme.options.barAppearance
    readonly property bool darkRail: Theme.darkRail(Theme.options)
    readonly property bool light: Theme.isLight(Theme.barColor)
    readonly property color ink: Theme.barForeground(Theme.options)
    readonly property color mutedInk: Qt.alpha(ink, Theme.contrast ? 1 : .73)
    readonly property color activeFill: Theme.options.barActiveColor || (darkRail ? Qt.alpha(ink,.095)
        : win11 ? (light ? "#baffffff" : "#20ffffff") : light ? "#240067c0" : "#40589ee5")
    readonly property color accent: Theme.barHighlight(Theme.options)
    readonly property color hoverFill: darkRail ? Qt.alpha(ink,.065)
        : win11 ? (light ? "#85ffffff" : "#19ffffff") : Qt.alpha(ink, .10)
    readonly property color outline: Qt.alpha(ink, Theme.contrast ? .55 : .13)
    readonly property var currentApp: Array.from(desk.tasks).find(t => t.active) || null
    readonly property bool reveal: !!Theme.options.barTrayHover
    readonly property bool trayVisible: !reveal || trayArea.hovered || linger.running || status.dragged !== null || desk.recordingState > 0 || sensor.visible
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
        property bool statusSurface: false
        // Desk requests the compositor's bar-only backdrop. A light tint is
        // enough on this layer, with no extra blur pass in the QML scene.
        readonly property bool frosted: statusSurface && Theme.trayFrost(Theme.options)
        radius: Math.min(height / 2, tile ? bar.buttonRadius : (Theme.options.barRadius ?? 0))
        readonly property bool glassy: bar.finish === 3 || Theme.liquid
        readonly property real tintAmount: (Theme.options.barOpacity ?? 98) / 100
        color: bar.darkRail ? Theme.taskbarGlass
             : bar.win11 && statusSurface && !bar.finish && !Theme.contrast
             ? Qt.alpha(Theme.barColor, (bar.light ? .84 : .88) * tintAmount)
             : glassy ? Qt.alpha(Theme.barColor, Theme.contrast ? .95 : .27 * tintAmount)
             : frosted ? Qt.alpha(Theme.barColor, (bar.statusStyle === 3 ? .48 : .79) * tintAmount)
             : Theme.taskbarGlass
        border.width: bar.stroke || (bar.win11 && !bar.shape ? 0 : frosted ? 1 : glassy ? 0 : radius || bar.inset ? 1 : 0)
        border.color: bar.stroke ? Qt.alpha(bar.ink, bar.finish === 4 ? .52 : .27)
                    : frosted ? Qt.alpha(bar.ink, (bar.statusStyle === 3 ? .21 : .115) * tintAmount) : Theme.line
        Rectangle {
            visible: segment.frosted && !segment.glassy
            anchors.fill: parent
            radius: parent.radius
            opacity: segment.tintAmount
            gradient: Gradient {
                GradientStop { position: 0; color: bar.statusStyle === 3 ? "#24ffffff" : "#0dffffff" }
                GradientStop { position: 1; color: "transparent" }
            }
        }
        GlassPane {
            forced: bar.finish === 3
            surface: Theme.barColor
            opacity: Theme.contrast ? .98 : (Theme.options.barOpacity ?? 98) / 100
        }
        Rectangle {
            visible: !segment.glassy && !segment.frosted && bar.finish > 0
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
        statusSurface: bar.shape === 0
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
        objectName: "bar-status-surface"
        statusSurface: true
        visible: (bar.shape === 1 || bar.shape === 2 || (bar.shape === 3 && frosted)) && tray.width > 0 && bar.trayVisible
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
    readonly property int statusStyle: Theme.options.barTrayStyle ?? 0
    readonly property int statusSize: bar.compact || darkRail ? 18 : 20
    readonly property real statusStroke: (Theme.contrast ? 1.95 : 1.55) * 20 / statusSize
    readonly property int statusWidth: (darkRail ? [30, 26, 36] : [32, 26, 38])[trayStyle] + [0, 2, -2, 0][statusStyle]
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
        property bool statusControl: false
        property bool roundHighlight: false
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
        readonly property bool wantsHint: hovered && !down && !status.dragged && tip.length > 0 && !desk.popup.length
        onWantsHintChanged: {
            if (!wantsHint && shellBar.hintOwner === button) shellBar.hintOwner = null;
        }
        Timer {
            interval: 540
            running: button.wantsHint
            onTriggered: if (button.wantsHint) shellBar.hintOwner = button
        }
        // Keep the whole hit area even when the visible highlight is smaller.
        background: Item {
            anchors.fill: parent
            // Status glyphs sit close to the outer edge of the tray. Keep their
            // hover surface inset so it never merges with the taskbar/window rim.
            anchors.margins: bar.darkRail ? 1 : button.statusControl ? 4 : bar.win11 ? 2 : bar.shape === 3 ? 1 : 0
            Rectangle {
                objectName: button.objectName + "-highlight"
                anchors.centerIn: parent
                readonly property bool hot: button.hovered && !status.dragged
                readonly property bool smallStatus: button.statusControl && !bar.darkRail
                width: smallStatus ? Math.max(0, Math.min(parent.width, button.width > bar.statusWidth ? button.width - 12 : 24))
                     : button.roundHighlight ? Math.min(parent.width, parent.height) : parent.width
                height: smallStatus ? Math.max(0, Math.min(parent.height, 24))
                      : button.roundHighlight ? width : parent.height
                radius: button.statusControl ? Math.min(bar.darkRail ? 4 : 8, height / 2, width / 2)
                      : button.roundHighlight ? width / 2 : bar.buttonRadius
                color: button.statusControl && status.dragged === button ? Theme.barColor
                     : button.down ? (bar.win11 ? Qt.alpha(bar.ink,.14) : Qt.lighter(bar.activeFill, 1.15)) : button.selected ? bar.activeFill
                     : !hot ? "transparent" : bar.darkRail ? bar.hoverFill : button.statusControl && !Theme.contrast
                     ? Qt.alpha(bar.ink, [.10,.16,.07,.14][bar.statusStyle])
                     : bar.shape === 3 ? Qt.tint(Theme.barColor, bar.hoverFill) : bar.hoverFill
                border.color: button.visualFocus ? bar.accent :
                              (!button.statusControl && button.selected) ? (bar.darkRail ? Qt.alpha(bar.ink,.04) : bar.outline) : "transparent"
                Behavior on color {
                    ColorAnimation { duration: Theme.ms(button.statusControl ? 120 : 110); easing.type: Easing.OutCubic }
                }
                Behavior on border.color {
                    enabled: button.statusControl
                    ColorAnimation { duration: Theme.ms(120); easing.type: Easing.OutCubic }
                }
            }
            Segment {
                anchors.fill: parent
                tile: true
                visible: bar.shape === 3 && !button.statusControl && !(button.down || button.selected || button.hovered)
            }
        }
    }

    Rectangle {
        visible: (bar.win11 || (!barSurface.glassy && !barSurface.frosted)) && bar.shape === 0 && !bar.inset && !barSurface.radius && !bar.sideInset
        width: parent.width
        y: bar.atTop ? parent.height - 1 : 0
        height: 1
        objectName: "bar-top-line"
        color: bar.darkRail ? Qt.alpha(bar.ink,.075) : bar.win11 && bar.light ? "#80ffffff" : bar.outline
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
        spacing: bar.shape === 2 ? 10 : bar.win11 ? 1 : bar.compact ? 2 : 5
        readonly property int leftBound: bar.sideInset + (bar.compact ? 7 : 12)
        readonly property int room: Math.max(0, tray.x - leftBound - 13)
        x: Theme.taskbarLeft || bar.finder ? leftBound : Math.round(Math.max(leftBound, Math.min(leftBound+room-width,(bar.width-width)/2)))
        Click {
            id: start
            objectName: "bar-launcher"
            contextTarget: "start"
            readonly property bool word: bar.startStyle === 2 && !bar.vertical && strip.room >= 260
            width: word ? 95 : bar.win11 ? bar.step : bar.step - 2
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
            readonly property bool standalone: bar.win11 && Theme.options.barSearch === 1
            width: standalone ? bar.step : bar.finder || bar.vertical || Theme.options.barSearch === 1 ? 38 : strip.room > 810 ? 211 : strip.room > 580 ? 158 : 38
            height: 36
            text: "Search"
            onClicked: desk.toggle("launcher")
            background: Rectangle {
                anchors.centerIn: parent
                width: search.standalone ? Math.min(search.height+2,search.width-4) : search.width
                height: search.height
                radius: search.standalone ? bar.buttonRadius : 18
                color: search.down || search.hovered ? bar.hoverFill
                    : search.standalone ? "transparent" : bar.light ? "#afffffff" : "#25ffffff"
                border.color: search.visualFocus ? bar.accent : search.standalone ? "transparent" : bar.outline
                Behavior on color { ColorAnimation { duration: Theme.ms(120) } }
            }
            contentItem: Item {
                Icon {
                    name: "search"
                    rotation: -bar.rotation
                    size: search.standalone ? Math.min(bar.iconSize, 25) : 18
                    color: bar.ink
                    scale: search.down ? .92 : 1
                    transform: Scale { origin.x: search.standalone ? Math.min(bar.iconSize,25)/2 : 0; xScale: search.standalone ? -1 : 1 }
                    x: search.standalone || parent.width <= 40 ? (parent.width-width)/2 : 14
                    anchors.verticalCenter: parent.verticalCenter
                }
                Caption {
                    visible: !search.standalone && parent.width > 40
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
            width: bar.win11 ? bar.step : bar.step - 2
            text: "Task view · Win+Tab"
            onClicked: desk.overview()
            contentItem: Item {
                Item {
                    anchors.centerIn: parent
                    rotation: -bar.rotation
                    width: Math.round(bar.iconSize * (bar.win11 ? 1 : .84))
                    height: width - 4
                    Rectangle {
                        x: 5
                        width: parent.width - 5
                        height: parent.height - 4
                        radius: 3
                        color: bar.win11 ? (bar.light ? "#9ba9be" : "#667388") : bar.accent
                    }
                    Rectangle {
                        y: 4
                        width: parent.width - 5
                        height: parent.height - 4
                        radius: 3
                        color: bar.win11 ? (bar.light ? "#313339" : "#eef3fa") : bar.ink
                        border.color: Theme.barColor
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
                roundHighlight: !bar.win11 && !pins.titles && (selected || bar.shape === 1 || bar.buttonRadius*2 >= Math.min(width,height))
                text: title.includes(modelData.label) ? title : modelData.label + " · " + title
                tip: windows.length && bar.previews ? "" : text
                selected: modelData.active || ((desk.popup === "tasks" || desk.popup === "preview")
                          && desk.selectedGroup === modelData.app && key === (desk.selectedWindow || 0))
                onPressed: previewDelay.stop()
                // Native drags do not generate ordinary pointer hover events.
                // Reveal a running window without accepting a file on the bar.
                DropArea {
                    id: fileHover
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    enabled: pin.windows.length > 0 && !pin.modelData.active
                    onEntered: drag => {
                        drag.accept(Qt.IgnoreAction);
                        previewDelay.stop();
                        revealWindow.restart();
                    }
                    onPositionChanged: drag => drag.accept(Qt.IgnoreAction)
                    onExited: revealWindow.stop()
                    onDropped: drop => {
                        revealWindow.stop();
                        drop.accepted = false;
                    }
                    Timer {
                        id: revealWindow
                        interval: 550
                        onTriggered: {
                            if (!fileHover.containsDrag || !fileHover.enabled || pin.modelData.active)
                                return;
                            const target = pin.windows.find(w => !w.minimized) || pin.windows[0];
                            if (target && !target.active)
                                desk.taskAction(target.key, false);
                        }
                    }
                }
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
                    color: bar.hoverFill
                    border.color: bar.accent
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
                        anchors.verticalCenterOffset: bar.darkRail ? 0 : (bar.atTop ? -1 : 1) * (pin.down ? 0 : pin.hovered ? -3 : -1)
                        scale: bar.darkRail && pin.down ? .90 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.ms(95); easing.type: Easing.OutCubic } }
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
                            color: Qt.tint(Theme.barColor, bar.activeFill)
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
                        color: bar.accent
                        border.color: Theme.barColor
                        Caption {
                            id: amount
                            anchors.centerIn: parent
                            text: pin.windows.length > 99 ? "99+" : pin.windows.length
                            font.pixelSize: 10
                            font.weight: Font.Bold
                            color: Theme.inkFor(bar.accent)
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
                            model: Math.min(bar.darkRail ? 1 : 3, pin.windows.length)
                            Rectangle {
                                required property int index
                                readonly property bool active: bar.darkRail ? !!pin.modelData.active : !!pin.windows[index]?.active
                                visible: !(active && pins.elastic)
                                width: active ? pins.markerWidth : bar.indicator === 1 ? 5 : 6
                                height: bar.indicator === 1 ? width : active ? (Theme.options.barPillHeight ?? 3) : 3
                                radius: height / 2
                                color: active ? bar.accent : bar.darkRail ? Qt.alpha(bar.ink,.56) : bar.mutedInk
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

    component StatusButton: Click {
        id: cell
        required property string key
        statusControl: true
        width: bar.statusWidth
        readonly property bool moving: status.dragged === cell
        x: moving ? Math.max(0, Math.min(status.width - width, status.point.x - status.offset))
                  : status.preview[key] ?? 0
        z: moving ? 2 : 0
        opacity: moving ? .88 : 1
        Behavior on x {
            enabled: !!status.dragged && !cell.moving
            NumberAnimation { duration: Theme.ms(110); easing.type: Easing.OutCubic }
        }
        onVisibleChanged: if (!visible && moving) status.dragged = null
    }
    component StatusIcon: Icon {
        rotation: -bar.rotation
        color: bar.ink
        size: bar.statusSize
        stroke: bar.statusStroke
        anchors.centerIn: parent
    }
    component QuickStatus: StatusButton {
        contextTarget: key
        onClicked: desk.toggle("quick")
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
            id: sensor
            objectName: "bar-privacy"
            readonly property var source: typeof lumaPrivacy !== "undefined" ? lumaPrivacy : null
            readonly property var audio: source?.microphones || []
            readonly property var video: source?.cameras || []
            visible: audio.length || video.length
            statusControl: true
            width: audio.length && video.length && bar.width >= 520 ? 48 : 28
            text: [audio.length ? "Microphone · " + audio.join(", ") : "",
                   video.length ? "Camera · " + video.join(", ") : ""].filter(Boolean).join("   ")
            onClicked: desk.openSettings("Privacy")
            contentItem: Item {
                Row {
                    anchors.centerIn: parent
                    spacing: 2
                    Icon { visible: sensor.audio.length; name: "mic"; rotation: -bar.rotation
                           size: sensor.width < 30 && sensor.video.length ? 13 : 18; color: bar.light ? "#904504" : "#ffbd65" }
                    Icon { visible: sensor.video.length; name: "video-camera"; rotation: -bar.rotation
                           size: sensor.width < 30 && sensor.audio.length ? 13 : 18; color: bar.light ? "#006949" : "#51d9a8" }
                }
            }
        }
        Click {
            id: recorder
            objectName: "bar-recording"
            readonly property int hours: Math.floor(desk.recordingSeconds / 3600)
            readonly property string elapsed: (hours ? digits(hours) + ":" : "")
                + digits(Math.floor(desk.recordingSeconds / 60) % 60)
                + ":" + digits(desk.recordingSeconds % 60)
            readonly property bool saving: desk.recordingState === 2
            readonly property bool iconOnly: bar.vertical || bar.width < 600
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
                        color: recorder.saving ? Theme.panelMuted : "white"
                    }
                }
            }
        }
        // Keep live StatusNotifierItems separate from pinned launcher apps.
        // On a narrow rail overflow items remain available in Background apps.
        Row {
            id: pinnedTray
            readonly property var entries: typeof trayModel !== "undefined" && trayModel ? trayModel.pinnedItems : []
            readonly property int room: Math.max(0, bar.width - status.width - (edge.visible ? edge.width : 0) -
                                                  (recorder.visible ? recorder.width : 0) - (sensor.visible ? sensor.width + tray.spacing : 0) -
                                                  Math.max(256, bar.width * .45) - bar.sideInset * 2)
            height: tray.height
            spacing: status.gap
            visible: slots.count > 0
            Repeater {
                id: slots
                // NewIcon signals should repaint without replacing the delegate
                // that is currently receiving pointer or keyboard input.
                model: Math.min(pinnedTray.entries.length, Math.floor(pinnedTray.room / (bar.statusWidth + status.gap)))
                Click {
                    id: live
                    required property int index
                    readonly property var entry: pinnedTray.entries[index]
                    property string pressedId: ""
                    objectName: "bar-tray-pin-" + index
                    statusControl: true
                    width: bar.statusWidth
                    text: entry?.title || ""
                    tip: (entry?.tooltip || text) + " · Shift+Right-click to unpin"
                    function invoke(button, modifiers) {
                        if (!entry) return;
                        const pt = mapToGlobal(width / 2, height / 2);
                        if (button === Qt.RightButton && (modifiers & Qt.ShiftModifier)) {
                            trayModel.setPinned(entry.id, false);
                        } else if (button === Qt.MiddleButton) {
                            trayModel.secondaryActivate(entry.id, pt.x, pt.y);
                        } else if (button === Qt.RightButton || entry.menuOnly) {
                            // A native context menu can be dispatched immediately
                            // without ever needing the overlay.
                            trayMenu.open(entry, pt.x, pt.y);
                            if ((trayMenu.busy || trayMenu.title) && desk.popup !== "tray")
                                desk.toggle("tray");
                        } else {
                            trayModel.activate(entry.id, pt.x, pt.y);
                        }
                    }
                    onPressed: pressedId = entry?.id || ""
                    onClicked: if (!pressedId || pressedId === entry?.id) invoke(Qt.LeftButton, 0)
                    Keys.onMenuPressed: invoke(Qt.RightButton, 0)
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton | Qt.MiddleButton
                        onPressed: live.pressedId = live.entry?.id || ""
                        onClicked: event => {
                            if (live.pressedId === live.entry?.id)
                                live.invoke(event.button, event.modifiers);
                        }
                        onWheel: wheel => {
                            if (live.entry)
                                trayModel.scroll(live.entry.id, wheel.angleDelta.y || wheel.angleDelta.x,
                                                 wheel.angleDelta.y ? "vertical" : "horizontal");
                        }
                    }
                    contentItem: Item {
                        rotation: -bar.rotation
                        Image {
                            id: appIcon
                            anchors.centerIn: parent
                            width: bar.statusSize; height: width
                            sourceSize: Qt.size(56, 56)
                            fillMode: Image.PreserveAspectFit
                            source: live.entry?.icon || ""
                        }
                        Rectangle {
                            visible: appIcon.status !== Image.Ready
                            anchors.fill: appIcon
                            radius: 5; color: Qt.tint(Theme.barColor, bar.activeFill)
                            Caption {
                                anchors.centerIn: parent
                                text: live.text.slice(0, 1).toUpperCase()
                                font.weight: Font.DemiBold
                                font.pixelSize: 12
                            }
                        }
                        Rectangle {
                            visible: live.entry?.status === "NeedsAttention"
                            x: appIcon.x + appIcon.width - 5; y: appIcon.y - 1
                            width: 8; height: width; radius: 4
                            color: bar.accent; border.color: Theme.barColor
                        }
                    }
                }
            }
        }
        // Fixed controls stay at the ends. Position the other controls by key
        // so a drag never destroys a button holding a grab or keyboard focus.
        Item {
            id: status
            objectName: "bar-status"
            height: parent.height
            width: layout.total
            readonly property var cells: ({tray: arrow, layout: languageBadge, network: networkButton,
                                           sound: soundButton, battery: powerButton, clock: clock, notifications: bell})
            readonly property var order: Array.from(Theme.options.barTrayOrder || Object.keys(cells))
            readonly property int gap: [2, 1, 4][bar.trayStyle]
            readonly property bool quick: Theme.options.showQuick ?? true
            property Item dragged: null
            property point point
            property real offset
            readonly property var layout: place(order)
            readonly property var proposed: dragged ? destination() : order
            readonly property var preview: dragged ? place(proposed) : layout
            function place(keys) {
                const result = {total: 0};
                for (const key of keys) {
                    const cell = cells[key];
                    if (!cell.visible) continue;
                    if (result.total) result.total += gap;
                    result[key] = result.total;
                    result.total += cell.width;
                }
                return result;
            }
            function destination() {
                if (point.y < 0 || point.y > height || point.x < 0 || point.x > width) return order;
                // Keep disabled or temporarily absent devices in their saved slots.
                const shown = order.filter(k => cells[k].visible);
                const from = shown.indexOf(dragged.key);
                const to = shown.findIndex(k => point.x < layout[k] + cells[k].width + gap / 2);
                if (from < 0 || to < 0 || from === to) return order;
                shown.splice(from, 1);
                shown.splice(to, 0, dragged.key);
                let index = 0;
                return order.map(k => cells[k].visible ? shown[index++] : k);
            }
            // Take the grab from the row, so the original AbstractButton
            // cancels its click and releases the pressed state on drag.
            DragHandler {
                target: null
                acceptedButtons: Qt.LeftButton
                dragThreshold: 7
                cursorShape: Qt.ClosedHandCursor
                grabPermissions: PointerHandler.CanTakeOverFromAnything | PointerHandler.ApprovesCancellation
                onGrabChanged: (transition, point) => status.grab(transition, point)
                onCentroidChanged: if (active) status.point = status.mapFromItem(null, centroid.scenePosition)
            }
            function grab(transition, event) {
                if (transition === PointerDevice.GrabExclusive && !dragged) {
                    const origin = mapFromItem(null, event.scenePressPosition);
                    const key = order.find(k => cells[k].visible && cells[k].contains(cells[k].mapFromItem(status, origin)));
                    if (!key) return;
                    point = mapFromItem(null, event.scenePosition);
                    offset = origin.x - cells[key].x;
                    dragged = cells[key];
                } else if (dragged) {
                    if (transition === PointerDevice.CancelGrabExclusive) dragged = null;
                    if (transition !== PointerDevice.UngrabExclusive) return;
                    point = mapFromItem(null, event.scenePosition);
                    const next = destination();
                    dragged = null;
                    if (next !== order && Theme.store && Theme.store.apply({barTrayOrder: next}) === false)
                        console.warn("Could not save the tray order");
                }
            }
            Rectangle {
                visible: !!status.dragged
                x: status.dragged ? status.preview[status.dragged.key] ?? 0 : 0
                width: status.dragged?.width ?? 0
                height: Math.min(bar.buttonHeight, 34)
                anchors.verticalCenter: parent.verticalCenter
                radius: 7
                color: bar.hoverFill
                border.color: bar.accent
            }
            StatusButton {
                id: arrow
                key: "tray"
                objectName: "bar-tray"
                visible: Theme.options.showTray ?? true
                contextTarget: "taskbar"
                text: "Show hidden icons"
                tip: text + Theme.shortcut(8, " · ")
                onClicked: desk.toggle("tray")
                contentItem: Item {
                    StatusIcon {
                        name: "chevron-up"
                        rotation: (desk.popup === "tray") !== bar.atTop ? 180 : 0
                        Behavior on rotation { NumberAnimation { duration: Theme.ms(120) } }
                    }
                }
            }
            StatusButton {
                id: languageBadge
                key: "layout"
                objectName: "bar-layout"
                visible: Theme.options.showLanguage ?? true
                contextTarget: "layout"
                readonly property string code: (desk.inputLayouts ?? ["us","ir"])[desk.layoutIndex] || "us"
                text: code === "ir" ? "فارسی" : code === "us" ? "English" : code.toUpperCase()
                tip: text + " · Alt+Shift / Super+Space"
                onClicked: desk.switchLayout()
                contentItem: Caption {
                    objectName: "bar-language-label"
                    rotation: -bar.rotation
                    text: languageBadge.code === "ir" ? "FA" : languageBadge.code === "us" ? "EN" : languageBadge.code.toUpperCase()
                    font.pixelSize: bar.compact ? 10 : 11
                    font.weight: Font.Medium
                    fontSizeMode: Text.Fit
                    minimumPixelSize: 8
                }
            }
            QuickStatus {
                id: networkButton
                key: "network"
                objectName: "bar-network-button"
                visible: status.quick && (Theme.options.barNetwork ?? true)
                text: controls.wired ? "Ethernet" : controls.ssid || (controls.wifi ? "Wi-Fi" : "Offline")
                tip: text + Theme.shortcut(4, " · ")
                contentItem: Item {
                    StatusIcon {
                        objectName: "bar-network"
                        name: controls.wired ? "ethernet" : controls.ssid ? "wifi" : "globe"
                        color: controls.wired || controls.ssid ? bar.ink : bar.mutedInk
                    }
                }
            }
            QuickStatus {
                id: soundButton
                key: "sound"
                objectName: "bar-sound-button"
                visible: status.quick && (Theme.options.barSound ?? true)
                text: controls.muted ? "Muted" : controls.volume >= 0 ? "Volume " + controls.volume + "%" : "No audio output"
                tip: text + Theme.shortcut(4, " · ")
                contentItem: Item {
                    StatusIcon {
                        objectName: "bar-volume"
                        name: controls.muted || controls.volume < 0 ? "volume-x"
                            : "volume-" + Math.min(3, Math.ceil(controls.volume * 3 / 100))
                        color: controls.volume < 0 ? bar.mutedInk : bar.ink
                    }
                }
            }
            QuickStatus {
                id: powerButton
                key: "battery"
                objectName: "bar-battery-button"
                visible: status.quick && desk.battery >= 0 && (Theme.options.barBattery ?? true)
                readonly property bool percent: !!Theme.options.barPercent && bar.width >= 680
                width: bar.statusWidth + (percent ? 35 : 0)
                text: "Battery " + desk.battery + "%"
                tip: text + Theme.shortcut(4, " · ")
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent
                        spacing: 5
                        Item {
                            objectName: "bar-battery"
                            rotation: -bar.rotation
                            width: 22
                            height: 12
                            anchors.verticalCenter: parent.verticalCenter
                            Rectangle {
                                width: 19
                                height: 12
                                radius: 3
                                color: "transparent"
                                border.color: bar.ink
                                border.width: 1
                                Rectangle {
                                    x: 3
                                    y: 3
                                    width: Math.round(Math.min(100, Math.max(0, desk.battery)) * .13)
                                    height: 6
                                    radius: 1
                                    color: desk.battery < 15 ? (bar.light ? "#b31821" : "#ff756b") : bar.ink
                                }
                            }
                            Rectangle {
                                x: 20
                                y: 4
                                width: 2
                                height: 4
                                radius: 1
                                color: bar.ink
                            }
                        }
                        Caption {
                            objectName: "bar-battery-label"
                            rotation: -bar.rotation
                            anchors.verticalCenter: parent.verticalCenter
                            visible: powerButton.percent
                            text: desk.battery + "%"
                            font.pixelSize: 11
                        }
                    }
                }
            }
            StatusButton {
                id: clock
                key: "clock"
                objectName: "bar-clock"
                readonly property bool dateEnabled: Theme.options.showDate ?? true
                readonly property bool inlineDate: !bar.vertical && Theme.options.barClock === 1 && dateEnabled && bar.width >= 720
                readonly property int timeWidth: (bar.seconds ? 66 : 46) + (bar.twelveHour ? 25 : 0)
                readonly property int dateWidth: Theme.options.clockDateFormat === 3 ? 94 : 74
                readonly property bool alignRight: bar.darkRail && !bar.vertical && dateEnabled && !inlineDate
                contextTarget: "clock"
                visible: (Theme.options.showClock ?? true) && bar.width >= 440
                width: bar.vertical ? (dateEnabled ? 48 : 36)
                     : inlineDate ? timeWidth + dateWidth + 18
                     : Math.max(timeWidth, dateEnabled ? dateWidth : 0) + (bar.compact ? 4 : 10)
                text: Qt.formatDate(bar.now, "dddd, d MMMM yyyy")
                Accessible.name: timeLabel.text + ", " + text
                onClicked: desk.toggle("calendar")
                contentItem: Item {
                    Item {
                        rotation: -bar.rotation
                        anchors.centerIn: parent
                        width: bar.vertical ? bar.height - 4 : parent.width - 4
                        height: bar.vertical ? parent.width : parent.height
                        Caption {
                            id: timeLabel
                            objectName: "bar-clock-label"
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.verticalCenterOffset: clock.dateEnabled && !clock.inlineDate ? -7 : 0
                            width: clock.inlineDate ? clock.timeWidth + 6 : parent.width
                            horizontalAlignment: clock.alignRight ? Text.AlignRight : Text.AlignHCenter
                            rightPadding: clock.alignRight ? 6 : 0
                            font.pixelSize: bar.compact || bar.darkRail ? 12 : 13
                            font.weight: bar.darkRail ? Font.Medium : Font.DemiBold
                            minimumPixelSize: 9
                            fontSizeMode: Text.Fit
                            text: Qt.formatTime(bar.now, bar.vertical && bar.height < 72 ?
                                (bar.twelveHour ? "h:mm" : "HH:mm") : bar.timeFormat)
                        }
                        Caption {
                            objectName: "bar-date-label"
                            visible: clock.dateEnabled
                            x: clock.inlineDate ? timeLabel.width + 4 : 0
                            width: parent.width - x
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.verticalCenterOffset: clock.inlineDate ? 0 : 8
                            horizontalAlignment: clock.alignRight ? Text.AlignRight : Text.AlignHCenter
                            rightPadding: clock.alignRight ? 6 : 0
                            color: Theme.contrast ? bar.ink : Qt.alpha(bar.ink, bar.darkRail ? .90 : .76)
                            font.pixelSize: bar.compact ? 10 : 11
                            minimumPixelSize: 9
                            fontSizeMode: Text.Fit
                            text: Qt.formatDate(bar.now, bar.vertical ? "dd/MM" : bar.dateFormat)
                        }
                    }
                }
            }
            StatusButton {
                id: bell
                key: "notifications"
                objectName: "bar-notifications"
                visible: Theme.options.showBell ?? true
                contextTarget: "clock"
                readonly property var source: typeof notifications !== "undefined" ? notifications : null
                readonly property int unread: source?.unread ?? 0
                readonly property bool canRing: visible && bar.trayVisible && Theme.animations && !source?.dnd
                readonly property bool ringing: swing.running
                property real angle: 0
                text: unread > 0 ? "Notifications (" + unread + " unread)" : "Notifications"
                tip: text + Theme.shortcut(7, " · ")
                onClicked: desk.toggle("notifications")
                onCanRingChanged: if (!canRing) { swing.stop(); angle = 0; }
                Connections {
                    target: bell.source
                    function onBannerArrived() {
                        if (bell.canRing && !swing.running) swing.start();
                    }
                }
                SequentialAnimation {
                    id: swing
                    NumberAnimation { target: bell; property: "angle"; to: 10; duration: Theme.ms(80); easing.type: Easing.OutSine }
                    NumberAnimation { target: bell; property: "angle"; to: -8; duration: Theme.ms(115); easing.type: Easing.InOutSine }
                    NumberAnimation { target: bell; property: "angle"; to: 4; duration: Theme.ms(100); easing.type: Easing.InOutSine }
                    NumberAnimation { target: bell; property: "angle"; to: 0; duration: Theme.ms(90); easing.type: Easing.OutSine }
                }
                contentItem: Item {
                    rotation: -bar.rotation
                    StatusIcon {
                        id: glyph
                        transformOrigin: Item.Top
                        rotation: bell.angle
                        name: "bell"
                    }
                    Rectangle {
                        objectName: "bar-unread-dot"
                        visible: bell.unread > 0
                        x: glyph.x + glyph.width - 7
                        y: glyph.y
                        width: 8
                        height: width
                        radius: width / 2
                        color: bar.accent
                        border.color: Theme.barColor
                    }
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
                opacity: edge.containsMouse || edge.pressed ? 1 : bar.darkRail ? 0 : .6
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
        border.color: bar.accent
        Caption {
            id: launchText
            color: Theme.panelText
            anchors.centerIn: parent
            width: parent.width - 20
        }
    }
    }
}
