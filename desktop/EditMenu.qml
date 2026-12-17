pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Place inside a TextField, TextInput or TextArea. The editor retains all
// normal pointer gestures and keyboard shortcuts for editing.
Item {
    id: edit
    required property var field
    property bool menuOpen: false
    readonly property bool selected: field.selectionStart !== field.selectionEnd
    readonly property bool secret: field.echoMode !== undefined && field.echoMode !== TextInput.Normal
    anchors.fill: parent
    onVisibleChanged: if (!visible && menuOpen)
        menu.close()

    function showAt(px, py) {
        field.forceActiveFocus(Qt.MouseFocusReason);
        // Some editors (e.g. the address bar) would hide on losing focus.
        menuOpen = true;
        menu.popup(px, py);
    }
    Binding {
        target: edit.field
        property: "persistentSelection"
        value: true
        when: edit.menuOpen
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        cursorShape: Qt.IBeamCursor
        onClicked: mouse => {
            if (!edit.selected)
                edit.field.cursorPosition = edit.field.positionAt(mouse.x, mouse.y);
            edit.showAt(mouse.x, mouse.y);
        }
    }
    Shortcut {
        sequences: ["Menu", "Shift+F10"]
        enabled: edit.field.activeFocus && !edit.menuOpen
        autoRepeat: false
        onActivated: {
            const rect = edit.field.cursorRectangle;
            edit.showAt(rect.x, rect.y + rect.height);
        }
    }
    component Command: MenuItem {
        id: item
        required property string symbol
        required property string keys
        height: 32
        hoverEnabled: true
        opacity: enabled ? 1 : 0.42
        background: Rectangle {
            radius: Math.min(5, Theme.radius)
            color: item.highlighted ? Theme.hover : "transparent"
        }
        contentItem: RowLayout {
            spacing: 10
            Icon {
                name: item.symbol
                size: 16
                Layout.leftMargin: 6
            }
            Text {
                text: item.text
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(14)
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Text {
                text: item.keys
                color: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(12)
                Layout.rightMargin: 6
            }
        }
    }
    component Divider: MenuSeparator {
        topPadding: 3
        bottomPadding: 3
        contentItem: Rectangle {
            implicitHeight: 1
            color: Theme.line
        }
    }
    Menu {
        id: menu
        objectName: "edit-menu"
        parent: edit
        width: Math.min(220, edit.Window.width - 12)
        height: Math.min(implicitHeight, edit.Window.height - 12)
        padding: 5
        margins: 6
        onClosed: edit.menuOpen = false
        background: Rectangle {
            radius: Theme.radius
            color: Theme.liquid ? Theme.glass : Theme.panel
            GlassPane {}
            border.color: Theme.rim
        }
        Command {
            text: "Undo"
            symbol: "arrow-left"
            keys: "Ctrl+Z"
            enabled: !edit.field.readOnly && edit.field.canUndo
            onTriggered: edit.field.undo()
        }
        Command {
            text: "Redo"
            symbol: "arrow-right"
            keys: "Ctrl+Y"
            enabled: !edit.field.readOnly && edit.field.canRedo
            onTriggered: edit.field.redo()
        }
        Divider {}
        Command {
            text: "Cut"
            symbol: "scissors"
            keys: "Ctrl+X"
            enabled: edit.selected && !edit.secret && !edit.field.readOnly
            onTriggered: edit.field.cut()
        }
        Command {
            text: "Copy"
            symbol: "copy"
            keys: "Ctrl+C"
            enabled: edit.selected && !edit.secret
            onTriggered: edit.field.copy()
        }
        Command {
            text: "Paste"
            symbol: "clipboard"
            keys: "Ctrl+V"
            enabled: edit.menuOpen && !edit.field.readOnly && edit.field.canPaste
            onTriggered: edit.field.paste()
        }
        Command {
            text: "Delete"
            symbol: "trash"
            keys: "Del"
            enabled: edit.selected && !edit.field.readOnly
            onTriggered: edit.field.remove(edit.field.selectionStart, edit.field.selectionEnd)
        }
        Divider {}
        Command {
            text: "Select all"
            symbol: "check"
            keys: "Ctrl+A"
            enabled: edit.field.length > 0
            onTriggered: edit.field.selectAll()
        }
    }
}
