pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

WidgetPanel {
    id: inbox
    title: "Luma · Inbox"
    iconName: "mail"
    property bool remote: false
    property bool credentials: false
    property var messages: []
    property int selected: -1
    function refresh() {
        selected=-1
        if (remote) {
            if (!password.text || !host.text || !account.text) { credentials=true; return }
            send({op:"imap",host:host.text.trim(),user:account.text.trim(),password:password.text})
            password.clear()
        } else send({op:"mail"})
    }
    onCompleted: reply => {
        messages=reply.messages
        credentials=false
    }
    onClosing: { password.clear(); messages=[]; selected=-1 }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 16; spacing: 10
        RowLayout {
            QuickButton {
                text: "Maildir"; primary: !inbox.remote; enabled: !inbox.job
                onClicked: { inbox.remote=false; inbox.credentials=false; password.clear(); inbox.messages=[]; inbox.refresh() }
            }
            QuickButton {
                text: "IMAP"; primary: inbox.remote; enabled: !inbox.job
                onClicked: { inbox.remote=true; inbox.credentials=true; inbox.messages=[]; inbox.selected=-1; inbox.warning="" }
            }
            Item { Layout.fillWidth: true }
            QuickButton { text: inbox.job ? "Stop" : "Refresh"; framed: true; onClicked: inbox.job ? inbox.cancel() : inbox.refresh() }
        }
        ColumnLayout {
            visible: inbox.credentials
            Layout.fillWidth: true
            QuickLabel {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: "Read the latest 12 messages over TLS (port 993). Use an app password. It is not saved."
                color: Theme.muted
            }
            WidgetInput { id: host; placeholderText: "IMAP host"; onTextEdited: password.clear() }
            WidgetInput { id: account; placeholderText: "Mail account"; onTextEdited: password.clear() }
            WidgetInput {
                id: password; placeholderText: "App password"; echoMode: TextInput.Password
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                onAccepted: inbox.refresh()
            }
            QuickButton { text: "Read inbox"; primary: true; enabled: !inbox.job && !!host.text && !!account.text && !!password.text; onClicked: inbox.refresh() }
        }
        QuickLabel {
            Layout.fillWidth: true; visible: !!text; wrapMode: Text.Wrap; color: Theme.tint
            text: inbox.job ? "Reading mail…" : inbox.warning || (!inbox.messages.length && !inbox.credentials ?
                (inbox.remote ? "No messages." : "No mail in ~/Maildir. Select IMAP to read a remote mailbox.") : "")
        }
        ListView {
            id: list
            Layout.fillHeight: true; Layout.fillWidth: true
            clip: true; spacing: 6
            model: inbox.messages
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: letter
                required property var modelData
                required property int index
                readonly property bool expanded: index===inbox.selected
                width: list.width-10
                height: lines.implicitHeight+24
                radius: 10; color: expanded ? Theme.hover : Theme.panel
                Column {
                    id: lines
                    x: 13; y: 12; width: parent.width-26; spacing: 5
                    QuickLabel { width: parent.width; text: letter.modelData.sender; color: Theme.tint; font.pixelSize: Theme.px(12) }
                    QuickLabel { width: parent.width; text: letter.modelData.subject; font.weight: Font.DemiBold; wrapMode: Text.Wrap }
                    QuickLabel { width: parent.width; text: letter.modelData.date; visible: letter.expanded; color: Theme.muted }
                    QuickLabel {
                        width: parent.width; text: letter.modelData.body; wrapMode: Text.Wrap
                        maximumLineCount: letter.expanded ? 12000 : 2
                        color: letter.expanded ? Theme.text : Theme.muted
                    }
                }
                TapHandler {
                    onTapped: {
                        inbox.selected=letter.expanded ? -1 : letter.index
                        Qt.callLater(() => list.positionViewAtIndex(letter.index,ListView.Beginning))
                    }
                }
            }
        }
    }
}
