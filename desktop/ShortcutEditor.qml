pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Column {
    id: editor
    objectName: "shortcut-editor"
    spacing: 9

    // Positions match InputPreferences::letter in the compositor. The second
    // label is a fixed alternative, independent of the editable Win key.
    readonly property var actions: [
        ["Files", ""], ["Settings", ""], ["Show desktop", ""], ["Run program", ""],
        ["Quick settings", ""], ["Minimize all", "Win + Shift + M restores"], ["Clipboard", ""], ["Notifications", ""],
        ["System tray", ""], ["Close window", "Alt + F4"], ["Terminal", "Win + Enter"],
        ["Task view", "Win + Tab"], ["Snip or record", "Win + Shift + S"],
        ["Previous desktop", "Win + Ctrl + Left"], ["Next desktop", "Win + Ctrl + Right"], ["Photos", ""]
    ]
    readonly property string bindings: Theme.shortcutKeys
    readonly property string letters: "ABCDEFGHIJKMNOPQRTUVWXY"
    // A profile change in another window invalidates a pending swap.
    onBindingsChanged: if (picker && picker.visible) picker.close()
    onVisibleChanged: if (!visible && picker) picker.close()

    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
    }

    Caption {
        width: parent.width
        color: Theme.muted
        font.pixelSize: Theme.px(13)
        text: "Choose an action to assign Win + a letter. Shortcuts shown under each action always work."
    }
    Grid {
        id: actionGrid
        width: parent.width
        columns: width >= Theme.px(560) ? 2 : 1
        spacing: 5
        Repeater {
            model: editor.actions
            delegate: AbstractButton {
                id: action
                required property int index
                required property var modelData
                readonly property string letter: editor.bindings.charAt(index)
                readonly property bool assigned: letter !== "-"
                objectName: "shortcut-action-" + index
                width: Math.floor((actionGrid.width + actionGrid.spacing) / actionGrid.columns) - actionGrid.spacing
                height: Math.max(Theme.px(48), labels.implicitHeight + 12)
                hoverEnabled: true
                Accessible.name: modelData[0] + ", " + keyLabel.text + (modelData[1] ? ", also " + modelData[1] : "")
                onClicked: picker.edit(index)
                background: Rectangle {
                    color: action.down || action.hovered || action.visualFocus ? Theme.hover : Theme.panel
                    radius: Math.min(8, Theme.radius)
                    border.color: action.visualFocus ? Theme.tint : Theme.line
                }
                Column {
                    id: labels
                    x: 11
                    width: keyCap.x - x - 6
                    anchors.verticalCenter: parent.verticalCenter
                    Caption {
                        width: parent.width
                        text: action.modelData[0]
                    }
                    Caption {
                        width: parent.width
                        text: action.modelData[1]
                        visible: text.length > 0
                        color: Theme.muted
                        font.pixelSize: Theme.px(12)
                    }
                }
                Rectangle {
                    id: keyCap
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.px(92)
                    height: Theme.px(29)
                    color: action.assigned ? Theme.base : "transparent"
                    radius: Math.min(5, Theme.radius)
                    border.color: action.hovered ? Theme.tint : Theme.line
                    Caption {
                        id: keyLabel
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: -8
                        font.pixelSize: Theme.px(13)
                        color: action.assigned ? Theme.text : Theme.tint
                        text: action.assigned ? "Win + " + action.letter : "Assign"
                    }
                    Icon {
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        name: "chevron-down"
                        size: 13
                        color: Theme.muted
                    }
                }
            }
        }
    }

    Caption {
        width: parent.width
        text: "Windows shortcuts"
        font.bold: true
    }
    Repeater {
        model: [
            ["Win + L", "Lock session"], ["Win / Win + S / Ctrl + Esc", "Start and search"],
            ["Ctrl + Shift + Esc", "Task manager"], ["Win + Space / Alt + Shift", "Switch input language"],
            ["Win + 1 … 0", "Activate taskbar app · Shift opens another instance"],
            ["Win + Home", "Minimize other windows or restore them"],
            ["Win + arrows / Win + Z", "Snap windows / layouts"],
            ["Alt + Tab / Alt + Shift + Tab", "Cycle windows forward / backward"],
            ["Win + . or Win + ;", "Emoji and symbols"],
            ["Win + Plus / Minus", "Magnify around the pointer"],
            ["Hold Win + comma", "Peek at the desktop"],
            ["Win + Shift + ← / →", "Move window between displays"],
            ["Win + Ctrl + 1 … 9", "Go to a desktop"],
            ["Win + Ctrl + D / F4", "Add or remove a desktop (1–9)"],
            ["Win + Pause", "System information"],
            ...[["W","Desktop widgets"],["P","Displays"],["X","Start context menu"],["K","Bluetooth"],
                ["G","Capture tools"],["U","Accessibility"],["H","Voice typing"],["Q","Search"],["T","Cycle tasks"]]
                .filter(pair => !editor.bindings.includes(pair[0])).map(pair => ["Win + "+pair[0],pair[1]])
        ]
        delegate: Row {
            required property var modelData
            width: editor.width
            Caption { width: parent.width*.45; text: parent.modelData[0]; color: Theme.tint }
            Caption { width: parent.width*.55; text: parent.modelData[1] }
        }
    }

    component KeyButton: AbstractButton {
        id: keyButton
        property bool highlighted: false
        property bool occupied: false
        hoverEnabled: true
        implicitHeight: Theme.px(33)
        Accessible.name: text
        background: Rectangle {
            color: keyButton.highlighted ? Theme.selection : keyButton.hovered ? Theme.hover : Theme.base
            border.color: keyButton.visualFocus || keyButton.down || keyButton.highlighted ? Theme.tint : Theme.line
            radius: Math.min(6, Theme.radius)
        }
        contentItem: Caption {
            text: keyButton.text
            color: keyButton.occupied && !keyButton.highlighted ? Theme.muted : Theme.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    Popup {
        id: picker
        objectName: "shortcut-picker"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(Theme.px(320), parent ? parent.width - 16 : 320)
        padding: 12
        focus: true
        modal: true
        onOpened: contentItem.forceActiveFocus(Qt.PopupFocusReason)
        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.42) }
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        property int target: 0
        property string pending: ""
        property string failure: ""
        readonly property int owner: pending ? editor.bindings.indexOf(pending) : -1
        readonly property string previous: editor.bindings.charAt(target)
        function edit(index) {
            target = index;
            pending = "";
            failure = "";
            open();
        }
        function choose(key, confirm = false) {
            if (key === previous) {
                close();
                return;
            }
            if (key.length !== 1 || (key !== "-" && !editor.letters.includes(key)))
                return;
            failure = "";
            const next = editor.bindings.split("");
            const occupied = key === "-" ? -1 : next.indexOf(key);
            if (occupied >= 0) {
                if (!confirm || pending !== key) {
                    pending = key;
                    return;
                }
                next[occupied] = previous;
            }
            next[target] = key;
            if (!Theme.store.apply({shortcutKeys: next.join("")}))
                failure = Theme.store.error || "Unable to save this shortcut.";
        }
        background: Rectangle {
            radius: Math.min(12, Theme.radius)
            color: Theme.panel
            border.color: Theme.rim
        }
        contentItem: Column {
            spacing: 9
            Keys.onPressed: event => {
                if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                    return;
                if (event.key >= Qt.Key_A && event.key <= Qt.Key_Z) {
                    event.accepted = true;
                    picker.choose(String.fromCharCode(event.key));
                }
            }
            Caption {
                width: parent.width
                text: editor.actions[picker.target][0]
                font.weight: Font.DemiBold
                font.pixelSize: Theme.px(16)
            }
            Caption {
                width: parent.width
                font.pixelSize: Theme.px(13)
                color: picker.owner >= 0 ? Theme.tint : Theme.muted
                text: picker.failure ? picker.failure : picker.owner < 0 ? "Choose or type a letter. Win + L, S and Z are reserved."
                    : "Win + " + picker.pending + " is assigned to " + editor.actions[picker.owner][0] +
                      (picker.previous === "-" ? ". Move it here?" : ". Swap with Win + " + picker.previous + "?")
            }
            Grid {
                id: alphabet
                width: parent.width
                columns: 5
                spacing: 5
                Repeater {
                    model: editor.letters.split("")
                    delegate: KeyButton {
                        required property string modelData
                        readonly property int assignedTo: editor.bindings.indexOf(modelData)
                        objectName: "shortcut-key-" + modelData
                        width: (alphabet.width - 4 * alphabet.spacing) / 5
                        text: modelData
                        highlighted: (picker.pending || picker.previous) === modelData
                        occupied: assignedTo >= 0
                        Accessible.name: "Win + " + modelData + (occupied ? ", " + editor.actions[assignedTo][0] : "")
                        onClicked: picker.choose(modelData)
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 6
                KeyButton {
                    objectName: "shortcut-cancel"
                    width: submit.visible ? submit.width : parent.width
                    text: "Cancel"
                    onClicked: picker.close()
                }
                KeyButton {
                    id: submit
                    objectName: picker.owner < 0 ? "shortcut-clear" : "shortcut-swap"
                    visible: picker.owner >= 0 || picker.previous !== "-"
                    width: (parent.width - parent.spacing) / 2
                    text: picker.owner < 0 ? "Clear" : picker.previous === "-" ? "Move" : "Swap"
                    highlighted: picker.owner >= 0
                    onClicked: picker.choose(picker.owner < 0 ? "-" : picker.pending, true)
                }
            }
        }
    }
}
