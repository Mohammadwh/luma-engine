pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore as Core

Column {
    id: page
    spacing: 14
    readonly property var manager: typeof quickShellManager !== "undefined" ? quickShellManager : null
    property url chosen: ""
    readonly property bool editable: !!manager && !manager.preview
    LumaPicker {
        id: picker
        title: "Choose a Fastfetch logo"
        acceptLabel: "Preview"
        currentFolder: Core.StandardPaths.writableLocation(Core.StandardPaths.PicturesLocation)
        nameFilters: ["Pictures (*.jpg *.jpeg *.png *.webp *.JPG *.JPEG *.PNG *.WEBP)"]
        onAccepted: page.chosen = selectedFile
    }
    QuickLabel { text: "Fastfetch logo"; font.pixelSize: Theme.px(18); font.weight: Font.DemiBold }
    Rectangle {
        width: parent.width; height: 236
        radius: 12; color: "#101116"; border.color: Theme.line
        RowLayout {
            anchors.fill: parent; anchors.margins: 20; spacing: 24
            Image {
                id: logo
                source: page.chosen.toString() ? page.chosen : page.manager?.terminalLogo ?? ""
                Layout.preferredWidth: Math.min(page.width * .42, size.value * 5)
                Layout.preferredHeight: 176
                sourceSize: Qt.size(512,512)
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                Icon { anchors.centerIn: parent; visible: logo.status !== Image.Ready; name: "terminal"; size: 42; color: "#96c9ff" }
            }
            Text {
                Layout.fillWidth: true
                color: "#dce5f6"; font.family: "monospace"; font.pixelSize: 13
                elide: Text.ElideRight
                text: "user @ desktop\n\n── SYSTEM ─────────\nOS     Linux\nWM     Luma\n\n── SESSION ────────\nTERM   Luma Terminal"
            }
        }
        Text { anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: 12; color: "#9badcc"; text: "Preview" }
    }
    DesignShelf {
        category: "logo"
        width: parent.width
        heading: "Built-in logos"
        entries: ["Luma","Planet","Code","Terminal","Photos","Browser","Music","Cube"].map(name => {
            const path=Qt.resolvedUrl("logos/"+name.toLowerCase()+".png").toString()
            return {key:path,name:name,icon:path}
        })
        selected: page.chosen.toString()
        onPick: entry => page.chosen=entry.key
    }
    Rectangle {
        width: parent.width; height: actions.implicitHeight+32
        radius: 9; color: "#0dffffff"; border.color: Theme.line
        Column {
            id: actions
            x: 16; y: 16; width: parent.width-32; spacing: 12
            RowLayout {
                width: parent.width
                QuickLabel { text: "Width  " + Math.round(size.value) }
                Slider { id: size; Layout.fillWidth: true; Layout.minimumWidth: 20; from: 12; to: 48; stepSize: 1; value: 28; Accessible.name: "Logo columns" }
            }
            Flow {
                width: parent.width; spacing: 10
                QuickButton { text: "Choose image"; showLabel:true; glyph: "image"; framed: true; enabled: page.editable; onClicked: picker.open() }
                QuickButton {
                    text: "Apply"; primary: true
                    enabled: page.editable && logo.status === Image.Ready
                    onClicked: page.manager.setTerminalLogo(logo.source, Math.round(size.value), false)
                }
                QuickButton {
                    text: "Restore original"; framed: true; enabled: page.editable
                    onClicked: { page.chosen = ""; page.manager.setTerminalLogo("",28,true) }
                }
            }
            QuickLabel {
                width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; color: Theme.muted
                text: "Use a PNG, JPEG or WebP. Open a new Luma Terminal tab to see the change. Kitty also uses this Fastfetch logo."
            }
            QuickLabel { width: parent.width; wrapMode: Text.Wrap; elide: Text.ElideNone; text: page.manager?.message ?? ""; visible: !!text }
        }
    }
}
