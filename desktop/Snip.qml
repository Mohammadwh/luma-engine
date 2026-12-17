pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Item {
    id: snip
    focus: true
    // Only write selection when committing. A timeout, output change or dismissal
    // while reviewing the recording area must never start recording.
    property rect selection: Qt.rect(0, 0, 0, 0)
    property bool videoMode: false
    property point start: Qt.point(0, 0)
    property point end: Qt.point(0, 0)
    property bool dragging: false
    readonly property real boxLeft: Math.min(start.x, end.x)
    readonly property real boxTop: Math.min(start.y, end.y)
    readonly property real boxRight: Math.max(start.x, end.x)
    readonly property real boxBottom: Math.max(start.y, end.y)
    readonly property real sx: framePixels.width / Math.max(1, width)
    readonly property real sy: framePixels.height / Math.max(1, height)
    // Round the near and far edges independently so the size badge, border and
    // clipboard agree at fractional scales and with reverse drags.
    readonly property int px: Math.round(boxLeft * sx)
    readonly property int py: Math.round(boxTop * sy)
    readonly property int pw: Math.round(boxRight * sx) - px
    readonly property int ph: Math.round(boxBottom * sy) - py
    readonly property bool hasArea: pw > 0 && ph > 0
    readonly property bool canSelect: !videoMode || recorderAvailable
    readonly property bool canStart: videoMode && recorderAvailable && !dragging && pw >= 2 && ph >= 2

    function position(x, y) {
        // The pointer can only reach the last pixel, not the outer edge.
        return Qt.point(x >= width - 1 ? width : Math.max(0, x), y >= height - 1 ? height : Math.max(0, y));
    }
    function chooseMode(video) {
        if (videoMode !== video) {
            start = end = Qt.point(0, 0);
            videoMode = video;
        }
        forceActiveFocus();
    }
    function commit() {
        if (!hasArea || (videoMode && !canStart))
            return;
        selection = Qt.rect(px, py, pw, ph);
        Qt.quit();
    }
    function fullScreen() {
        start = Qt.point(0, 0);
        end = Qt.point(width, height);
        if (!videoMode)
            commit();
    }
    function cancel() {
        selection = Qt.rect(0, 0, 0, 0);
        Qt.quit();
    }

    Shortcut {
        sequence: "Escape"
        context: Qt.ApplicationShortcut
        autoRepeat: false
        onActivated: snip.cancel()
    }
    Shortcut {
        sequence: "Ctrl+A"
        context: Qt.ApplicationShortcut
        autoRepeat: false
        enabled: !snip.dragging && snip.canSelect
        onActivated: snip.fullScreen()
    }
    Shortcut {
        sequence: "S"
        autoRepeat: false
        enabled: !snip.dragging
        onActivated: snip.chooseMode(false)
    }
    Shortcut {
        sequence: "R"
        autoRepeat: false
        enabled: !snip.dragging
        onActivated: snip.chooseMode(true)
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        autoRepeat: false
        enabled: snip.canStart
        onActivated: snip.commit()
    }

    Image {
        anchors.fill: parent
        source: "image://snip/screen"
        cache: false
        smooth: false
        fillMode: Image.Stretch
    }
    component Shade: Rectangle {
        color: "#78050615"
    }
    // Four inexpensive quads leave the captured pixels visible, including when
    // the Qt Quick backend has no hardware shader support.
    Shade {
        width: parent.width
        height: snip.boxTop
    }
    Shade {
        y: snip.boxBottom
        width: parent.width
        height: parent.height - y
    }
    Shade {
        y: snip.boxTop
        width: snip.boxLeft
        height: snip.boxBottom - y
    }
    Shade {
        x: snip.boxRight
        y: snip.boxTop
        width: parent.width - x
        height: snip.boxBottom - y
    }
    Rectangle {
        objectName: "snip-region"
        visible: snip.dragging || (snip.videoMode && snip.hasArea)
        x: Math.max(0, snip.boxLeft - 2)
        y: Math.max(0, snip.boxTop - 2)
        width: Math.min(snip.width, snip.boxRight + 2) - x
        height: Math.min(snip.height, snip.boxBottom + 2) - y
        color: "transparent"
        border.color: "#f7f4ff"
        border.width: 2
        Rectangle {
            anchors.fill: parent
            anchors.margins: -1
            color: "transparent"
            border.color: Theme.selection
        }
    }
    Rectangle {
        id: badge
        objectName: "snip-size"
        readonly property bool above: snip.boxTop >= height + 10
        readonly property bool below: snip.boxBottom <= snip.height - height - 10
        visible: snip.dragging && snip.hasArea && (above || below || snip.boxLeft >= width + 10 || snip.boxRight <= snip.width - width - 10)
        x: above || below ? Math.round(Math.max(4, Math.min(snip.width - width - 4, (snip.boxLeft + snip.boxRight - width) / 2))) : snip.boxLeft >= width + 10 ? snip.boxLeft - width - 8 : snip.boxRight + 8
        y: above ? snip.boxTop - height - 8 : below ? snip.boxBottom + 8 : Math.round((snip.boxTop + snip.boxBottom - height) / 2)
        width: dimension.implicitWidth + 24
        height: 30
        radius: 8
        color: Theme.glass
        GlassPane {}
        border.color: Theme.rim
        Text {
            id: dimension
            anchors.centerIn: parent
            text: snip.pw + " × " + snip.ph + " px"
            color: "#ffffff"
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: snip.canSelect ? Qt.CrossCursor : Qt.ArrowCursor
        preventStealing: true
        onPressed: mouse => {
            if (mouse.button === Qt.RightButton) {
                snip.cancel();
                return;
            }
            if (!snip.canSelect)
                return;
            snip.start = snip.position(mouse.x, mouse.y);
            snip.end = snip.start;
            snip.dragging = true;
        }
        onPositionChanged: mouse => {
            if (snip.dragging)
                snip.end = snip.position(mouse.x, mouse.y);
        }
        onReleased: mouse => {
            if (!snip.dragging || mouse.button !== Qt.LeftButton)
                return;
            snip.end = snip.position(mouse.x, mouse.y);
            snip.dragging = false;
            if (!snip.hasArea)
                snip.start = snip.end = Qt.point(0, 0);
            else if (!snip.videoMode)
                snip.commit();
        }
        onCanceled: {
            // Losing a pointer grab is not an explicit cancel. Discard the
            // unfinished selection, leaving the frozen desktop available.
            if (snip.dragging) {
                snip.dragging = false;
                snip.start = snip.end = Qt.point(0, 0);
            }
        }
    }

    component Tool: AbstractButton {
        id: tool
        required property string symbol
        property bool selected: false
        property bool recordingAction: false
        height: 39
        width: contents.implicitWidth + 24
        opacity: enabled ? 1 : .5
        hoverEnabled: true
        Accessible.selected: selected
        background: Rectangle {
            radius: Math.min(8, Theme.radius)
            color: tool.recordingAction && tool.enabled ? (tool.hovered ? "#cb352f" : "#b52620")
                     : tool.selected ? Theme.selection : tool.hovered || tool.down ? "#20ffffff" : "transparent"
            border.color: tool.visualFocus ? "#ffffff" : tool.selected || tool.recordingAction ? "#42ffffff" : "transparent"
        }
        contentItem: Item {
            Row {
                id: contents
                anchors.centerIn: parent
                spacing: 8
                Icon {
                    visible: !tool.recordingAction
                    anchors.verticalCenter: parent.verticalCenter
                    name: tool.symbol
                    size: 19
                    color: "#faf9ff"
                }
                Rectangle {
                    visible: tool.recordingAction
                    anchors.verticalCenter: parent.verticalCenter
                    width: 11
                    height: 11
                    radius: 6
                    color: "#faf9ff"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: text.length > 0
                    text: tool.text
                    color: "#faf9ff"
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
            }
        }
    }
    Rectangle {
        id: toolbar
        readonly property bool compact: snip.width < 380
        visible: !snip.dragging
        anchors.horizontalCenter: parent.horizontalCenter
        y: 18
        width: Math.max(tools.implicitWidth + 16, Math.min(snip.width - 16, 320))
        height: 55 + (snip.videoMode ? videoOptions.height : 0)
        radius: Math.min(14, Theme.radius + 4)
        color: Theme.glass
        GlassPane {}
        border.color: Theme.rim
        // Keep a disabled Start button or a click in the gaps from initiating
        // a new drag on the desktop.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
        }
        Row {
            id: tools
            anchors.horizontalCenter: parent.horizontalCenter
            y: 8
            spacing: 5
            Tool {
                objectName: "snip-photo"
                symbol: "camera"
                text: toolbar.compact ? "" : "Screenshot"
                selected: !snip.videoMode
                Accessible.name: "Screenshot (S)"
                Accessible.description: "Drag to copy a rectangle to the clipboard."
                onClicked: snip.chooseMode(false)
            }
            Tool {
                objectName: "snip-video"
                symbol: "video-camera"
                text: toolbar.compact ? "" : "Record"
                selected: snip.videoMode
                Accessible.name: "Record (R)"
                Accessible.description: "Choose a rectangle or the full screen before starting a silent recording."
                onClicked: snip.chooseMode(true)
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 1
                height: 24
                color: Theme.line
            }
            Tool {
                objectName: "snip-full"
                symbol: "monitor"
                text: snip.width < 480 ? "" : "Full screen"
                enabled: snip.canSelect
                selected: snip.videoMode && snip.pw === framePixels.width && snip.ph === framePixels.height
                Accessible.name: snip.videoMode ? "Select full screen (Ctrl+A)" : "Copy full screen (Ctrl+A)"
                onClicked: snip.fullScreen()
            }
            Tool {
                objectName: "snip-cancel"
                symbol: "x"
                Accessible.name: "Cancel capture (Esc)"
                onClicked: snip.cancel()
            }
        }
        Item {
            id: videoOptions
            y: 55
            width: parent.width
            height: Math.max(60, instructions.implicitHeight + 18)
            visible: snip.videoMode
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 24
                height: 1
                color: Theme.line
            }
            Column {
                id: instructions
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: parent.right
                anchors.rightMargin: recordButton.visible ? recordButton.width + 20 : 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text {
                    objectName: "snip-hint"
                    width: parent.width
                    text: !recorderAvailable ? "Recording unavailable"
                          : !snip.hasArea ? "Drag to select an area"
                          : snip.canStart ? snip.pw + " × " + snip.ph + " px" : "Select at least 2 × 2 pixels"
                    wrapMode: Text.WordWrap
                    color: Theme.text
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    text: recorderAvailable ? "No audio  ·  Win+Shift+S to stop" : "Install FFmpeg to record your screen."
                    wrapMode: Text.WordWrap
                    color: Theme.muted
                    font.pixelSize: 12
                }
            }
            Tool {
                id: recordButton
                objectName: "snip-start"
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: 8
                visible: recorderAvailable
                enabled: snip.canStart
                recordingAction: true
                symbol: ""
                text: "Start"
                Accessible.name: "Start recording (Enter)"
                Accessible.description: "No audio. Press Win+Shift+S to stop."
                onClicked: snip.commit()
            }
        }
    }
}
