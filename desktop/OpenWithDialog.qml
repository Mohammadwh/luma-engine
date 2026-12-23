pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "files-open-with"
    anchors.centerIn: parent
    width: Math.min(478, parent.width - 26)
    height: Math.min(515, parent.height - 26)
    padding: 17
    modal: true
    focus: true
    closePolicy: editor.menuOpen ? Popup.NoAutoClose : Popup.CloseOnEscape
    header: null
    footer: null
    background: Rectangle {
        color: Theme.panel
        border.color: Theme.rim
        radius: Theme.radius
    }

    property string filePath
    property string fileLabel
    property var recommended: []
    property var complete: null
    property bool expanded: false
    property string error
    readonly property string query: search.text.trim().toLowerCase()
    readonly property var matches: {
        const apps = expanded ? complete || [] : recommended;
        return query ? apps.filter(app => app.name.toLowerCase().includes(query)) : apps;
    }

    function choose(path, label) {
        filePath = path;
        fileLabel = label;
        search.clear();
        error = "";
        expanded = false;
        complete = null;
        recommended = typeof openWithModel !== "undefined" ? Array.from(openWithModel.applications(path)) : [];
        if (!recommended.length)
            showAll(true);
        open();
        search.forceActiveFocus();
    }
    function showAll(all) {
        if (all && complete === null)
            complete = typeof openWithModel !== "undefined" ? Array.from(openWithModel.allApplications(filePath)) : [];
        expanded = all;
        search.forceActiveFocus();
    }
    function launch(index) {
        const app = matches[index];
        if (!visible || !app || typeof openWithModel === "undefined")
            return;
        if (openWithModel.launch(filePath, app.id))
            accept();
        else
            error = "Couldn’t open this file. Try another app.";
    }

    component Caption: Text {
        color: Theme.text
        textFormat: Text.PlainText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Action: AbstractButton {
        id: action
        property bool primary: false
        hoverEnabled: true
        implicitHeight: 34
        implicitWidth: Math.max(84, contentItem.implicitWidth + 26)
        opacity: enabled ? 1 : .45
        background: Rectangle {
            radius: Math.min(6, Theme.radius)
            border.color: action.visualFocus ? Theme.text : action.primary ? Theme.tint : Theme.line
            color: action.primary ? (action.down ? Qt.darker(Theme.tint, 1.08) : Theme.tint)
                 : action.down ? Theme.selection : action.hovered ? Theme.hover : Theme.base
        }
        contentItem: Caption {
            text: action.text
            color: action.primary ? Theme.tintInk : Theme.text
            horizontalAlignment: Text.AlignHCenter
        }
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            spacing: 9
            Icon { name: "grid"; color: Theme.tint; size: 20 }
            Caption { text: "Open with"; font.pixelSize: Theme.px(19); font.weight: Font.DemiBold }
            Caption { text: dialog.fileLabel; color: Theme.muted; Layout.fillWidth: true; elide: Text.ElideMiddle }
        }
        RowLayout {
            spacing: 8
            TextField {
                id: search
                objectName: "opener-search"
                Layout.fillWidth: true
                Layout.preferredHeight: 35
                selectByMouse: true
                leftPadding: 34
                color: Theme.text
                placeholderText: dialog.expanded ? "Search all apps" : "Search recommended apps"
                placeholderTextColor: Theme.muted
                font.family: Theme.fontFamily
                font.pixelSize: Theme.px(14)
                selectionColor: Theme.selection
                selectedTextColor: Theme.text
                background: Rectangle {
                    color: Theme.base
                    radius: Math.min(6, Theme.radius)
                    border.color: search.activeFocus ? Theme.tint : Theme.line
                }
                Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 16; color: Theme.muted }
                EditMenu { id: editor; field: search }
                onAccepted: dialog.launch(list.currentIndex)
                Keys.onDownPressed: list.incrementCurrentIndex()
                Keys.onUpPressed: list.decrementCurrentIndex()
            }
            Action {
                objectName: "opener-toggle"
                visible: dialog.recommended.length > 0
                text: dialog.expanded ? "Recommended" : "All apps"
                onClicked: dialog.showAll(!dialog.expanded)
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.base
            border.color: Theme.line
            radius: Math.min(8, Theme.radius)
            ListView {
                id: list
                objectName: "opener-list"
                anchors.fill: parent
                anchors.margins: 5
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                keyNavigationWraps: true
                model: dialog.matches
                ScrollBar.vertical: ScrollBar {}
                onModelChanged: {
                    const preferred = dialog.matches.findIndex(app => app.preferred);
                    currentIndex = dialog.matches.length ? Math.max(0, preferred) : -1;
                    positionViewAtIndex(currentIndex, ListView.Contain);
                }
                onCurrentIndexChanged: dialog.error = ""
                Keys.onReturnPressed: dialog.launch(currentIndex)
                Keys.onEnterPressed: dialog.launch(currentIndex)
                delegate: AbstractButton {
                    id: row
                    required property int index
                    required property var modelData
                    objectName: "opener-row-" + index
                    width: list.width
                    height: 46
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    text: modelData.name
                    Accessible.selected: ListView.isCurrentItem
                    onClicked: {
                        list.currentIndex = index;
                        list.forceActiveFocus();
                    }
                    onDoubleClicked: dialog.launch(index)
                    background: Rectangle {
                        color: row.ListView.isCurrentItem ? Theme.selection : row.hovered ? Theme.hover : "transparent"
                        radius: Math.min(6, Theme.radius)
                        border.color: row.ListView.isCurrentItem && list.activeFocus ? Theme.tint : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: 11
                        Image {
                            id: art
                            Layout.leftMargin: 10
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            sourceSize: Qt.size(56, 56)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            source: row.modelData.icon || ""
                            Icon { visible: art.status !== Image.Ready; anchors.centerIn: parent; name: "grid"; size: 19 }
                        }
                        Caption { text: row.text; Layout.fillWidth: true }
                        Caption {
                            visible: !!row.modelData.preferred
                            Layout.rightMargin: 16
                            font.pixelSize: Theme.px(12)
                            text: "Default"
                            color: row.ListView.isCurrentItem ? Theme.text : Theme.muted
                        }
                    }
                }
            }
            Caption {
                visible: !list.count
                anchors.centerIn: parent
                color: Theme.muted
                text: dialog.query ? "No matching apps" : "No applications available"
            }
        }
        RowLayout {
            spacing: 8
            Caption {
                Layout.fillWidth: true
                text: dialog.error || "Your default app won’t change."
                color: dialog.error ? "#ffbac2" : Theme.muted
                font.pixelSize: Theme.px(12)
                wrapMode: Text.Wrap
            }
            Action { objectName: "opener-cancel"; text: "Cancel"; onClicked: dialog.reject() }
            Action {
                objectName: "opener-open"
                text: "Open"
                primary: true
                enabled: !!dialog.matches[list.currentIndex]
                onClicked: dialog.launch(list.currentIndex)
            }
        }
    }
}
