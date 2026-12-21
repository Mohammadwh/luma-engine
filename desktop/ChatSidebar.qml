pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

WidgetPanel {
    id: chat
    title: "Luma · AI chat"
    iconName: "mail"
    width: Math.min(435,Screen.width-32)
    property var history: []
    property bool configuring: true
    function ask() {
        const text=compose.text.trim()
        if (!text || job || !modelName.text.trim()) return
        const next=history.concat([{role:"user",content:text}])
        if (send({op:"chat",endpoint:endpoint.text.trim(),model:modelName.text.trim(),
                  key:keyField.text,history:next.slice(-16)})) {
            history=next.slice(-64)
            compose.clear()
            configuring=false
        }
    }
    onCompleted: reply => history=history.concat([{role:"assistant",content:reply.text}])
    onClosing: {
        keyField.clear()
        history=[]
        compose.clear()
    }
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 16; spacing: 9
        RowLayout {
            QuickLabel {
                Layout.fillWidth: true
                text: modelName.text || "AI chat"
                font.weight: Font.DemiBold
                color: Theme.tint
            }
            QuickButton { text: "Server"; framed: true; enabled: !chat.job; onClicked: chat.configuring=!chat.configuring }
            QuickButton { text: "Clear"; onClicked: { chat.cancel(); chat.history=[]; chat.warning="" } }
        }
        ColumnLayout {
            visible: chat.configuring
            Layout.fillWidth: true
            QuickLabel {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.muted
                text: "Use a running Ollama model or an OpenAI-compatible HTTPS server. Sending shares recent messages with that server. Closing clears this chat and key."
            }
            WidgetInput {
                id: endpoint; text: "http://127.0.0.1:11434/v1/chat/completions"
                placeholderText: "Chat completions URL"
                onTextEdited: { keyField.clear(); chat.history=[] }
            }
            WidgetInput { id: modelName; text: "llama3.2"; placeholderText: "Model name"; maximumLength: 160 }
            WidgetInput {
                id: keyField; placeholderText: "API key if required"
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
            }
        }
        ListView {
            id: messages
            Layout.fillHeight: true; Layout.fillWidth: true
            spacing: 10; clip: true
            model: chat.history
            onCountChanged: Qt.callLater(() => messages.positionViewAtEnd())
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: bubble
                required property var modelData
                color: modelData.role==="user" ? Theme.hover : Theme.panel
                radius: 11
                width: messages.width-9
                height: body.implicitHeight+26
                QuickLabel {
                    id: body
                    x: 13; y: 13; width: parent.width-26
                    text: bubble.modelData.content
                    wrapMode: Text.Wrap
                    lineHeight: 1.2
                }
            }
        }
        QuickLabel {
            Layout.fillWidth: true; visible: !!text; wrapMode: Text.Wrap; color: Theme.tint
            text: chat.job ? "Waiting for the model…" : chat.warning
        }
        RowLayout {
            WidgetInput {
                id: compose; placeholderText: "Ask a question"
                enabled: !chat.job
                onAccepted: chat.ask()
            }
            QuickButton {
                text: chat.job ? "Stop" : "Send"; primary: true
                enabled: !!chat.job || (!!compose.text.trim() && !!modelName.text.trim())
                onClicked: chat.job ? chat.cancel() : chat.ask()
            }
        }
    }
}
