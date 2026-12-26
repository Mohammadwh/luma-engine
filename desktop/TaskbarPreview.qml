pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: card
    objectName: "bar-gallery"
    spacing: 9
    readonly property var prefs: Theme.options
    readonly property var layouts: library.presets
    readonly property int selected: layouts.findIndex(p => Object.keys(p.values).every(k => p.values[k] === prefs[k]))
    readonly property bool vertical: (prefs.barEdge ?? 0) >= 2
    readonly property bool narrow: width < 470
    readonly property bool sizing: sizeControl.pressed || sizeControl.dirty
    readonly property var sample: sizing ? Object.assign({},prefs,dimensions(sizeControl.value)) : prefs
    readonly property var finishes: ["Flat","Soft glow","Gloss","Liquid glass","High relief"]
    readonly property var defaultOrder: Theme.store?.defaults?.barTrayOrder ??
                                        ["tray","layout","network","sound","battery","clock","notifications"]
    readonly property var trayOrder: Array.from(prefs.barTrayOrder ?? defaultOrder)
    TaskbarStyles { id: library }

    // One drag, one undo. The individual icon size remains adjustable below.
    function dimensions(value) {
        const height = Math.round(value);
        return {barHeight:height, barIconSize:Math.min(46,Math.round(24+(height-48)*.61))};
    }
    function applyStyle(index) {
        if (index < 0 || index >= layouts.length) return;
        const values = layouts[index].values;
        // Apply both color and geometry in one undoable edit. Preserve the
        // user's visibility preference, pins and tray order in every layout.
        Theme.store.apply(!values.barAppearance ? values : Object.assign({},values,{
            barHeight:48,barIconSize:24,barSpacing:21,barTrayStyle:0,barFinish:0,
            barOpacity:98,barStroke:0,barStart:0,barStartScale:100,
            barColor:"",barInk:"",barPillColor:"",barActiveColor:"",barStartColor:""
        }));
    }

    // The full preview follows the current desktop. The thumbnails
    // use a common scale so the distinction between layouts stays legible.
    component Piece: Rectangle {
        id: piece
        required property var sample
        property bool statusSurface: false
        readonly property bool frosted: statusSurface && !sample.tiny && Theme.trayFrost(sample.values)
        readonly property real tintAmount: (sample.values.barOpacity ?? 98)/100
        height: sample.thickness-2*sample.pad
        anchors.verticalCenter: parent.verticalCenter
        radius: Math.min(height/2,(sample.values.barRadius || 0)*(sample.tiny ? .45 : .64))
        color: sample.darkRail ? Theme.railTint(sample.values)
             : sample.lens ? Qt.alpha(sample.surface,.28)
             : frosted ? Qt.alpha(sample.surface,(sample.trayStyle === 3 ? .48 : .79)*tintAmount)
             : Qt.alpha(sample.surface,sample.tiny ? .91 : tintAmount)
        border.width: sample.darkRail ? 0 : 1
        border.color: frosted ? Qt.alpha(sample.ink,(sample.trayStyle === 3 ? .21 : .115)*tintAmount)
                    : sample.lens ? "transparent" : Theme.line
        GlassPane {
            previewBackdrop: true
            visible: sample.lens
            forced: sample.lens
            surface: sample.surface
            opacity: piece.tintAmount
        }
        Rectangle {
            visible: piece.frosted && !sample.lens
            anchors.fill: parent; radius: parent.radius
            opacity: piece.tintAmount
            gradient: Gradient {
                GradientStop { position:0; color:sample.trayStyle === 3 ? "#24ffffff" : "#0dffffff" }
                GradientStop { position:1; color:"transparent" }
            }
        }
        Rectangle {
            visible: !sample.tiny && !sample.lens && !piece.frosted && !!sample.values.barFinish
            anchors.fill: parent; radius: parent.radius
            gradient: Gradient {
                GradientStop { position:0; color:sample.values.barFinish === 1 ? "#35ffffff" : "#7affffff" }
                GradientStop { position:.49; color:sample.values.barFinish === 2 ? "#32ffffff" : "transparent" }
                GradientStop { position:.51; color:sample.values.barFinish === 2 ? "#39000000" : "transparent" }
                GradientStop { position:1; color:sample.values.barFinish === 4 ? "#78000000" : "#10000000" }
            }
        }
    }
    component Mini: Item {
        id: mini
        required property var values
        property bool tiny: false
        readonly property bool side: !tiny && (values.barEdge ?? 0) >= 2
        readonly property bool far: [0,3].includes(values.barEdge ?? 0)
        readonly property int geometry: values.barShape ?? 0
        readonly property bool labels: !!values.barLabels && !side
        readonly property bool finder: !!values.barFinder && !side
        readonly property bool lens: !tiny && (Theme.liquid || values.barFinish === 3)
        readonly property bool darkRail: Theme.darkRail(values)
        readonly property int trayStyle: values.barTrayStyle ?? 0
        readonly property int thickness: tiny ? 24 : Math.round((values.barHeight ?? 48)*.64)
        readonly property int pad: tiny ? 0 : Math.min(Math.round((values.barMargin ?? 0)*.64),Math.max(0,(thickness-26)/2))
        readonly property int size: Math.max(6,Math.min(tiny ? 13 : Math.round((values.barIconSize ?? 24)*.64),thickness-2*pad-5,Math.floor(rail.width/(tiny ? 11 : 9))))
        readonly property int gap: tiny ? Math.min(7,rail.width/22) : Math.max(5,Math.round((values.barSpacing ?? 21)*.55))
        readonly property int count: side || labels || finder ? 2 : tiny ? 3 : rail.width < 460 ? 3 : 5
        readonly property color surface: Theme.barSurface(values)
        readonly property color ink: Theme.barForeground(values)
        readonly property color accent: Theme.barHighlight(values)
        Item {
            id: rail
            width: mini.side ? parent.height : parent.width
            height: mini.thickness
            rotation: mini.side ? 90 : 0
            anchors.centerIn: parent
            anchors.verticalCenterOffset: mini.tiny || mini.side ? 0 : (mini.far ? 1 : -1)*(parent.height-height)/2
            anchors.horizontalCenterOffset: mini.side ? (mini.far ? 1 : -1)*(parent.width-height)/2 : 0
            Piece { sample: mini;
                visible: mini.geometry < 3
                statusSurface: mini.geometry === 0
                x: mini.geometry === 0 ? 0 : group.x-5
                width: mini.geometry === 0 ? rail.width : mini.geometry === 2 ? apps.x*group.scale-2 : group.width*group.scale+10
            }
            Piece { sample: mini; visible: mini.geometry === 2; x:group.x+apps.x*group.scale-3; width:apps.width*group.scale+8 }
            Piece {
                sample: mini; statusSurface: true
                visible: (mini.geometry === 1 || mini.geometry === 2 || (mini.geometry === 3 && frosted)) && status.width > 0
                x:status.x-5; width:status.width+10
            }
            Row {
                id: group
                anchors.verticalCenter: parent.verticalCenter
                transformOrigin: Item.Left
                scale: Math.max(0,Math.min(1,(status.x-21)/Math.max(1,width)))
                x: mini.values.taskbarLeft || mini.finder ? 8 : Math.max(8,Math.min((parent.width-width)/2,status.x-width-13))
                spacing: mini.geometry === 2 ? Math.max(11,mini.gap) : mini.gap
                Item {
                    width: mini.size; height: width
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle {
                        anchors.fill: parent; anchors.margins: -3; radius: 5
                        color: mini.surface; visible: mini.geometry === 3
                    }
                    StartLogo {
                        fluent: !!mini.values.barAppearance
                        logoStyle: mini.values.barAppearance && mini.tiny ? 0 : Theme.options.barStart ?? 0
                        rotation: -rail.rotation
                        anchors.centerIn: parent
                        width: parent.width*Math.min(1.3,(card.prefs.barStartScale ?? 100)/100)
                        height: width
                    }
                }
                QuickLabel {
                    visible: mini.finder && rail.width >= 148
                    anchors.verticalCenter: parent.verticalCenter
                    color: mini.ink
                    text: mini.tiny || rail.width < 440 ? "File   Go" : "Finder    File    Go    Window"
                    font.pixelSize: mini.tiny ? 8 : 10
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !mini.side && !mini.tiny && (mini.values.showSearch ?? true) && rail.width >= 490
                    width: mini.values.barSearch === 1 ? 18 : 74
                    height: 17; radius: 9
                    color: mini.values.barAppearance && mini.values.barSearch === 1 ? "transparent" : Qt.alpha(mini.ink,.14)
                    Icon { name:"search"; size:10; x:4; anchors.verticalCenter:parent.verticalCenter; color:mini.ink }
                }
                Row {
                    id: apps
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: mini.gap
                    Repeater {
                        model: mini.count
                        Item {
                            id: app
                            required property int index
                            width: mini.size + (mini.labels ? (mini.tiny ? 11 : Math.min(42,rail.width/14)) : 0)
                            height: mini.size
                            Rectangle {
                                visible: app.index === 0 || mini.geometry === 3 || mini.labels
                                anchors.fill: parent; anchors.margins: -Math.min(3,mini.gap/2)
                                radius: (mini.values.barButtonRadius ?? 7)*.45
                                color: app.index ? mini.surface : mini.values.barActiveColor || Qt.alpha(mini.ink,mini.darkRail ? .095 : .15)
                            }
                            Image {
                                width: mini.size; height: width
                                rotation: -rail.rotation
                                source: Theme.icon(["folder","browser","terminal","photos","gear"][app.index])
                                sourceSize: Qt.size(48,48)
                            }
                            QuickLabel {
                                visible:mini.labels && !mini.tiny
                                x:mini.size+3; width:Math.max(0,parent.width-x)
                                text:app.index ? "Browser" : "Files"
                                font.pixelSize:9; anchors.verticalCenter: parent.verticalCenter
                            }
                            Rectangle {
                                visible: mini.values.barIndicator !== 2 && app.index < 3
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: mini.size/2 + rail.height/2-mini.pad-3
                                height:2; radius:1
                                width: app.index || mini.values.barIndicator === 1 ? 2 : Math.min(mini.size,(mini.values.barPillWidth ?? 19)*.5)
                                color: app.index ? mini.ink : mini.accent
                            }
                        }
                    }
                }
            }
            Item {
                id: status
                anchors.verticalCenter: parent.verticalCenter
                x: rail.width-width-8
                width: Math.min(statusRow.width,rail.width*.54)
                height: rail.height
                opacity: mini.values.barTrayHover ? .4 : 1
                readonly property var glyphs: ({tray:"chevron-up",network:mini.tiny ? "wifi" : "ethernet",
                                                sound:"volume-2",battery:"battery",notifications:"bell"})
                readonly property bool quick: mini.values.showQuick ?? true
                readonly property var shown: ({
                    tray:mini.values.showTray ?? true, layout:mini.values.showLanguage ?? true,
                    network:quick && (mini.values.barNetwork ?? true), sound:quick && (mini.values.barSound ?? true),
                    battery:quick && (mini.values.barBattery ?? true), clock:mini.values.showClock ?? true,
                    notifications:mini.values.showBell ?? true
                })
                Row {
                    id: statusRow
                    anchors.verticalCenter: parent.verticalCenter
                    transformOrigin: Item.Left
                    scale: Math.min(1,status.width/Math.max(1,width))
                    spacing: mini.side ? 3 : [8,5,11][mini.values.barTray ?? 0] + [0,1,-1,0][mini.trayStyle]
                    Repeater {
                        model: (mini.tiny ? ["network"] : card.trayOrder).filter(key => status.shown[key])
                        Item {
                            id: badge
                            required property string modelData
                            readonly property bool clock: modelData === "clock"
                            readonly property bool date: clock && (mini.values.showDate ?? true)
                            readonly property bool inlineDate: date && !mini.side && mini.values.barClock === 1
                            readonly property int size: mini.tiny ? 9 : mini.side ? 10 : 13
                            width: clock ? (inlineDate ? 80 : mini.side ? 23 : date ? 46 : 30) : size
                            height: mini.tiny ? 10 : 22
                            rotation: -rail.rotation
                            Icon {
                                anchors.centerIn: parent
                                name: status.glyphs[badge.modelData] || ""
                                visible: !!name
                                size: badge.size; stroke: Theme.contrast ? 1.95 : 1.55; color: mini.ink
                            }
                            QuickLabel {
                                visible: badge.clock || badge.modelData === "layout"
                                anchors.centerIn: parent
                                anchors.verticalCenterOffset: badge.date && !badge.inlineDate ? -5 : 0
                                anchors.horizontalCenterOffset: badge.inlineDate ? -24 : 0
                                text: badge.clock ? "10:28" : "EN"
                                font.pixelSize: badge.clock && !mini.side ? 10 : 8
                                font.weight: badge.clock ? Font.DemiBold : Font.Medium
                                color: mini.ink
                            }
                            QuickLabel {
                                visible: badge.date
                                anchors.centerIn: parent
                                anchors.horizontalCenterOffset: badge.inlineDate ? 16 : 0
                                anchors.verticalCenterOffset: badge.inlineDate ? 0 : 5
                                text: mini.side ? "12/08" : "12/08/2026"
                                font.pixelSize: 8; color: Qt.alpha(mini.ink,.72)
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        width: card.width
        height: card.vertical ? 172 : 108
        radius:10
        color: Theme.panel
        WallpaperView { anchors.fill:parent; anchors.margins:1; sample:true }
        Rectangle { anchors.fill:parent; color:"#30060912"; border.color:Theme.line; radius:10 }
        Mini { anchors.fill:parent; anchors.margins:7; values:card.sample; clip:true }
        Rectangle {
            height:24; width: caption.implicitWidth+20; radius:12; color:"#a5101420"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: card.vertical ? 0 : (card.prefs.barEdge === 1 ? 22 : -22)
            QuickLabel {
                id: caption; anchors.centerIn:parent; color: "white"
                text: card.selected >= 0 ? card.layouts[card.selected].name : "Custom"
                font.pixelSize:12; font.weight:Font.Medium
            }
        }
    }
    Grid {
        id: gallery
        width: card.width
        columns: width >= 670 ? 4 : width >= 310 ? 2 : 1
        spacing: 7
        Repeater {
            model: [6, 7, 0, 1, 2, 3, 4, 5]
            AbstractButton {
                id: preset
                required property int modelData
                readonly property int index: modelData
                readonly property var layoutEntry: card.layouts[index]
                readonly property bool current: card.selected === index
                objectName: "bar-preset-" + index
                height:73
                width: (gallery.width+gallery.spacing)/gallery.columns-gallery.spacing
                text: layoutEntry.name
                Accessible.name: text + " taskbar layout"
                Accessible.selected: current
                hoverEnabled:true
                onClicked: card.applyStyle(index)
                background: Rectangle {
                    radius:9
                    color: preset.current ? Qt.tint(Theme.panel,Qt.alpha(Theme.accent,.32)) : preset.hovered ? Theme.hover : "#0dffffff"
                    border.width: preset.current ? 2 : 1
                    border.color: preset.visualFocus ? Theme.text : preset.current ? Theme.tint : Theme.line
                }
                contentItem: Item {
                    Mini { width: Math.min(parent.width-20,210); anchors.horizontalCenter:parent.horizontalCenter; y:5; height:34; tiny:true; values:preset.layoutEntry.values; clip:true }
                    QuickLabel { x:12; y:38; width:parent.width-36; height:28; text:preset.text; font.pixelSize:Theme.px(13); fontSizeMode:Text.HorizontalFit; minimumPixelSize:10 }
                    Icon { visible:preset.current; name:"check"; color:Theme.tint; size:15; anchors.right:parent.right; anchors.rightMargin:10; y:45 }
                }
            }
        }
    }
    Rectangle {
        width:card.width; height:card.narrow ? 98 : 58
        color:"#0cffffff"; radius:9; border.color:Theme.line
        GridLayout {
            anchors.fill:parent; anchors.leftMargin:14; anchors.rightMargin:10
            columns:card.narrow ? 1 : 2; columnSpacing:20; rowSpacing:0
            RowLayout {
                Layout.fillWidth:true
                spacing:9
                QuickLabel { text:"Taskbar size"; font.pixelSize:Theme.px(13) }
                QuickSlider {
                    id:sizeControl
                    Accessible.name:"Taskbar size"
                    objectName:"appearance-barHeight"
                    Layout.fillWidth:true; Layout.minimumWidth:44
                    from:44; to:84; unit:" px"
                    reading: card.prefs.barHeight ?? 48
                    onCommit: n => Theme.store.apply(card.dimensions(n))
                }
                QuickLabel { text:Math.round(sizeControl.value)+" px"; color:Theme.tint; font.pixelSize:Theme.px(13) }
                QuickButton {
                    text:"Reset size"; glyph:"refresh-cw"; iconSize:14; width:28; height:28
                    objectName:"reset-barHeight"
                    onClicked:Theme.store.apply(card.dimensions(48))
                }
            }
            RowLayout {
                Layout.fillWidth:card.narrow
                QuickLabel { text:"Finish"; font.pixelSize:Theme.px(13) }
                PreferenceSelect {
                    objectName:"appearance-barFinish"
                    Accessible.name:"Taskbar finish"
                    Layout.fillWidth:card.narrow
                    Layout.preferredWidth:Math.min(205,Math.max(123,card.width*.23))
                    model:card.finishes
                    currentIndex:card.prefs.barFinish ?? 0
                    onActivated: index => Theme.store.apply({barFinish:index})
                }
            }
        }
    }
    RowLayout {
        visible: card.trayOrder.join() !== Array.from(card.defaultOrder).join()
        width: card.width
        QuickLabel {
            Layout.fillWidth: true
            text: "Reset tray order"
            font.pixelSize: Theme.px(13); color: Theme.muted
        }
        QuickButton {
            objectName: "reset-barTrayOrder"
            text: "Reset tray order"; glyph: "refresh-cw"; iconSize: 14
            Layout.preferredWidth: 28; Layout.preferredHeight: 28
            onClicked: Theme.store.resetKeys(["barTrayOrder"])
        }
    }
}
