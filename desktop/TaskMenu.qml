pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: pop
    readonly property var group: Array.from(desk.tasks).find(row => row.app === desk.selectedGroup)
    readonly property real targetKey: desk.selectedWindow || 0
    readonly property var tasks: targetKey
        ? (group?.windows || []).filter(w => w.key === targetKey)
        : group?.windows || []
    readonly property bool canLaunch: !!group?.launch
    readonly property bool pinned: !!group?.pinned
    implicitHeight: 61 + Math.min(tasks.length, 6) * 42 + (tasks.length ? 10 : 0) + actions.implicitHeight
    color: Theme.glass
    GlassPane {}
    border.color: Theme.rim
    radius: Math.min(13, Theme.radius)
    clip: true

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        elide: Text.ElideRight
        color: Theme.text
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
    }
    Image {
        id: logo
        x: 17
        y: 13
        width: 23
        height: width
        source: Theme.themedIcon(pop.group?.icon || "")
        sourceSize: Qt.size(46, 46)
        fillMode: Image.PreserveAspectFit
    }
    Caption {
        x: logo.status === Image.Ready ? 50 : 19
        width: parent.width - x - 18
        height: 49
        font.weight: Font.DemiBold
        text: pop.group?.label || ""
    }
    Rectangle {
        width: parent.width - 28
        x: 14
        height: 1
        color: Theme.line
        y: 47
    }
    ListView {
        id: list
        x: 8
        y: 52
        width: parent.width - 16
        height: Math.max(0, actions.y - y - (pop.tasks.length ? 10 : 0))
        model: pop.tasks
        clip: true
        focus: count > 0
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Keys.onReturnPressed: if (currentItem)
            currentItem.clicked()
        Keys.onEnterPressed: if (currentItem)
            currentItem.clicked()
        Keys.onDownPressed: {
            if (currentIndex === count - 1)
                (pop.canLaunch ? launch : closeAll).forceActiveFocus(Qt.TabFocusReason);
            else
                incrementCurrentIndex();
        }
        Keys.onUpPressed: {
            if (currentIndex === 0)
                closeAll.forceActiveFocus(Qt.TabFocusReason);
            else
                decrementCurrentIndex();
        }
        delegate: AbstractButton {
            id: row
            required property var modelData
            objectName: "task-window-" + modelData.key
            width: list.width
            height: 42
            text: modelData.title
            hoverEnabled: true
            onClicked: {
                if (modelData.active)
                    desk.toggle("tasks");
                else
                    desk.taskAction(modelData.key, false);
            }
            background: Rectangle {
                radius: 7
                color: row.hovered || row.visualFocus ? Theme.hover : row.modelData.active ? Theme.selection : "transparent"
                border.color: row.ListView.isCurrentItem && list.activeFocus ? Theme.line : "transparent"
            }
            contentItem: Item {
                Icon {
                    x: 9
                    anchors.verticalCenter: parent.verticalCenter
                    name: row.modelData.minimized ? "minus" : "square"
                    size: 16
                    color: row.modelData.active ? Theme.tint : Theme.muted
                }
                Caption {
                    x: 36
                    width: parent.width - 79
                    height: parent.height
                    text: row.text
                }
                AbstractButton {
                    id: close
                    objectName: "task-close-" + row.modelData.key
                    anchors.right: parent.right
                    anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    width: 31
                    height: 31
                    hoverEnabled: true
                    Accessible.name: "Close " + row.text
                    onClicked: desk.taskAction(row.modelData.key, true)
                    background: Rectangle {
                        radius: 6
                        color: close.hovered || close.visualFocus ? "#c1375a" : "transparent"
                    }
                    contentItem: Item {
                        Icon {
                            name: "x"
                            size: 15
                            anchors.centerIn: parent
                        }
                    }
                }
            }
        }
    }

    component ActionRow: AbstractButton {
        id: action
        property string symbol
        width: actions.width
        height: 40
        hoverEnabled: true
        opacity: enabled ? 1 : 0.64
        Accessible.name: text
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        background: Rectangle {
            radius: 7
            color: action.hovered || action.visualFocus ? Theme.hover : "transparent"
            border.color: action.visualFocus ? Theme.tint : "transparent"
        }
        contentItem: Item {
            Icon {
                visible: action.symbol !== "pin"
                name: visible ? action.symbol : ""
                x: 9
                size: 17
                anchors.verticalCenter: parent.verticalCenter
            }
            // The tack and its unpin slash share the active palette.
            Item {
                id: pinGlyph
                visible: action.symbol === "pin"
                x: 9
                width: 17
                height: 17
                anchors.verticalCenter: parent.verticalCenter
                Item {
                    anchors.fill: parent
                    rotation: 42
                    Rectangle { x: 4; width: 9; height: 2; radius: 1; color: Theme.text }
                    Rectangle { x: 5; y: 1; width: 7; height: 9; color: "transparent"; border.color: Theme.text }
                    Rectangle { x: 2; y: 9; width: 13; height: 2; radius: 1; color: Theme.text }
                    Rectangle { x: 7.5; y: 11; width: 2; height: 6; radius: 1; color: Theme.text }
                }
                Rectangle {
                    visible: pop.pinned
                    anchors.centerIn: parent
                    width: 2
                    height: 22
                    rotation: -45
                    radius: 1
                    color: Theme.tint
                }
            }
            Caption {
                x: 39
                width: parent.width - 45
                height: parent.height
                text: action.text
            }
        }
    }
    Rectangle {
        visible: pop.tasks.length > 0
        x: 14
        width: parent.width - 28
        height: 1
        y: actions.y - 6
        color: Theme.line
    }
    Column {
        id: actions
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 9
        width: parent.width - 16
        x: 8
        ActionRow {
            id: launch
            objectName: "task-new"
            visible: pop.canLaunch
            focus: !pop.tasks.length
            symbol: "plus"
            text: pop.tasks.length ? "New window" : "Open " + (pop.group?.label || "")
            onClicked: desk.newWindow(pop.group.launch)
            KeyNavigation.up: pop.tasks.length ? list : pin
            KeyNavigation.down: pin
        }
        ActionRow {
            id: pin
            objectName: "task-pin"
            symbol: "pin"
            enabled: pop.canLaunch
            text: !enabled ? "No launcher available to pin" : pop.pinned ? "Unpin from taskbar" : "Pin to taskbar"
            onClicked: desk.toggleTaskPin(pop.group.app)
            KeyNavigation.up: launch
            KeyNavigation.down: split.visible ? split : pop.tasks.length ? closeAll : launch
        }
        ActionRow {
            id: split
            objectName: "task-split"
            visible: !!pop.group && (Theme.options.barCombine ?? 0) !== 2
            symbol: "restore"
            text: (desk.splitApps || []).includes(pop.group?.app) ? "Use default grouping" : "Split windows in taskbar"
            onClicked: if (pop.group) desk.toggleTaskSplit(pop.group.app)
            KeyNavigation.up: pop.canLaunch ? pin : list
            KeyNavigation.down: pop.tasks.length ? closeAll : launch
        }
        ActionRow {
            id: closeAll
            objectName: "task-close"
            symbol: "x"
            visible: pop.tasks.length > 0
            text: pop.tasks.length > 1 ? "Close all windows" : "Close window"
            onClicked: {
                if (pop.targetKey)
                    desk.taskAction(pop.targetKey, true);
                else if (pop.group)
                    desk.closeTasks(pop.group.app);
            }
            KeyNavigation.up: split.visible ? split : pop.canLaunch ? pin : list
            KeyNavigation.down: list
        }
    }
}
