pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Column {
    id: home
    objectName: "settings-home-page"
    signal navigate(string section, string subpage)
    readonly property var info: controls.systemInfo
    readonly property bool paired: width >= Theme.px(605)
    readonly property bool small: width < Theme.px(445)
    readonly property int gap: 14
    readonly property int tileWidth: paired ? Math.floor((width - gap) / 2) : width
    readonly property int lineHeight: Math.max(width >= 950 ? 65 : 54, Theme.px(54))
    readonly property string connection: controls.ssid || (controls.wired ? "Ethernet" :
        controls.wifiAvailable ? "Wi-Fi" : "Network")
    readonly property string connectionState: controls.ssid || controls.wired ? "Connected" :
        controls.airplane ? "Airplane mode" : controls.wifiAvailable && !controls.wifi ? "Wi-Fi off" : "Not connected"
    spacing: gap
    readonly property var prefs: typeof lumaSession !== "undefined" ? lumaSession : null
    property var resources: ({})
    Timer {
        interval: 12000; repeat: true; triggeredOnStart: true
        running: home.visible && home.Window.active && typeof home.prefs?.resources === "function"
        onTriggered: home.resources = home.prefs.resources()
    }

    component Nav: AbstractButton {
        id: nav
        required property string targetPage
        property string subpage: ""
        property string glyph
        property string detail
        property bool colored: false
        property bool arrow: true
        hoverEnabled: true
        activeFocusOnTab: true
        implicitHeight: home.lineHeight
        Accessible.name: text
        Accessible.description: detail
        onClicked: home.navigate(targetPage, subpage)
        background: Rectangle {
            radius: 7
            color: nav.down ? Theme.line : nav.hovered ? Theme.hover : "transparent"
            border.color: nav.visualFocus ? Theme.tint : "transparent"
        }
        contentItem: RowLayout {
            spacing: 12
            Icon {
                Layout.leftMargin: 12
                name: nav.glyph
                size: nav.colored ? 23 : 19
                color: nav.colored ? Theme.tint : Theme.panelText
            }
            Column {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 3
                QuickLabel {
                    width: parent.width
                    text: nav.text
                    color: Theme.panelText
                    font.weight: nav.detail ? Font.DemiBold : Font.Normal
                }
                QuickLabel {
                    visible: !!text
                    width: parent.width
                    text: nav.detail
                    color: Theme.panelMuted
                    font.pixelSize: Theme.px(12)
                }
            }
            Icon {
                Layout.rightMargin: 12
                visible: nav.arrow
                color: Theme.panelMuted
                size: 15
                name: "chevron-right"
            }
        }
    }

    component Panel: Rectangle {
        width: home.tileWidth
        color: Qt.alpha(Theme.panel, Theme.liquid ? .64 : .93)
        radius: 12
        border.color: Theme.line
    }
    component Heading: QuickLabel {
        color: Theme.panelText
        width: parent.width - 34
        x: 17
        height: home.lineHeight
        font.pixelSize: Theme.px(17)
        font.weight: Font.DemiBold
    }

    // The device and connection summary also serve as shortcuts.
    RowLayout {
        width: home.width
        spacing: 10
        AbstractButton {
            id: computer
            objectName: "home-system"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: Math.max(88, Theme.px(76))
            hoverEnabled: true
            Accessible.name: "System information"
            onClicked: home.navigate("System", "")
            background: Rectangle {
                radius: 8
                color: computer.hovered ? Theme.hover : "transparent"
                border.color: computer.visualFocus ? Theme.tint : "transparent"
            }
            contentItem: RowLayout {
                spacing: 15
                Item {
                    Layout.leftMargin: 3
                    implicitWidth: home.width < 330 ? 80 : 116
                    implicitHeight: Math.round(implicitWidth * .65)
                    Rectangle {
                        width: parent.width
                        height: Math.round(width * .56)
                        color: "#08090e"
                        radius: 5
                        border.color: Theme.rim
                        WallpaperView {
                            anchors.fill: parent
                            anchors.margins: 3
                            sample: true
                        }
                    }
                    Rectangle {
                        width: parent.width * .19; height: parent.height * .09
                        anchors.bottom: stand.top
                        anchors.horizontalCenter: parent.horizontalCenter
                        color: Theme.muted
                    }
                    Rectangle {
                        id: stand
                        width: parent.width * .42; height: 3; radius: 2
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        color: Theme.text
                    }
                }
                Column {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 4
                    QuickLabel {
                        width: parent.width
                        font.weight: Font.DemiBold
                        font.pixelSize: Theme.px(18)
                        text: home.info.system || "Linux"
                    }
                    QuickLabel {
                        width: parent.width
                        text: ("Luma Eclipse " + (home.info.version || "")).trim()
                        font.pixelSize: Theme.px(13)
                        color: Theme.muted
                    }
                    QuickLabel {
                        width: parent.width
                        text: "System information"
                        color: Theme.tint
                        font.pixelSize: Theme.px(13)
                    }
                }
            }
        }
        Nav {
            objectName: "home-updates"
            visible: typeof lumaUpdate !== "undefined" && home.width >= Theme.px(660)
            Layout.preferredWidth: Math.min(home.width * .27, 214)
            targetPage: "Updates"
            glyph: "refresh-cw"
            colored: true
            text: "Luma updates"
            detail: visible && lumaUpdate.available ? lumaUpdate.latest + " available" : "Check for updates"
        }
        Nav {
            objectName: "home-network"
            visible: !home.small
            Layout.preferredWidth: Math.min(home.width * (home.width >= Theme.px(660) ? .26 : .39), 240)
            targetPage: "Network"
            glyph: controls.ssid ? "wifi" : controls.wired ? "ethernet" : "globe"
            colored: true
            text: home.connection
            detail: home.connectionState
        }
    }

    Grid {
        columns: home.paired ? 2 : 1
        spacing: home.gap
        Panel {
            height: home.lineHeight * 6 + 8
            Column {
                width: parent.width
                Heading { text: "Recommended settings" }
                Repeater {
                    model: [
                        ["Displays", "monitor", "Displays", "", "Scale and resolution"],
                        ["Sound", "volume-2", "Sound", "", controls.volume >= 0 ?
                            (controls.muted ? "Muted" : "Volume  " + controls.volume + "%") : "Output and input devices"],
                        ["Default apps", "grid", "Apps", "defaults", "File types and links"],
                        ["Notifications", "bell", "Notifications", "", controls.focus ? "Do not disturb" : "Banners and previews"],
                        home.small ? ["Network", "globe", "Network", "", home.connectionState]
                                   : ["Bluetooth", "bluetooth", "Bluetooth", "", controls.bluetoothAvailable ?
                                        (controls.bluetooth ? "On" : "Off") : "Devices"]
                    ]
                    Nav {
                        required property var modelData
                        objectName: "home-" + (subpage || targetPage.toLowerCase())
                        x: 5
                        width: parent.width - 10
                        text: modelData[0]
                        glyph: modelData[1]
                        targetPage: modelData[2]
                        subpage: modelData[3]
                        detail: modelData[4]
                    }
                }
            }
        }
        Panel {
            height: home.lineHeight * 6 + 8
            Column {
                width: parent.width
                Heading { text: "Personalize your desktop" }
                AbstractButton {
                    id: wallpaper
                    objectName: "home-background"
                    x: 16
                    width: parent.width - 32
                    height: home.lineHeight * 2 + 8
                    hoverEnabled: true
                    Accessible.name: "Change desktop background"
                    onClicked: home.navigate("Personalization","background")
                    background: Rectangle {
                        color: Theme.base
                        radius: 6
                        border.color: wallpaper.visualFocus || wallpaper.hovered ? Theme.tint : Theme.line
                        WallpaperView { anchors.fill: parent; anchors.margins: 2; sample: true }
                    }
                    contentItem: Item {
                        Rectangle {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 10
                            width: 31; height: 31; radius: 6
                            color: "#c1151525"
                            Icon { anchors.centerIn: parent; name: "image"; size: 17; color: "white" }
                        }
                    }
                }
                Row {
                    x: 17
                    height: home.lineHeight
                    spacing: 3
                    Repeater {
                        model: Theme.palettes
                        AbstractButton {
                            id: swatch
                            required property int index
                            required property var modelData
                            objectName: "home-theme-" + index
                            readonly property bool selected: index === Theme.palette
                            width: Math.min(37, Math.floor((parent.parent.width - 34 - parent.spacing * (Theme.palettes.length - 1)) / Theme.palettes.length))
                            height: width
                            anchors.verticalCenter: parent.verticalCenter
                            hoverEnabled: true
                            Accessible.name: modelData[0]
                            Accessible.selected: selected
                            ToolTip.text: modelData[0]
                            ToolTip.visible: hovered
                            enabled: !!Theme.store
                            onClicked: Theme.store.apply(Theme.paletteChange(index))
                            background: Rectangle {
                                radius: width/2
                                color: "transparent"
                                border.width: 2
                                border.color: swatch.visualFocus ? Theme.text : swatch.selected ? Theme.tint : swatch.hovered ? Theme.muted : "transparent"
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    radius: width/2
                                    color: swatch.modelData[2]
                                    Icon { visible: swatch.selected; anchors.centerIn: parent; name: "check"; size: Math.min(16,parent.width); color: Theme.inkFor(swatch.modelData[2]); stroke: 2.5 }
                                }
                            }
                        }
                    }
                }
                Nav {
                    objectName: "home-personalization"
                    x: 5; width: parent.width - 10
                    text: "Personalization"; glyph: "image"
                    targetPage: "Personalization"
                }
                Nav {
                    objectName: "home-widgets"
                    x: 5; width: parent.width - 10
                    text: "Desktop widgets"; glyph: "grid"
                    targetPage: "Personalization"; subpage: "widgets"
                }
            }
        }
    }
    QuickLabel {
        visible: !!text
        text: Theme.store?.error || ""
        width: parent.width
        color: Theme.tint
        wrapMode: Text.Wrap
    }

    Grid {
        columns: home.width >= Theme.px(805) ? 4 : home.small ? 1 : 2
        spacing: home.gap
        Repeater {
            model: [["Taskbar","monitor","taskbar"],["QuickShell","mixer","quickshell"],["Store","download","store"],["Terminal logo","terminal","","Terminal"]]
            Panel {
                id: shortcut
                required property var modelData
                width: Math.floor((home.width - (parent.columns-1)*home.gap)/parent.columns)
                height: home.lineHeight + 8
                Nav {
                    anchors.fill: parent
                    anchors.margins: 4
                    objectName: "home-" + subpage
                    targetPage: shortcut.modelData[3] || "Personalization"
                    subpage: shortcut.modelData[2]
                    text: shortcut.modelData[0]
                    glyph: shortcut.modelData[1]
                    colored: true
                }
            }
        }
    }

    Grid {
        columns: home.paired ? 2 : 1
        spacing: home.gap
        Repeater {
            model: [
                ["Memory", "mixer", home.resources.memory, home.resources.available],
                ["Home storage", "hard-drive", home.resources.capacity, home.resources.free]
            ]
            AbstractButton {
                id: meter
                required property var modelData
                readonly property real capacity: Number(modelData[2] || 0)
                readonly property real available: Number(modelData[3] || 0)
                readonly property real percent: Math.min(1,Math.max(0,1 - available / (capacity || 1)))
                function amount(value) { return (value/1073741824).toLocaleString(Qt.locale(),"f",1) + " GiB"; }
                visible: capacity > 0 && modelData[3] !== undefined
                width: home.tileWidth
                height: home.lineHeight + 40
                hoverEnabled: true
                Accessible.name: modelData[0] + " " + usage.text
                onClicked: home.navigate("System", "")
                background: Rectangle {
                    color: meter.hovered ? Theme.hover : "#0affffff"
                    radius: 11
                    border.color: meter.visualFocus ? Theme.tint : Theme.line
                }
                contentItem: Column {
                    leftPadding: 16
                    topPadding: (meter.height - line.height - usage.height - 23) / 2
                    spacing: 9
                    RowLayout {
                        id: line
                        width: parent.width - 32
                        spacing: 9
                        Icon { name: meter.modelData[1]; size: 17 }
                        QuickLabel { text: meter.modelData[0]; Layout.fillWidth: true; Layout.minimumWidth: 0; font.weight: Font.DemiBold }
                        QuickLabel { text: Math.round(meter.percent*100) + "%"; color: Theme.tint }
                    }
                    Rectangle {
                        width: parent.width - 32
                        height: 5; radius: 3
                        color: Theme.line
                        Rectangle {
                            width: parent.width * meter.percent
                            height: 5; radius: 3
                            color: meter.percent >= .95 ? (Theme.panelLight ? "#b34212" : "#ffa879") : Theme.tint
                        }
                    }
                    QuickLabel {
                        id: usage
                        text: meter.amount(meter.available) + " free of " + meter.amount(meter.capacity)
                        width: parent.width - 32
                        color: Theme.muted
                        font.pixelSize: Theme.px(12)
                    }
                }
            }
        }
    }
}
