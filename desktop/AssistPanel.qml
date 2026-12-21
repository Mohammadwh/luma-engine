pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    readonly property string mode: desk.popup
    readonly property bool picker: mode === "emoji"
    readonly property bool speech: mode === "voice"
    color: Theme.panel
    border.color: Theme.rim
    radius: Theme.radius
    implicitWidth: 410
    implicitHeight: Math.min(540, body.implicitHeight + 36)
    MouseArea { anchors.fill: parent }
    component Note: QuickLabel {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        color: Theme.muted
        font.pixelSize: Theme.px(13)
    }
    ScrollView {
        anchors.fill: parent
        anchors.margins: 18
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: body
            width: parent.width
            spacing: 14
            RowLayout {
                Layout.fillWidth: true
                QuickLabel {
                    Layout.fillWidth: true
                    font.pixelSize: Theme.px(19)
                    font.weight: Font.DemiBold
                    text: root.picker ? qsTr("Emoji & symbols") : root.speech ? qsTr("Voice typing") : qsTr("Accessibility")
                }
                QuickButton {
                    text: qsTr("Close")
                    onClicked: desk.toggle(root.mode)
                }
            }
            Loader {
                Layout.fillWidth: true
                focus: true
                sourceComponent: root.picker ? emoji : root.speech ? voice : accessibility
            }
        }
    }
    Component {
        id: emoji
        ColumnLayout {
            id: category
            spacing: 12
            property int selected: 0
            readonly property var groups: [
                "😀 😃 😄 😁 😆 😅 😂 🤣 😊 😇 🙂 🙃 😉 😌 😍 🥰 😘 😋 😛 😝 😜 🤪 🤨 🧐 🤓 😎 🥳 🤩 😏 😒 😞 😔 😟 😕 🙁 😣 😖 😫 😩 🥺 😢 😭 😤 😠 😡 🤯 😳 🥵 🥶 😱 😨 😰 😥 🤗 🤔 🤭 🫡 🤫 😶 😐 😑 😬 🙄 😮 😴 🥱 😷 🤒 😈 👻 🤖 💩",
                "👋 🤚 🖐 ✋ 🖖 👌 🤌 ✌ 🤞 🤟 🤘 🤙 👈 👉 👆 👇 ☝ 👍 👎 ✊ 👊 👏 🙌 👐 🤲 🤝 🙏 💪 🫶 🫰 👀 👁 🧠 ❤️ 🧡 💛 💚 💙 💜 🖤 🤍 🤎 💔 💖 💕 💞 💯",
                "🌞 ☀ 🌤 🌥 🌧 🌈 ⚡ ❄ 🔥 💧 🌊 ⭐ 🌟 ✨ 🌙 🌕 🌍 🐱 🐶 🐰 🐻 🐼 🐯 🦊 🦁 🦋 🐥 🌼 🌹 🌷 🌻 🍀 🌱 🌳 🌿 🍎 🍉 🍇 🍊 🍋 🍒 🍓 🍕 🍔 🎂 🍰 ☕ 🍵",
                "✓ ✔ ✅ ❎ ❌ ⚠ ℹ ⭐ 💡 🎉 🎁 📌 🔔 🕐 📆 📷 💻 📱 🎧 🎵 🎶 🎮 🏆 ⚽ ✈ 🚀 🚗 🚲 🔒 🔑 👑 ✉ 📝 📁 📎 💬 📍 🌐 🧩 🛒",
                "© ® ™ ° ± × ÷ ≠ ≈ ≤ ≥ ∞ π ∑ √ μ α β γ Δ Ω € £ ¥ $ ﷼ ٪ ½ ⅓ ¼ ¾ → ← ↑ ↓ ↔ ↗ ↘ ⇒ ⇐ ⌘ ⌥ ⇧ ⏎ • … — – « » “ ” ‘ ’ ❖ ◆ ● ★ ♥"
            ]
            RowLayout {
                Layout.fillWidth: true
                Repeater {
                    model: ["😀","👋","🌍","🎉","Ω"]
                    QuickButton {
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true
                        text: modelData
                        primary: category.selected === index
                        hint: [qsTr("Faces"),qsTr("Hands & hearts"),qsTr("Nature & food"),qsTr("Objects"),qsTr("Symbols")][index]
                        onClicked: { category.selected = index; grid.currentIndex = 0; grid.forceActiveFocus() }
                    }
                }
            }
            GridView {
                id: grid
                objectName: "emoji-picker"
                Layout.fillWidth: true
                Layout.preferredHeight: 240
                model: category.groups[category.selected].split(" ")
                clip: true
                cellWidth: Math.floor(width / Math.max(1,Math.floor(width / 40)))
                cellHeight: 40
                keyNavigationEnabled: true
                Component.onCompleted: forceActiveFocus()
                Keys.onReturnPressed: if (currentIndex >= 0) desk.insertText(model[currentIndex])
                Keys.onEnterPressed: if (currentIndex >= 0) desk.insertText(model[currentIndex])
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: cell
                    required property string modelData
                    width: grid.cellWidth
                    height: grid.cellHeight
                    radius: 8
                    color: touch.containsMouse || (grid.activeFocus && GridView.isCurrentItem) ? Theme.hover : "transparent"
                    Text { anchors.centerIn: parent; text: cell.modelData; color: Theme.text; font.pixelSize: 23 }
                    MouseArea {
                        id: touch
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: desk.insertText(cell.modelData)
                    }
                }
            }
            Note { text: qsTr("Select to copy and paste. Use manual paste in terminals.") }
        }
    }
    Component {
        id: voice
        ColumnLayout {
            spacing: 12
            Note {
                text: desk.speechReady ? qsTr("Transcription runs locally. Recording stops after 60 seconds or when you close this panel.")
                    : qsTr("Download the multilingual Whisper Tiny model from Hugging Face once (78 MB). Your audio stays on this computer.")
            }
            RowLayout {
                visible: desk.speechReady
                Layout.fillWidth: true
                QuickLabel { text: qsTr("Language"); Layout.fillWidth: true }
                ComboBox {
                    id: language
                    model: [qsTr("Automatic"),"فارسی","English"]
                    enabled: !desk.speechMode
                    palette.button: Theme.base; palette.buttonText: Theme.text
                    palette.base: Theme.panel; palette.text: Theme.text
                }
            }
            QuickButton {
                Layout.fillWidth: true
                primary: true
                objectName: "speech-action"
                text: desk.speechMode === "download" ? qsTr("Downloading… Cancel")
                    : desk.speechMode === "record" ? qsTr("● Listening · Stop and transcribe")
                    : desk.speechMode === "stopping" ? qsTr("Finishing…")
                    : desk.speechMode === "decode" ? qsTr("Transcribing… Cancel")
                    : desk.speechReady ? qsTr("Start recording") : qsTr("Download model")
                enabled: desk.speechMode !== "stopping"
                onClicked: desk.speechAction(desk.speechMode === "record" ? "stop" : desk.speechMode ? "cancel"
                                             : desk.speechReady ? "record" : "download", ["auto","fa","en"][language.currentIndex])
            }
            Note { visible: !!text; text: desk.speechNotice; color: "#ffa988" }
            ScrollView {
                visible: desk.speechReady
                Layout.preferredHeight: 108
                Layout.fillWidth: true
                TextArea {
                    id: transcript
                    objectName: "speech-result"
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.px(15)
                    wrapMode: TextEdit.Wrap
                    placeholderText: qsTr("Review your transcript before inserting")
                    placeholderTextColor: Theme.muted
                    background: Rectangle { radius: 7; color: Theme.base; border.color: Theme.line }
                }
            }
            QuickButton {
                visible: desk.speechReady
                enabled: !desk.speechMode && !!transcript.text.trim()
                text: qsTr("Copy and insert")
                Layout.fillWidth: true
                onClicked: desk.insertText(transcript.text)
            }
            Connections {
                target: desk
                function onTranscriptReady(text) { transcript.text = text; transcript.forceActiveFocus() }
            }
        }
    }
    Component {
        id: accessibility
        ColumnLayout {
            spacing: 12
            Repeater {
                model: [{key:"highContrast", title:qsTr("High contrast")},
                        {key:"animations", title:qsTr("Interface animations")}]
                RowLayout {
                    id: option
                    required property var modelData
                    Layout.fillWidth: true
                    QuickLabel { Layout.fillWidth: true; text: option.modelData.title }
                    QuickButton {
                        primary: !!Theme.options[option.modelData.key]
                        text: primary ? qsTr("On") : qsTr("Off")
                        onClicked: Theme.store.apply({[option.modelData.key]: !primary})
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                QuickLabel { Layout.fillWidth: true; text: qsTr("Text size") + " · " + (Theme.options.textScale ?? 100) + "%" }
                QuickButton {
                    text: "−"; enabled: (Theme.options.textScale ?? 100) > 90
                    onClicked: Theme.store.apply({textScale:Math.max(90, (Theme.options.textScale ?? 100)-5)})
                }
                QuickButton {
                    text: "+"; enabled: (Theme.options.textScale ?? 100) < 120
                    onClicked: Theme.store.apply({textScale:Math.min(120, (Theme.options.textScale ?? 100)+5)})
                }
            }
            QuickButton { objectName: "accessibility-voice"; text: qsTr("Voice typing  ·  Win + H"); Layout.fillWidth: true; onClicked: desk.toggle("voice") }
            Note { text: qsTr("Press Win + Plus or Win + Minus to magnify around the pointer, up to 400%.") }
        }
    }
}
