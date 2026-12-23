pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "files-archive-dialog"
    required property var job
    readonly property bool creating: job.mode === "zip"
    readonly property bool running: job.busy || job.cancelling
    readonly property bool unlock: job.passwordRequired && !running
    readonly property bool canSubmit: !running && target.text.trim().length > 0 && (!unlock || password.length > 0)
    readonly property bool small: parent && parent.height < 410
    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
    anchors.centerIn: parent
    width: Math.min(508, parent ? parent.width - 24 : 508)
    padding: small ? 16 : 21
    implicitHeight: stack.implicitHeight + topPadding + bottomPadding
    background: Rectangle {
        color: Theme.panel
        border.color: Theme.rim
        radius: Math.min(12, Theme.radius)
    }

    function present() {
        if (visible || running)
            return;
        target.text = job.destination;
        password.clear();
        reveal.checked = job.mode === "extract";
        open();
        if (job.mode === "quick" || job.mode === "here")
            submit();
        else
            focusInput();
    }

    function focusInput() {
        if (!visible)
            return;
        if (running) {
            cancel.forceActiveFocus();
        } else if (unlock) {
            password.forceActiveFocus();
        } else {
            target.forceActiveFocus();
            const start = target.text.lastIndexOf("/") + 1;
            const end = creating && target.text.toLowerCase().endsWith(".zip") ? target.length - 4 : target.length;
            if (end > start)
                target.select(start, end);
            else
                target.cursorPosition = target.length;
        }
    }

    function submit() {
        if (!visible || !canSubmit)
            return;
        job.start(target.text, unlock ? password.text : "", job.mode === "extract" && reveal.checked);
        password.clear();
        Qt.callLater(dialog.focusInput);
    }

    function dismiss() {
        if (job.cancelling)
            return;
        if (job.busy)
            job.cancel();
        else
            close();
    }

    onRunningChanged: if (visible) Qt.callLater(dialog.focusInput)
    onUnlockChanged: if (visible) Qt.callLater(dialog.focusInput)
    onClosed: password.clear()
    Connections {
        target: dialog.job
        function onFinished() {
            if (dialog.visible)
                dialog.close();
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && !picker.visible && !targetMenu.menuOpen && !passwordMenu.menuOpen
        autoRepeat: false
        onActivated: dialog.dismiss()
    }
    LumaPicker {
        foldersOnly: true
        id: picker
        title: dialog.creating ? "Choose where to save the ZIP file" : "Select destination folder"
        onAccepted: {
            let path = dialog.job.destinationIn(selectedFolder);
            if (dialog.creating) {
                const name = target.text.slice(target.text.lastIndexOf("/") + 1);
                if (name.length)
                    path = path.slice(0, path.lastIndexOf("/") + 1) + name;
            }
            target.text = path;
            Qt.callLater(dialog.focusInput);
        }
    }

    component Caption: Text {
        color: Theme.panelText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        Layout.minimumWidth: 0
    }
    component Field: TextField {
        id: field
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 36
        color: Theme.panelText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        selectionColor: Theme.selection
        selectedTextColor: Theme.text
        placeholderTextColor: Theme.panelMuted
        selectByMouse: true
        leftPadding: 11
        rightPadding: 11
        onAccepted: dialog.submit()
        background: Rectangle {
            radius: Math.min(6, Theme.radius)
            color: Theme.panelLight ? Qt.lighter(Theme.panel, 1.06) : Qt.darker(Theme.panel, 1.25)
            border.color: field.activeFocus ? Theme.tint : Theme.rim
        }
    }
    component Action: AbstractButton {
        id: control
        property bool primary: false
        hoverEnabled: true
        implicitWidth: Math.max(94, contentItem.implicitWidth + 28)
        implicitHeight: 34
        opacity: enabled ? 1 : 0.5
        Accessible.name: text
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        contentItem: Caption {
            horizontalAlignment: Text.AlignHCenter
            text: control.text
            font.weight: control.primary ? Font.DemiBold : Font.Medium
            color: control.primary ? Theme.tintInk : Theme.panelText
        }
        background: Rectangle {
            color: control.primary ? (control.hovered ? Qt.lighter(Theme.tint, 1.1) : Theme.tint)
                                  : control.hovered ? Theme.hover : "#0effffff"
            opacity: control.down ? 0.75 : 1
            border.color: control.visualFocus ? Theme.text : control.primary ? "transparent" : Theme.rim
            radius: Math.min(6, Theme.radius)
        }
    }

    contentItem: ColumnLayout {
        id: stack
        spacing: dialog.small ? 10 : 15
        RowLayout {
            spacing: 12
            Layout.fillWidth: true
            Rectangle {
                implicitWidth: 42
                implicitHeight: 42
                radius: Math.min(10, Theme.radius)
                color: Theme.hover
                Icon {
                    anchors.centerIn: parent
                    size: 24
                    name: dialog.unlock ? "lock" : dialog.creating ? "archive" : "extract"
                    color: Theme.tint
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Caption {
                    Layout.fillWidth: true
                    font.pixelSize: Theme.px(18)
                    font.weight: Font.DemiBold
                    text: dialog.job.cancelling ? "Cancelling…"
                        : dialog.unlock ? "Password required"
                        : dialog.running ? (dialog.creating ? "Creating ZIP file…" : "Extracting files…")
                        : dialog.creating ? "Create ZIP file" : "Extract files"
                }
                Caption {
                    Layout.fillWidth: true
                    text: dialog.job.label
                    color: Theme.panelMuted
                    font.pixelSize: Theme.px(13)
                    elide: Text.ElideMiddle
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: !dialog.running && !dialog.unlock
            spacing: 7
            Caption {
                text: dialog.creating ? "Save archive as" : "Extract to"
                font.weight: Font.Medium
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 9
                Field {
                    id: target
                    objectName: "archive-target"
                    Accessible.name: dialog.creating ? "Archive path" : "Destination folder"
                    placeholderText: dialog.creating ? "Full path to a ZIP file" : "Full path to a folder"
                    EditMenu { id: targetMenu; field: target }
                }
                Action {
                    objectName: "archive-browse"
                    text: "Browse…"
                    onClicked: {
                        picker.currentFolder = dialog.job.parentFolder;
                        picker.open();
                    }
                }
            }
            CheckBox {
                id: reveal
                objectName: "archive-show"
                text: "Show extracted files when complete"
                visible: dialog.job.mode === "extract"
                padding: 0
                spacing: 9
                implicitHeight: 28
                indicator: Rectangle {
                    implicitWidth: 18
                    implicitHeight: 18
                    y: (reveal.height - height) / 2
                    radius: 4
                    color: reveal.checked ? Theme.tint : "transparent"
                    border.color: reveal.visualFocus ? Theme.text : reveal.checked ? Theme.tint : Theme.muted
                    Icon {
                        visible: reveal.checked
                        anchors.centerIn: parent
                        size: 14
                        name: "check"
                        stroke: 2.4
                        color: Theme.tintInk
                    }
                }
                contentItem: Caption {
                    leftPadding: reveal.indicator.width + reveal.spacing
                    text: reveal.text
                    font.pixelSize: Theme.px(13)
                }
                Keys.onReturnPressed: dialog.submit()
                Keys.onEnterPressed: dialog.submit()
            }
        }

        ColumnLayout {
            visible: dialog.unlock
            Layout.fillWidth: true
            spacing: 7
            Caption { text: "Enter the password for this archive." }
            Field {
                id: password
                objectName: "archive-password"
                Accessible.name: "Archive password"
                placeholderText: "Password"
                echoMode: TextInput.Password
                passwordMaskDelay: 0
                inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                EditMenu { id: passwordMenu; field: password }
            }
        }

        ColumnLayout {
            visible: dialog.running
            Layout.fillWidth: true
            spacing: 9
            RowLayout {
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    color: Theme.panelMuted
                    text: target.text
                    elide: Text.ElideMiddle
                    font.pixelSize: Theme.px(13)
                }
                Caption {
                    visible: dialog.job.progress >= 0 && !dialog.job.cancelling
                    font.weight: Font.Medium
                    text: Math.floor(Math.min(1, Math.max(0, dialog.job.progress)) * 100) + "%"
                }
            }
            ProgressBar {
                id: progress
                objectName: "archive-progress"
                Layout.fillWidth: true
                Layout.preferredHeight: 6
                indeterminate: dialog.job.progress < 0 || dialog.job.cancelling
                value: Math.max(0, dialog.job.progress)
                background: Rectangle {
                    color: Theme.line
                    radius: 3
                }
                contentItem: Item {
                    clip: true
                    Rectangle {
                        width: parent.width * (progress.indeterminate ? 0.27 : progress.position)
                        height: parent.height
                        radius: 3
                        color: Theme.tint
                        property real sweep
                        x: progress.indeterminate ? (parent.width + width) * (Theme.animations ? sweep : 0.5) - width : 0
                        NumberAnimation on sweep {
                            running: dialog.visible && dialog.running && progress.indeterminate && Theme.animations
                            loops: Animation.Infinite
                            from: 0
                            to: 1
                            duration: Theme.ms(1100)
                        }
                    }
                }
            }
        }

        Caption {
            objectName: "archive-error"
            Layout.fillWidth: true
            visible: !dialog.running && !!text
            text: dialog.job.error
            color: Theme.panelLight ? "#a1172c" : "#ffbac2"
            font.pixelSize: Theme.px(13)
            wrapMode: Text.Wrap
            maximumLineCount: 3
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 9
            Action {
                id: confirm
                objectName: "archive-confirm"
                primary: true
                visible: !dialog.running
                enabled: dialog.canSubmit
                text: dialog.creating ? "Create" : "Extract"
                onClicked: dialog.submit()
            }
            Action {
                id: cancel
                objectName: "archive-cancel"
                enabled: !dialog.job.cancelling
                text: dialog.job.cancelling ? "Cancelling…" : "Cancel"
                onClicked: dialog.dismiss()
            }
        }
    }
}
