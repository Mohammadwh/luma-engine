pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: panel
    implicitWidth: 410
    implicitHeight: 530
    radius: Math.min(14, Theme.radius)
    color: Theme.glass
    GlassPane {}
    border.color: Theme.rim
    readonly property int inset: width < 340 ? 10 : 16
    readonly property bool contextOpen: actions.visible || historyMenu.visible || confirmation.visible || editMenu.menuOpen
    readonly property var entries: Array.from(historyModel.entries)
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var matches: query ? entries.filter(e => (e.title + " " + e.kind).toLowerCase().includes(query)) : entries
    readonly property var selected: matches[list.currentIndex]
    readonly property bool pinLimit: entries.filter(e => e.pinned).length >= 10
    property string notice: ""

    function message(text) {
        notice = text;
        timeout.restart();
    }
    function paste(id) {
        if (!historyModel.activate(id))
            message("Couldn’t paste this item.");
    }
    function pin(entry) {
        if (!entry.pinned && pinLimit)
            message("Unpin an item first. You can pin up to 10.");
        else
            historyModel.togglePin(entry.id);
    }
    function showMenu(entry, point) {
        actions.entryId = entry.id;
        actions.popup(panel, point.x, point.y);
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: !panel.contextOpen
        onActivated: {
            search.forceActiveFocus();
            search.selectAll();
        }
    }
    function shortcut(event) {
        if (selected && event.key === Qt.Key_P && event.modifiers === Qt.ControlModifier) {
            if (!event.isAutoRepeat)
                pin(selected);
        } else if (list.activeFocus && selected && list.currentItem && (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier))) {
            showMenu(selected, list.currentItem.mapToItem(panel, 32, 32));
        } else {
            return;
        }
        event.accepted = true;
    }
    Timer {
        id: timeout
        interval: 3000
        onTriggered: panel.notice = ""
    }
    BorderImage {
        anchors.fill: parent
        source: Theme.material ? Theme.texture(panel.radius) : ""
        opacity: .54
        border { left: 20; right: 20; top: 20; bottom: 20 }
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                historyMenu.popup(panel, mouse.x, mouse.y);
        }
    }
    component Caption: Text {
        textFormat: Text.PlainText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        verticalAlignment: Text.AlignVCenter
        color: Theme.text
        elide: Text.ElideRight
    }
    component Command: AbstractButton {
        id: command
        hoverEnabled: true
        height: 31
        width: 31
        opacity: enabled ? 1 : .5
        Accessible.name: text
        background: Rectangle {
            color: command.down ? Theme.selection : command.hovered || command.visualFocus ? Theme.hover : "transparent"
            radius: Math.min(6, Theme.radius)
            border.color: command.visualFocus ? Theme.tint : "transparent"
        }
        contentItem: Caption {
            text: command.text
            font.pixelSize: Theme.px(13)
            color: Theme.tint
            horizontalAlignment: Text.AlignHCenter
        }
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
    }

    Icon {
        id: brand
        x: panel.inset
        y: 19
        size: 21
        name: "clipboard"
        color: Theme.tint
        visible: panel.width >= 310
    }
    Caption {
        x: panel.inset + (brand.visible ? 30 : 0)
        height: 58
        width: pause.x - x
        font.pixelSize: panel.width < 320 ? 16 : 19
        font.weight: Font.DemiBold
        text: "Clipboard"
    }
    Command {
        id: pause
        objectName: "history-pause"
        x: more.x - width
        y: 14
        width: 70
        enabled: historyModel.available
        text: historyModel.paused ? "Resume" : "Pause"
        onClicked: {
            if (typeof lumaSession !== "undefined") lumaSession.setCapture(historyModel.paused);
            else historyModel.paused = !historyModel.paused;
        }
    }
    Command {
        id: more
        objectName: "history-options"
        x: parent.width - panel.inset - width
        y: 14
        text: "Clipboard options"
        contentItem: Item { Icon { anchors.centerIn: parent; name: "ellipsis"; size: 19 } }
        onClicked: historyMenu.popup(panel, x + width - historyMenu.width, y + height)
    }
    TextField {
        id: search
        objectName: "history-search"
        x: panel.inset
        y: 56
        width: parent.width - 2 * x
        height: 37
        focus: true
        selectByMouse: true
        leftPadding: 36
        rightPadding: 34
        placeholderText: "Search clipboard history"
        placeholderTextColor: Theme.muted
        color: Theme.text
        selectionColor: Theme.selection
        selectedTextColor: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        background: Rectangle {
            color: Qt.darker(Theme.panel, 1.3)
            border.color: search.activeFocus ? Theme.tint : Theme.line
            radius: Math.min(7, Theme.radius)
        }
        Icon {
            name: "search"
            size: 17
            x: 11
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.muted
        }
        Command {
            visible: search.text.length > 0
            anchors.right: parent.right
            anchors.rightMargin: 3
            anchors.verticalCenter: parent.verticalCenter
            text: "Clear search"
            onClicked: {
                search.clear();
                search.forceActiveFocus();
            }
            contentItem: Item { Icon { anchors.centerIn: parent; name: "x"; size: 15 } }
        }
        EditMenu { id: editMenu; field: search }
        onAccepted: if (panel.selected) panel.paste(panel.selected.id)
        Keys.onDownPressed: if (list.count) {
            list.forceActiveFocus();
            list.incrementCurrentIndex();
        }
        Keys.onUpPressed: if (list.count) {
            list.forceActiveFocus();
            list.currentIndex = list.count - 1;
        }
        Keys.onPressed: event => panel.shortcut(event)
    }

    ListView {
        id: list
        SmoothWheel { view: list }
        objectName: "history-list"
        x: panel.inset - 3
        y: 106
        width: parent.width - 2 * x
        height: Math.max(0, footer.y - y - 10)
        spacing: 7
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: panel.matches
        highlightMoveDuration: 0
        keyNavigationEnabled: true
        ScrollBar.vertical: ScrollBar { width: 6 }
        Keys.onReturnPressed: if (panel.selected) panel.paste(panel.selected.id)
        Keys.onEnterPressed: if (panel.selected) panel.paste(panel.selected.id)
        Keys.onDeletePressed: event => {
            if (!event.isAutoRepeat && panel.selected)
                historyModel.remove(panel.selected.id);
        }
        Keys.onUpPressed: {
            if (currentIndex <= 0)
                search.forceActiveFocus();
            else
                decrementCurrentIndex();
        }
        Keys.onPressed: event => panel.shortcut(event)
        delegate: Rectangle {
            id: card
            required property var modelData
            required property int index
            readonly property bool picture: modelData.kind === "image"
            readonly property bool pinned: modelData.pinned
            readonly property bool highlighted: ListView.isCurrentItem && (list.activeFocus || search.activeFocus)
            objectName: "history-row-" + modelData.id
            x: 3
            width: list.width - 6
            height: picture ? 102 : 80
            radius: Math.min(8, Theme.radius)
            color: hit.pressed ? Theme.selection : hit.containsMouse ? Theme.hover : Qt.lighter(Theme.panel, 1.21)
            border.color: highlighted ? Theme.tint : Theme.line
            Accessible.role: Accessible.Button
            Accessible.name: modelData.title
            Accessible.onPressAction: panel.paste(modelData.id)
            MouseArea {
                id: hit
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: mouse => {
                    list.forceActiveFocus();
                    list.currentIndex = card.index;
                    if (mouse.button === Qt.RightButton)
                        panel.showMenu(card.modelData, mapToItem(panel, mouse.x, mouse.y));
                    else
                        panel.paste(card.modelData.id);
                }
            }
            Icon {
                x: 13
                y: 11
                name: card.picture ? "image" : card.modelData.kind === "files" ? "folder" : "file"
                size: 15
                color: Theme.tint
            }
            Caption {
                x: 35
                height: 37
                width: tack.x - x
                font.pixelSize: Theme.px(12)
                font.weight: Font.Medium
                color: card.pinned ? Theme.tint : Theme.muted
                text: (card.picture ? "Image" : card.modelData.kind === "files" ? "Files" : "Text") + (card.pinned ? "   ·   Pinned" : "")
            }
            Command {
                id: tack
                objectName: "history-pin-" + card.modelData.id
                x: removeButton.x - width
                y: 3
                text: card.pinned ? "Unpin" : "Pin"
                onClicked: panel.pin(card.modelData)
                contentItem: Item {
                    Item {
                        id: pinIcon
                        readonly property color ink: card.pinned ? Theme.tint : Theme.muted
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        rotation: 42
                        Rectangle { x: 3; width: 10; height: 1.5; radius: 1; color: pinIcon.ink }
                        Rectangle { x: 4; width: 8; height: 10; border.color: pinIcon.ink; color: card.pinned ? pinIcon.ink : "transparent" }
                        Rectangle { x: 2; y: 9; width: 12; height: 1.5; radius: 1; color: pinIcon.ink }
                        Rectangle { x: 7.25; y: 10; width: 1.5; height: 6; radius: 1; color: pinIcon.ink }
                    }
                }
            }
            Command {
                id: removeButton
                objectName: "history-remove-" + card.modelData.id
                x: parent.width - width - 6
                y: 3
                text: "Remove"
                onClicked: historyModel.remove(card.modelData.id)
                contentItem: Item { Icon { anchors.centerIn: parent; name: "x"; size: 15; color: Theme.muted } }
            }
            Image {
                id: preview
                visible: card.picture
                x: 13
                y: 36
                width: Math.min(120, card.width * .38)
                height: 56
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignLeft
                cache: false
                source: visible ? card.modelData.thumbnail : ""
            }
            Caption {
                x: preview.visible ? preview.x + preview.paintedWidth + 13 : 13
                y: card.picture ? 36 : 32
                width: card.width - x - 13
                height: card.height - y - 9
                text: card.modelData.title
                wrapMode: Text.Wrap
                maximumLineCount: 2
            }
        }
    }
    Column {
        visible: !list.count
        anchors.centerIn: list
        width: list.width
        spacing: 8
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: list.height >= 124
            name: panel.query ? "search" : "clipboard"
            size: 36
            color: Theme.tint
        }
        Caption {
            objectName: "history-empty"
            width: parent.width
            text: panel.query ? "No results" : !historyModel.available ? "Clipboard unavailable" : historyModel.paused ? "History paused" : "No items yet"
            font.pixelSize: Theme.px(16)
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
        }
        Caption {
            width: parent.width
            visible: historyModel.available && list.height >= 75
            text: panel.query ? "Try a different search." : historyModel.paused ? "Resume to keep new copies here." : "Copy text, files or an image to get started."
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: Theme.muted
        }
    }
    Rectangle {
        id: footer
        x: panel.inset
        y: panel.height - 42
        width: panel.width - 2 * x
        height: 1
        color: Theme.line
        Icon {
            name: "lock"
            size: 14
            y: 13
            color: Theme.muted
        }
        Caption {
            x: 22
            width: parent.width - x
            height: 39
            font.pixelSize: Theme.px(12)
            color: panel.notice || historyModel.paused ? Theme.tint : Theme.muted
            text: panel.notice || (historyModel.paused ? "Paused  ·  " : "") + "History clears when you sign out"
        }
    }

    component Flyout: Menu {
        width: 192
        padding: 5
        modal: true
        dim: false
        background: Rectangle {
            radius: Math.min(8, Theme.radius)
            color: Theme.panel
            border.color: Theme.rim
        }
    }
    component Choice: MenuItem {
        id: action
        height: 36
        hoverEnabled: true
        opacity: enabled ? 1 : .55
        contentItem: Caption { leftPadding: 8; text: action.text }
        background: Rectangle {
            color: action.highlighted ? Theme.hover : "transparent"
            radius: Math.min(5, Theme.radius)
        }
    }
    Flyout {
        id: actions
        onClosed: list.forceActiveFocus()
        // Keep the clicked ID even if another app copies during the menu.
        property int entryId: -1
        readonly property var entry: panel.entries.find(e => e.id === entryId)
        Choice {
            text: "Paste"
            enabled: !!actions.entry
            onTriggered: panel.paste(actions.entryId)
        }
        Choice {
            objectName: "history-menu-fix"
            text: "Fix layout and paste"
            enabled: actions.entry?.kind === "text"
            onTriggered: {
                if (!historyModel.activateCorrected(actions.entryId))
                    panel.message("Choose English or Persian text up to 64 KB.");
            }
        }
        Choice {
            objectName: "history-menu-pin"
            text: actions.entry?.pinned ? "Unpin" : "Pin"
            enabled: !!actions.entry
            onTriggered: panel.pin(actions.entry)
        }
        Choice {
            objectName: "history-menu-remove"
            text: "Remove"
            enabled: !!actions.entry
            onTriggered: historyModel.remove(actions.entryId)
        }
    }
    Flyout {
        id: historyMenu
        Choice {
            objectName: "history-unpinned"
            text: "Clear unpinned"
            enabled: panel.entries.some(e => !e.pinned)
            onTriggered: historyModel.clear()
        }
        Choice {
            objectName: "history-all"
            text: "Clear all history…"
            enabled: panel.entries.length > 0
            onTriggered: confirmation.open()
        }
    }
    Popup {
        id: confirmation
        parent: panel
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(panel.width - 20, 332)
        height: 154
        padding: 16
        onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)
        background: Rectangle { radius: Theme.radius; color: Theme.panel; border.color: Theme.rim }
        contentItem: Item {
            Caption {
                width: parent.width
                text: "Clear all history?"
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(17)
            }
            Caption {
                y: 32
                width: parent.width
                text: "This removes pinned items too. The current clipboard stays available."
                color: Theme.muted
                wrapMode: Text.Wrap
                font.pixelSize: Theme.px(13)
            }
            Command {
                id: cancel
                objectName: "history-cancel"
                anchors.bottom: parent.bottom
                x: confirm.x - width - 8
                text: "Cancel"
                width: 88
                onClicked: confirmation.close()
            }
            Command {
                id: confirm
                objectName: "history-confirm"
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 100
                text: "Clear all"
                background: Rectangle {
                    radius: Math.min(6, Theme.radius)
                    color: Theme.selection
                    border.color: confirm.visualFocus || confirm.hovered ? Theme.tint : "transparent"
                }
                onClicked: {
                    historyModel.clearAll();
                    search.clear();
                    confirmation.close();
                }
            }
        }
    }
}
