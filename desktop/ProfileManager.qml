pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore as Core

Column {
    id: page
    objectName: "profile-manager"
    spacing: 10
    readonly property var store: Theme.store
    readonly property var names: store ? store.profiles : []
    readonly property var actions: typeof appActions !== "undefined" ? appActions : null
    readonly property string draft: nameField.text.trim()
    readonly property bool compact: width < Theme.px(420)
    readonly property int corner: Math.min(10, Theme.radius)
    property string message: ""

    function notice(text) {
        message = text;
        hideMessage.restart();
    }
    function save() {
        if (!draft || !store)
            return;
        const existing = names.find(item => item.toLowerCase() === draft.toLowerCase());
        if (existing) {
            confirm.ask(existing, false);
            return;
        }
        if (store.saveProfile(draft, false)) {
            nameField.clear();
            notice("Profile saved");
        }
    }
    Timer {
        id: hideMessage
        interval: 3200
        onTriggered: page.message = ""
    }
    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Hint: Label {
        font.pixelSize: Theme.px(12)
        color: Theme.muted
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
    component Action: AbstractButton {
        id: button
        property bool primary: false
        property bool danger: false
        property string symbol: ""
        property string tip: ""
        implicitWidth: symbol ? 35 : Math.max(62, label.implicitWidth + 22)
        implicitHeight: Math.max(34, Theme.px(30))
        hoverEnabled: true
        opacity: enabled ? 1 : .48
        Accessible.name: tip || text
        ToolTip.visible: hovered && !!tip
        ToolTip.text: tip
        ToolTip.delay: 400
        background: Rectangle {
            radius: Math.min(6, Theme.radius)
            color: button.down ? Theme.hover : button.primary ? (button.danger ? "#b62432" : Theme.selection)
                : button.hovered ? (button.danger ? "#40f45563" : Theme.hover) : "#0effffff"
            border.color: button.visualFocus ? Theme.text : button.primary ? (button.danger ? "#ff8790" : Theme.tint) : Theme.line
        }
        contentItem: Item {
            Label {
                id: label
                visible: !button.symbol
                anchors.centerIn: parent
                text: button.text
                font.pixelSize: Theme.px(13)
            }
            Icon {
                visible: !!button.symbol
                anchors.centerIn: parent
                name: button.symbol
                size: 16
                color: button.danger ? "#ffb0b4" : Theme.text
            }
        }
    }

    Rectangle {
        width: page.width
        implicitHeight: composer.implicitHeight + 28
        color: Theme.panel
        border.color: Theme.line
        radius: page.corner
        Column {
            id: composer
            x: 14
            y: 14
            width: parent.width - 28
            spacing: 7
            Label {
                text: "Save current settings"
                font.weight: Font.DemiBold
                width: parent.width
            }
            Hint {
                text: "Keep your colors, layout, shortcuts and desktop picture together."
                width: parent.width
            }
            RowLayout {
                width: parent.width
                spacing: 8
                TextField {
                    id: nameField
                    objectName: "profile-name"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: Math.max(36, Theme.px(31))
                    placeholderText: "Profile name"
                    Accessible.name: placeholderText
                    maximumLength: 60
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(14)
                    color: Theme.text
                    placeholderTextColor: Theme.muted
                    selectionColor: Theme.selection
                    selectedTextColor: Theme.text
                    leftPadding: 10
                    rightPadding: 10
                    selectByMouse: true
                    onAccepted: page.save()
                    background: Rectangle {
                        radius: Math.min(6, Theme.radius)
                        color: Theme.base
                        border.color: nameField.activeFocus ? Theme.tint : Theme.line
                    }
                    EditMenu { field: nameField }
                }
                Action {
                    objectName: "profile-save"
                    text: "Save"
                    enabled: !!page.draft
                    primary: true
                    onClicked: page.save()
                }
            }
        }
    }

    RowLayout {
        width: page.width
        height: Math.max(29, Theme.px(24))
        Label {
            Layout.fillWidth: true
            text: "Saved profiles  ·  " + page.names.length
            font.weight: Font.DemiBold
        }
        Label {
            visible: !!page.message && !page.compact
            text: page.message
            color: Theme.tint
            font.pixelSize: Theme.px(12)
        }
    }
    Hint {
        visible: page.compact && !!page.message
        width: page.width
        text: page.message
        color: Theme.tint
    }
    Hint {
        visible: !page.names.length
        width: page.width
        text: "Name your first profile above to switch back to these settings later."
    }
    Repeater {
        model: page.names
        delegate: Rectangle {
            id: saved
            required property string modelData
            required property int index
            width: page.width
            height: controls.implicitHeight + 18
            color: Theme.panel
            border.color: Theme.line
            radius: page.corner
            RowLayout {
                id: controls
                anchors.centerIn: parent
                width: parent.width - 20
                spacing: page.compact ? 5 : 8
                Icon {
                    visible: !page.compact
                    name: "user"
                    size: 18
                    color: Theme.tint
                    Layout.leftMargin: 4
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: saved.modelData
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    ToolTip.visible: labelHover.hovered && truncated
                    ToolTip.text: text
                    HoverHandler { id: labelHover }
                }
                Action {
                    objectName: "profile-load-" + saved.index
                    text: "Apply"
                    tip: "Apply " + saved.modelData
                    onClicked: {
                        if (page.store.loadProfile(saved.modelData))
                            page.notice("Profile applied");
                    }
                }
                Action {
                    objectName: "profile-replace-" + saved.index
                    text: "Replace"
                    symbol: page.compact ? "refresh-cw" : ""
                    tip: "Replace with current settings"
                    onClicked: confirm.ask(saved.modelData, false)
                }
                Action {
                    objectName: "profile-remove-" + saved.index
                    symbol: "trash"
                    danger: true
                    tip: "Delete " + saved.modelData
                    onClicked: confirm.ask(saved.modelData, true)
                }
            }
        }
    }

    Rectangle {
        width: page.width
        implicitHeight: sharing.implicitHeight + 28
        radius: page.corner
        color: Theme.panel
        border.color: Theme.line
        Column {
            id: sharing
            x: 14
            y: 14
            width: parent.width - 28
            spacing: 8
            Label {
                width: parent.width
                text: "Transfer settings"
                font.weight: Font.DemiBold
            }
            Hint {
                width: parent.width
                text: "Export your current settings as a .luma.json file. Import applies settings immediately and keeps your local picture."
            }
            Flow {
                width: parent.width
                spacing: 8
                Action {
                    objectName: "profile-export"
                    text: "Export current"
                    onClicked: {
                        if (page.store.exportProfile(page.draft || Theme.name))
                            page.notice("Theme exported");
                    }
                }
                Action {
                    objectName: "profile-import"
                    text: "Import…"
                    onClicked: {
                        const docs = Core.StandardPaths.writableLocation(Core.StandardPaths.DocumentsLocation);
                        const path = page.actions.pickerFolder(page.store.exportDirectory, docs);
                        picker.currentFolder = path.toString() ? path : docs;
                        picker.open();
                    }
                }
            }
            RowLayout {
                visible: !!page.store?.lastExport
                width: parent.width
                Hint {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: page.store?.lastExport ?? ""
                    wrapMode: Text.WrapAnywhere
                }
                Action {
                    objectName: "profile-copy"
                    symbol: "copy"
                    tip: "Copy exported file path"
                    enabled: !!page.actions
                    onClicked: {
                        page.actions.copyText(page.store.lastExport);
                        page.notice("Path copied");
                    }
                }
            }
        }
    }

    LumaPicker {
        id: picker
        objectName: "profile-picker"
        title: "Import Luma settings"
        nameFilters: ["Luma themes (*.luma.json)", "JSON files (*.json)"]
        acceptLabel: "Apply"
        onAccepted: {
            if (page.store.importProfile(selectedFile))
                page.notice("Theme imported");
        }
    }
    Dialog {
        id: confirm
        property string target
        property bool deleting
        function ask(name, remove) {
            target = name;
            deleting = remove;
            open();
        }
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(390, parent ? parent.width - 24 : 360)
        padding: 18
        modal: true
        focus: true
        header: null
        footer: null
        closePolicy: Popup.CloseOnEscape
        onOpened: cancel.forceActiveFocus()
        background: Rectangle {
            color: Theme.panel
            border.color: Theme.rim
            radius: page.corner
        }
        contentItem: Column {
            spacing: 12
            Label {
                width: parent.width
                text: confirm.deleting ? "Delete profile?" : "Replace profile?"
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(16)
            }
            Hint {
                width: parent.width
                text: confirm.deleting
                    ? "Delete “" + confirm.target + "”? Your current settings stay the same."
                    : "Replace “" + confirm.target + "” with your current settings? Its saved settings will be lost."
            }
            Row {
                spacing: 8
                anchors.right: parent.right
                Action {
                    id: cancel
                    objectName: "profile-cancel"
                    text: "Cancel"
                    onClicked: confirm.reject()
                }
                Action {
                    objectName: "profile-confirm"
                    text: confirm.deleting ? "Delete" : "Replace"
                    primary: true
                    danger: confirm.deleting
                    onClicked: confirm.accept()
                }
            }
        }
        onAccepted: {
            const ok = deleting ? page.store.removeProfile(target) : page.store.saveProfile(target, true);
            if (ok) {
                if (page.draft.toLowerCase() === target.toLowerCase())
                    nameField.clear();
                page.notice(deleting ? "Profile deleted" : "Profile replaced");
            }
        }
    }
}
