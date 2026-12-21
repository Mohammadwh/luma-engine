pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DesktopWindow {
    id: shelf
    objectName: "files-drop-shelf"
    required property var model
    readonly property int count: model.shelf.length
    visible: false
    transientParent: null
    title: "Luma Drop"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    width: 408
    height: 380
    minimumWidth: 350
    minimumHeight: 310
    onClosing: close => {
        if (model.busy || model.dragging) close.accepted = false;
        else model.closeDrop();
    }
    Connections {
        target: shelf.model
        function onPresentDrop() {
            shelf.showNormal();
            shelf.requestActivate();
        }
    }
    LumaPicker {
        id: destination
        parent: shelf.contentItem
        foldersOnly: true
        title: "Copy collected items to folder"
        onAccepted: shelf.model.copyDrop(selectedFolder)
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 13
        spacing: 9
        RowLayout {
            QuickLabel {
                Layout.fillWidth: true
                font.weight: Font.DemiBold
                text: shelf.count === 1 ? "1 item" : shelf.count + " items"
            }
            QuickButton {
                objectName: "drop-clear"
                text: "Clear"
                enabled: shelf.count > 0 && !shelf.model.dragging
                onClicked: shelf.model.removeFromDrop(-1)
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 8
            color: intake.containsDrag ? Theme.hover : Qt.alpha(Theme.panel,.74)
            border.color: intake.containsDrag ? Theme.tint : Theme.line
            Column {
                visible: shelf.count === 0
                width: parent.width - 20
                anchors.centerIn: parent
                spacing: 8
                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "download"; size: 28; color: Theme.tint }
                QuickLabel {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: "Drop files and folders here"
                }
            }
            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: 5
                clip: true
                model: shelf.model.shelf
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: RowLayout {
                    id: row
                    required property var modelData
                    required property int index
                    width: list.width - 10
                    height: 47
                    spacing: 8
                    Icon { Layout.leftMargin: 7; name: row.modelData.folder ? "folder" : "file"; size: 19; color: Theme.tint }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 1
                        QuickLabel { Layout.fillWidth: true; Layout.minimumWidth: 0; text: row.modelData.name; elide: Text.ElideMiddle }
                        QuickLabel {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.modelData.parent
                            elide: Text.ElideMiddle
                            font.pixelSize: Theme.px(11)
                            color: Theme.muted
                        }
                    }
                    QuickButton {
                        text: "Remove " + row.modelData.name
                        glyph: "x"
                        iconSize: 14
                        enabled: !shelf.model.dragging
                        onClicked: shelf.model.removeFromDrop(row.index)
                    }
                }
            }
            DropArea {
                id: intake
                objectName: "drop-intake"
                anchors.fill: parent
                keys: ["text/uri-list"]
                onEntered: event => {
                    event.accepted = !!(event.supportedActions & Qt.CopyAction);
                    if (event.accepted) event.accept(Qt.CopyAction);
                }
                onPositionChanged: event => event.accept(Qt.CopyAction)
                onDropped: event => {
                    const type = "application/x-luma-uri-list";
                    const urls = event.formats.includes(type) ? shelf.model.decodeTransfer(event.getDataAsString(type)) : event.urls;
                    event.accepted = false;
                    if (shelf.model.addToDrop(urls)) event.accept(Qt.CopyAction);
                }
            }
        }
        QuickLabel {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: shelf.model.busy ? "Working…" : shelf.model.message || "Closing clears this list. Originals stay in place."
            font.pixelSize: Theme.px(12)
            color: Theme.muted
            wrapMode: Text.Wrap
            maximumLineCount: 2
        }
        RowLayout {
            Layout.fillWidth: true
            enabled: shelf.count > 0 && !shelf.model.busy
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 35
                color: drag.containsMouse ? Theme.hover : "transparent"
                border.color: Theme.line
                radius: 6
                Accessible.name: "Drag all collected items"
                QuickLabel { anchors.centerIn: parent; text: "Drag all"; color: Theme.tint }
                MouseArea {
                    id: drag
                    objectName: "drop-drag"
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property point origin
                    property bool started
                    onPressed: mouse => { started = false; origin = Qt.point(mouse.x,mouse.y); }
                    onPositionChanged: mouse => {
                        if (!pressed || started || Math.abs(mouse.x-origin.x)+Math.abs(mouse.y-origin.y) < Qt.styleHints.startDragDistance) return;
                        started = true;
                        shelf.model.dragDropItems(shelf,Theme.panel,Theme.tint);
                    }
                }
            }
            QuickButton {
                objectName: "drop-copy"
                primary: true
                Layout.fillWidth: true
                text: "Copy all to…"
                onClicked: {
                    destination.currentFolder = shelf.model.thisPc ? destination.home : shelf.model.directoryUrl;
                    destination.open();
                }
            }
        }
    }
}
