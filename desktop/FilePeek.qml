pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: peek
    objectName: "files-peek"
    required property var model
    property int index: -1
    property int request: 0
    property var entry: ({})
    property var sample: ({})
    readonly property bool textReady: typeof sample.text === "string"
    readonly property bool pending: delay.running || request > 0 || picture.status === Image.Loading
    modal: true
    focus: true
    padding: 14
    width: Math.min(960, parent.width - 38)
    height: Math.min(775, parent.height - 38)
    anchors.centerIn: parent
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { color: Theme.panel; border.color: Theme.rim; radius: Theme.radius }

    function showItem(position) {
        if (position < 0 || position >= model.count) return;
        request = 0;
        sample = {};
        index = position;
        entry = model.properties(position);
        document.contentY = 0;
        delay.stop();
        if (!visible) open();
        if (!entry.thumbnail && !entry.target) delay.restart();
    }
    onClosed: {
        request = 0;
        delay.stop();
        entry = {};
        sample = {};
        index = -1;
    }
    Timer {
        id: delay
        interval: 85
        onTriggered: if (peek.visible) peek.request = peek.model.peek(peek.index, Theme.options.filesTextPreview ?? true)
    }
    Connections {
        target: peek.model
        function onPeekReady(token, sample) {
            if (token !== peek.request || !peek.visible) return;
            peek.request = 0;
            peek.sample = sample;
        }
        function onModelAboutToBeReset() { if (peek.visible) peek.close(); }
    }
    Shortcut { sequence: "Space"; enabled: peek.visible; autoRepeat: false; onActivated: peek.close() }
    Shortcut { sequence: "Left"; enabled: peek.visible; onActivated: peek.showItem(peek.index - 1) }
    Shortcut { sequence: "Right"; enabled: peek.visible; onActivated: peek.showItem(peek.index + 1) }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Icon { name: peek.entry.folder ? "folder" : "file"; size: 19; color: Theme.tint }
            QuickLabel {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                font.weight: Font.DemiBold
                text: peek.entry.label || ""
                elide: Text.ElideMiddle
            }
            QuickButton { text: "Previous"; glyph: "arrow-left"; enabled: peek.index > 0; onClicked: peek.showItem(peek.index-1) }
            QuickButton { text: "Next"; glyph: "arrow-right"; enabled: peek.index+1 < peek.model.count; onClicked: peek.showItem(peek.index+1) }
            QuickButton { text: "Close preview"; glyph: "x"; onClicked: peek.close() }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.base
            radius: 8
            clip: true
            Image {
                id: picture
                objectName: "files-peek-image"
                anchors.fill: parent
                anchors.margins: 8
                source: peek.entry.thumbnail || peek.sample.source || ""
                sourceSize: Qt.size(1760, 1440)
                asynchronous: true
                cache: false
                autoTransform: true
                fillMode: Image.PreserveAspectFit
            }
            Flickable {
                id: document
                visible: peek.textReady
                anchors.fill: parent
                anchors.margins: 12
                clip: true
                contentHeight: body.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                Text {
                    id: body
                    objectName: "files-peek-text"
                    width: parent.width - 14
                    color: Theme.text
                    text: peek.sample.text || (peek.textReady ? "Empty file" : "")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    lineHeight: 1.34
                    font.family: typeof lumaFonts !== "undefined" ? lumaFonts.monoFamily : "monospace"
                    font.pixelSize: Theme.px(15)
                }
            }
            Column {
                anchors.centerIn: parent
                width: parent.width - 44
                spacing: 11
                visible: !peek.textReady && picture.status !== Image.Ready
                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "file"; size: 46; color: Theme.tint }
                QuickLabel {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: peek.pending ? "Preparing preview…" : (peek.entry.type || "File") + "  ·  Preview unavailable"
                }
                QuickLabel {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: peek.entry.target || peek.entry.modified || ""
                    color: Theme.muted
                }
            }
        }
        RowLayout {
            QuickLabel {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: [peek.entry.type, peek.entry.bytes, peek.sample.note,
                       peek.sample.truncated ? (peek.entry.folder ? "First 100 entries" : "First 12 KiB") : ""].filter(Boolean).join("  ·  ")
                font.pixelSize: Theme.px(12)
                color: Theme.muted
            }
            QuickLabel { text: "Luma Peek   ·   Space to close"; font.pixelSize: Theme.px(12); color: Theme.tint }
        }
    }
}
