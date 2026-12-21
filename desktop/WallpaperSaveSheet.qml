pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: sheet
    required property var hub
    signal created(string name)
    property bool creating: false
    property bool include: false
    property string warning: ""
    readonly property var names: (include ? ["Saved"] : []).concat(hub.collections.filter(name => name !== "Saved"))
    parent: Overlay.overlay
    modal: true; dim: true; focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: Math.min(450, parent.width - 32)
    height: Math.min(parent.height - 58, layout.implicitHeight + 34)
    x: Math.round((parent.width-width)/2)
    y: parent.height-height-14
    padding: 17
    Overlay.modal: Rectangle { color: "#8404050d" }
    background: Rectangle { color: Theme.panel; radius: 16; border.color: Theme.line }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.ms(120) }
        NumberAnimation { property: "scale"; from: .96; to: 1; duration: Theme.ms(155); easing.type: Easing.OutCubic }
    }
    function showList() {
        warning = ""
        creating = false
        include = true
        open()
    }
    function startNew(withItem) {
        include = withItem
        creating = true
        warning = ""
        field.clear()
        if (!opened) open()
        Qt.callLater(() => field.forceActiveFocus())
    }
    function submit() {
        if (!field.text.trim().length) return
        if (!hub.create(field.text, include)) {
            warning = hub.error
            return
        }
        created(field.text.trim().replace(/\s+/g," "))
        close()
    }
    contentItem: ColumnLayout {
        id: layout
        spacing: 12
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            width: 36; height: 4; radius: 2; color: Theme.line
        }
        RowLayout {
            spacing: 12
            Image {
                visible: sheet.include
                source: visible ? sheet.hub.current.thumb || "" : ""
                Layout.preferredWidth: 68; Layout.preferredHeight: 46
                sourceSize: Qt.size(148,100); autoTransform: true
                fillMode: Image.PreserveAspectCrop; clip: true
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                QuickLabel {
                    Layout.fillWidth: true
                    text: sheet.creating ? "New collection" : sheet.hub.saved ? "Saved" : "Save to collection"
                    font.pixelSize: Theme.px(18); font.weight: Font.DemiBold
                }
                QuickLabel {
                    visible: sheet.include
                    Layout.fillWidth: true
                    text: sheet.hub.current.name || ""
                    color: Theme.muted; font.pixelSize: Theme.px(12)
                }
            }
            QuickButton { glyph: "x"; text: "Close"; onClicked: sheet.close() }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        TextField {
            id: field
            objectName: "wall-collection-name"
            Layout.fillWidth: true
            visible: sheet.creating
            font.family: Theme.fontFamily; font.pixelSize: Theme.px(15)
            color: Theme.text; placeholderTextColor: Theme.muted
            maximumLength: 56
            placeholderText: "Collection name"
            selectByMouse: true
            leftPadding: 12; implicitHeight: 42
            background: Rectangle {
                radius: 7; color: Theme.base
                border.color: field.activeFocus ? Theme.tint : Theme.line
            }
            onTextEdited: sheet.warning = ""
            onAccepted: sheet.submit()
        }
        QuickButton {
            objectName: "wall-new-in-sheet"
            visible: !sheet.creating
            Layout.fillWidth: true
            text: "+   New collection"; ink: Theme.tint; framed: true
            onClicked: sheet.startNew(true)
        }
        ListView {
            id: albums
            Layout.fillWidth: true; Layout.fillHeight: true
            implicitHeight: Math.min(255, count * 50)
            visible: !sheet.creating
            clip: true
            model: sheet.creating ? [] : sheet.names
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: album
                required property string modelData
                readonly property bool included: sheet.hub.albums.includes(modelData)
                width: albums.width - 8; height: 50
                hoverEnabled: true
                text: modelData
                Accessible.name: modelData
                Accessible.checked: included
                onClicked: {
                    if (sheet.hub.toggle(modelData)) sheet.warning = ""
                    else sheet.warning = sheet.hub.error
                }
                background: Rectangle {
                    radius: 7
                    color: album.hovered || album.visualFocus ? Theme.hover : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 12
                    Icon {
                        Layout.leftMargin: 9
                        name: album.modelData === "Saved" ? "grid" : "folder"
                        color: Theme.muted; size: 21
                    }
                    QuickLabel { Layout.fillWidth: true; text: album.modelData }
                    Rectangle {
                        Layout.rightMargin: 10
                        width: 21; height: 21; radius: 11
                        color: album.included ? Theme.tint : "transparent"
                        border.color: album.included ? Theme.tint : Theme.muted
                        Icon { visible: album.included; anchors.centerIn: parent; name: "check"; size: 14; color: Theme.base }
                    }
                }
            }
        }
        QuickLabel {
            visible: !!text; Layout.fillWidth: true
            text: sheet.warning; wrapMode: Text.Wrap; color: "#ffaf94"
        }
        QuickButton {
            objectName: "wall-confirm-collection"
            Layout.fillWidth: true; implicitHeight: 38
            primary: true
            enabled: !sheet.creating || field.text.trim().length > 0
            text: !sheet.creating ? "Done" : sheet.include ? "Create and save" : "Create collection"
            onClicked: sheet.creating ? sheet.submit() : sheet.close()
        }
    }
}
