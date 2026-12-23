pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Window {
    id: win
    required property var agent
    title: qsTr("Luma · Authentication")
    flags: Qt.Dialog | Qt.FramelessWindowHint
    color: "transparent"
    width: Math.min(Screen.width - 24, Math.max(432, Theme.px(450)))
    height: Math.min(Screen.height - 24, content.implicitHeight + 44)
    visible: false
    property string action
    property string description
    property string program
    property var accounts: []
    property string stage: "idle"
    property string feedback
    property string question
    property bool echo: false
    // A custom panel can have different luminance from the desktop.
    readonly property color panelAccent: Theme.panelLight === Theme.light ? Theme.tint : Theme.panelText
    readonly property color errorInk: Theme.light ? "#a22a16" : "#ffc4ab"

    function submit() {
        if (stage === "choose" || stage === "retry") {
            feedback = ""
            stage = "busy"
            win.agent.choose(account.currentIndex)
        } else if (stage === "input") {
            stage = "busy"
            win.agent.respond(answer.text)
            answer.clear()
        }
    }
    onClosing: event => { event.accepted = false; win.agent.cancelAuthentication() }
    Shortcut { sequence: "Escape"; enabled: win.visible; onActivated: win.agent.cancelAuthentication() }
    Connections {
        target: win.agent
        function onOpened(action, message, program, users, index) {
            win.action = action
            win.description = message
            win.program = program
            win.accounts = users
            account.currentIndex = index
            answer.clear()
            win.feedback = ""
            win.stage = users.length > 1 ? "choose" : "busy"
            viewport.contentY = 0
            win.show()
            win.requestActivate()
            if (users.length > 1) account.forceActiveFocus()
        }
        function onPrompt(label, echo) {
            answer.clear()
            win.question = label
            win.echo = echo
            win.stage = "input"
            answer.forceActiveFocus()
        }
        function onNotice(text) { win.feedback = text }
        function onFailed() {
            answer.clear()
            win.feedback = qsTr("Authentication failed. Check your account and try again.")
            win.stage = "retry"
            confirm.forceActiveFocus()
        }
        function onDismissed() {
            answer.clear()
            win.hide()
            win.stage = "idle"
            win.feedback = win.description = win.program = win.action = win.question = ""
            win.accounts = []
        }
    }

    component Copy: Text {
        textFormat: Text.PlainText
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        wrapMode: Text.Wrap
    }
    component Action: Button {
        id: button
        property bool primary: false
        implicitHeight: Math.max(38, label.implicitHeight + 14)
        contentItem: Copy {
            id: label
            text: button.text
            color: button.primary ? Theme.inkFor(button.background.color) : Theme.panelText
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        opacity: !enabled ? .5 : down ? .72 : 1
        background: Rectangle {
            radius: Math.min(Theme.radius, 8)
            color: button.primary ? (button.hovered ? Qt.lighter(Theme.tint, 1.1) : Theme.tint)
                                  : (button.hovered ? Qt.tint(Theme.panel, Qt.alpha(Theme.panelText, .08)) : Theme.panel)
            border.color: button.visualFocus ? Theme.text : Theme.line
        }
    }
    Rectangle {
        objectName: "authSurface"
        anchors.fill: parent
        color: Theme.base
        radius: Theme.radius
        border.color: Theme.rim
        DragHandler { onActiveChanged: if (active) win.startSystemMove() }
    }
    Flickable {
        id: viewport
        anchors.fill: parent
        anchors.margins: 22
        clip: true
        contentHeight: content.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Column {
            id: content
            width: viewport.width
            spacing: 13
            Row {
                spacing: 13
                Rectangle {
                    width: 46; height: 46; radius: 14; color: Theme.hover
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 10; width: 16; height: 20; radius: 8
                        color: "transparent"; border.width: 2; border.color: Theme.tint
                    }
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 19; width: 23; height: 17; radius: 4; color: Theme.tint
                        Rectangle { anchors.centerIn: parent; width: 4; height: 7; radius: 2; color: Theme.tintInk }
                    }
                }
                Column {
                    width: content.width - 62
                    Copy { text: "LUMA"; font.letterSpacing: 2; font.pixelSize: Theme.px(11); color: Theme.tint; font.bold: true }
                    Copy { width: parent.width; text: qsTr("Authentication required"); font.pixelSize: Theme.px(20); font.weight: Font.DemiBold }
                }
            }
            Copy { width: parent.width; text: win.description }
            Rectangle {
                width: parent.width; height: details.implicitHeight + 22
                color: Theme.panel; radius: Math.min(Theme.radius, 9); border.color: Theme.line
                Column {
                    id: details
                    anchors.centerIn: parent; width: parent.width - 24; spacing: 5
                    Copy { width: parent.width; text: win.action; color: win.panelAccent; font.pixelSize: Theme.px(13) }
                    Copy { width: parent.width; visible: !!text; text: win.program; color: Theme.panelMuted; font.pixelSize: Theme.px(12) }
                    Copy { width: parent.width; color: Theme.panelText; text: qsTr("Account   ·   %1").arg(account.currentText); font.weight: Font.DemiBold }
                }
            }
            ComboBox {
                id: account
                model: win.accounts
                width: parent.width
                visible: win.accounts.length > 1 && (win.stage === "choose" || win.stage === "retry")
                palette.button: Theme.panel; palette.buttonText: Theme.panelText
                palette.base: Theme.panel; palette.text: Theme.panelText
                palette.window: Theme.panel; palette.windowText: Theme.panelText
                palette.highlight: win.panelAccent
                palette.highlightedText: Theme.inkFor(win.panelAccent)
            }
            Copy { width: parent.width; visible: !!text; text: win.feedback; color: win.errorInk }
            Column {
                width: parent.width; spacing: 6
                visible: win.stage === "input"
                Copy { width: parent.width; text: win.question; color: Theme.muted }
                TextField {
                    id: answer
                    objectName: "authAnswer"
                    width: parent.width; implicitHeight: Math.max(42, contentHeight + 16)
                    font.family: Theme.fontFamily; font.pixelSize: Theme.px(16)
                    leftPadding: 12; color: Theme.panelText; selectionColor: win.panelAccent
                    selectedTextColor: Theme.inkFor(win.panelAccent)
                    echoMode: win.echo ? TextInput.Normal : TextInput.Password
                    passwordMaskDelay: 0
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: win.question
                    background: Rectangle {
                        radius: Math.min(Theme.radius, 8); color: Theme.panel
                        border.color: answer.activeFocus ? win.panelAccent : Theme.line
                    }
                    onAccepted: win.submit()
                }
            }
            Row {
                spacing: 10
                Action { width: (content.width-10)/2; text: qsTr("Cancel"); onClicked: win.agent.cancelAuthentication() }
                Action {
                    id: confirm
                    width: (content.width-10)/2; primary: true
                    enabled: ["input","choose","retry"].includes(win.stage)
                    text: win.stage === "retry" ? qsTr("Try again") : win.stage === "choose" ? qsTr("Continue")
                          : win.stage === "busy" ? qsTr("Checking…") : qsTr("Authenticate")
                    onClicked: win.submit()
                }
            }
        }
    }
}
