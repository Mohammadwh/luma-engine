pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore as Core

Column {
    id: page
    spacing: 12
    readonly property var manager: typeof quickShellManager !== "undefined" ? quickShellManager : null
    readonly property bool editable: !!manager && !manager.preview
    readonly property var previews: manager?.artPreviews ?? ({})
    readonly property var designs: [
        ["arch","Arch Linux"], ["cachyos","CachyOS"], ["nixos","NixOS"], ["debian","Debian"],
        ["ubuntu","Ubuntu"], ["fedora","Fedora"], ["manjaro","Manjaro"], ["gentoo","Gentoo"],
        ["linuxmint","Linux Mint"], ["opensuse","openSUSE"], ["endeavouros","EndeavourOS"], ["freebsd","FreeBSD"]
    ]
    property string chosen: ""
    property url picture: ""
    property bool compact: false
    property string tint: ""
    property bool loaded: false
    readonly property var art: chosen ? previews[chosen + (compact ? "_small" : "")] : null
    function readSaved() {
        const opts = manager?.terminalOptions ?? ({})
        picture = manager?.terminalLogo ?? ""
        chosen = picture.toString() ? "" : opts.builtin || "arch"
        compact = opts.small ?? false
        tint = opts.tint || ""
        size.value = opts.width || 28
    }
    Component.onCompleted: {
        readSaved()
        if (manager) {
            loaded = Object.keys(previews).length > 0
            manager.loadTerminalArt()
        }
    }
    Connections {
        target: page.manager
        function onArtReady() { page.loaded = true }
    }
    LumaPicker {
        id: picker
        title: "Choose a Fastfetch logo"
        acceptLabel: "Preview"
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        nameFilters: ["Pictures (*.jpg *.jpeg *.png *.webp *.JPG *.JPEG *.PNG *.WEBP)"]
        onAccepted: { page.picture = selectedFile; page.chosen = "" }
    }
    component Glyphs: Item {
        id: holder
        required property var dataSet
        property string ink: ""
        clip: true
        Text {
            anchors.centerIn: parent
            textFormat: holder.ink ? Text.PlainText : Text.StyledText
            text: holder.ink ? holder.dataSet?.text ?? "" : holder.dataSet?.styled ?? ""
            color: holder.ink || "#dce5f6"
            font.family: "monospace"
            font.pixelSize: 16
            font.bold: true
            font.preferShaping: false
            lineHeight: .96
            scale: Math.min(1, holder.width / Math.max(1, implicitWidth),
                            holder.height / Math.max(1, implicitHeight))
        }
    }
    RowLayout {
        width: parent.width
        QuickLabel { text: "Fastfetch logo"; font.pixelSize: Theme.px(18); font.weight: Font.DemiBold; Layout.fillWidth: true }
        QuickLabel {
            visible: !!page.art
            text: (page.art?.columns ?? 0) + " columns  ×  " + (page.art?.rows ?? 0) + " rows"
            color: Theme.muted
        }
    }
    Rectangle {
        width: parent.width; height: 266
        radius: 12; color: "#101520"; border.color: Theme.line
        RowLayout {
            anchors.fill: parent; anchors.margins: 16; spacing: 20
            Item {
                Layout.preferredWidth: Math.min(page.width * .5, page.chosen ?
                    Math.max(126, Math.min(322, (page.art?.columns ?? 36) * 8)) : size.value * 6)
                Layout.fillHeight: true
                Glyphs { anchors.fill: parent; dataSet: page.art; ink: page.tint; visible: !!page.chosen }
                Image {
                    id: logo
                    anchors.fill: parent
                    source: page.picture
                    visible: !page.chosen
                    sourceSize: Qt.size(512,512)
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                }
                QuickLabel {
                    anchors.centerIn: parent; width: parent.width
                    visible: page.chosen ? !page.art : logo.status === Image.Error
                    color: "#c7d5e8"; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                    text: !page.chosen ? "Cannot display image" : page.loaded ? "Install Fastfetch to load this logo." : "Loading ASCII art…"
                }
            }
            Text {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                color: "#dce5f6"; font.family: "monospace"; font.pixelSize: 13
                elide: Text.ElideRight; clip: true
                text: "user @ desktop\n\n── SYSTEM ─────────\nOS     Linux\nWM     Luma\n\n── SESSION ────────\nTERM   Luma Terminal"
            }
        }
    }
    Flow {
        width: parent.width; spacing: 8
        visible: !!page.chosen
        QuickButton { objectName: "art-full"; text: "Full"; primary: !page.compact; framed: true; onClicked: page.compact = false }
        QuickButton { objectName: "art-small"; text: "Compact"; primary: page.compact; framed: true; onClicked: page.compact = true }
        QuickButton { text: "Distro colors"; primary: !page.tint; framed: true; onClicked: page.tint = "" }
        Row {
            spacing: 3
            Repeater {
                model: [["Lavender","#c7a6fa"], ["Ice","#83b7ff"], ["Mint","#7bddbf"],
                        ["Amber","#f4cf8c"], ["Rose","#ff8599"], ["Snow","#ecf0ff"]]
                delegate: AbstractButton {
                    id: swatch
                    required property var modelData
                    objectName: "art-tint-" + modelData[0]
                    readonly property bool current: page.tint === modelData[1]
                    width: 29; height: 34
                    activeFocusOnTab: true; hoverEnabled: true
                    Accessible.name: modelData[0]; Accessible.selected: current
                    ToolTip.text: modelData[0]; ToolTip.visible: hovered; ToolTip.delay: 400
                    onClicked: page.tint = modelData[1]
                    background: Rectangle {
                        color: "transparent"; radius: 16
                        border.color: swatch.current || swatch.visualFocus ? Theme.text : swatch.hovered ? Theme.tint : "transparent"
                        Rectangle {
                            anchors.centerIn: parent; width: 24; height: 24; radius: 12; color: swatch.modelData[1]
                            Icon { anchors.centerIn: parent; visible: swatch.current; name: "check"; color: Theme.inkFor(swatch.modelData[1]); size: 16 }
                        }
                    }
                }
            }
        }
    }
    RowLayout {
        width: parent.width; visible: !page.chosen
        QuickLabel { text: "Image width  " + Math.round(size.value) }
        Slider { id: size; Layout.fillWidth: true; Layout.minimumWidth: 20; from: 12; to: 48; stepSize: 1; value: 28; Accessible.name: "Logo columns" }
    }
    Flow {
        width: parent.width; spacing: 10
        QuickButton {
            objectName: "art-apply"
            text: "Apply"; primary: true
            enabled: page.editable && (page.chosen ? !!page.art : logo.status === Image.Ready)
            onClicked: {
                if (page.chosen) page.manager.setTerminalArt(page.chosen, page.compact, page.tint)
                else page.manager.setTerminalLogo(page.picture, Math.round(size.value), false)
            }
        }
        QuickButton { text: "Choose image…"; framed: true; enabled: page.editable; onClicked: picker.open() }
        QuickButton {
            objectName: "art-restore"
            text: "Restore original"; framed: true
            enabled: page.editable && !!page.manager?.terminalOptions?.original
            onClicked: { page.manager.setTerminalLogo("",28,true); page.readSaved() }
        }
    }
    QuickLabel {
        width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; color: Theme.muted
        text: page.manager?.message || "Apply, then open a new Luma Terminal tab or run fastfetch in Kitty."
    }
    QuickLabel { text: "Fastfetch ASCII art"; font.pixelSize: Theme.px(16); font.weight: Font.DemiBold }
    Grid {
        id: grid
        width: parent.width; spacing: 8
        columns: width >= 704 ? 6 : width >= 452 ? 4 : width >= 330 ? 3 : width >= 218 ? 2 : 1
        Repeater {
            model: page.designs
            delegate: AbstractButton {
                id: card
                required property var modelData
                readonly property string key: modelData[0]
                readonly property bool current: page.chosen === key
                readonly property var preview: page.previews[key + (page.compact ? "_small" : "")]
                objectName: "preset-logo-" + key
                width: Math.floor((grid.width - grid.spacing * (grid.columns-1))/grid.columns)
                height: 132
                activeFocusOnTab: true; hoverEnabled: true
                text: modelData[1]
                Accessible.name: text; Accessible.selected: current
                onClicked: { page.picture = ""; page.chosen = key }
                background: Rectangle {
                    radius: 10
                    color: Qt.tint("#101520", card.current ? Qt.alpha(Theme.accent,.2) : card.hovered ? Theme.hover : "transparent")
                    border.width: card.current || card.visualFocus ? 2 : 1
                    border.color: card.visualFocus ? Theme.text : card.current ? Theme.tint : Theme.line
                }
                contentItem: Item {
                    Glyphs {
                        anchors { top: parent.top; left: parent.left; right: parent.right; margins: 5 }
                        height: 88; dataSet: card.preview
                    }
                    QuickLabel {
                        anchors { bottom: parent.bottom; left: parent.left; right: parent.right; bottomMargin: 4 }
                        horizontalAlignment: Text.AlignHCenter
                        text: card.text; color: card.current && !Theme.light ? Theme.tint : "#dae4f6"
                        font.pixelSize: Theme.px(12); font.weight: Font.DemiBold
                    }
                }
                Rectangle {
                    visible: card.current
                    anchors { top: parent.top; right: parent.right; margins: 6 }
                    width: 18; height: 18; radius: 9; color: Theme.tint
                    Icon { anchors.centerIn: parent; name: "check"; color: Theme.tintInk; size: 14 }
                }
            }
        }
    }
}
