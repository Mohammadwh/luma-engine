pragma ComponentBehavior: Bound
import QtQuick

// Each visible folder owns a cancellable subscription. Leave the normal pack
// icon in place until the first usable preview arrives.
Item {
    id: cover
    objectName: "folderArtwork"
    required property int entryIndex
    required property bool textEnabled
    property int token: 0
    property bool initialized: false
    property var sample: ({})
    readonly property bool populated: !!sample.name && (!sample.image || picture.status === Image.Ready)

    function cancel() {
        if (token && filesModel) filesModel.cancelFolderPreview(token)
        token = 0
    }
    function reload() {
        if (!initialized) return
        cancel()
        sample = ({})
        if (filesModel && entryIndex >= 0)
            token = filesModel.folderPreview(entryIndex, textEnabled)
    }
    onEntryIndexChanged: reload()
    onTextEnabledChanged: reload()
    Component.onCompleted: {
        initialized = true
        reload()
    }
    Component.onDestruction: cancel()
    Connections {
        target: filesModel
        function onFolderPreviewReady(token, sample) {
            if (token === cover.token) cover.sample = sample
        }
    }

    component Pocket: Canvas {
        required property bool front
        anchors.fill: parent
        readonly property real ratio: Math.max(1, Screen.devicePixelRatio)
        canvasSize: Qt.size(Math.round(width * ratio), Math.round(height * ratio))
        onCanvasSizeChanged: requestPaint()
        onAvailableChanged: if (available) requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.clearRect(0, 0, canvasSize.width, canvasSize.height)
            c.scale(canvasSize.width / 160, canvasSize.height / 128)
            c.beginPath()
            let g
            if (front) {
                c.moveTo(2, 87)
                c.quadraticCurveTo(2, 77, 12, 77)
                c.lineTo(53, 77)
                c.bezierCurveTo(65, 77, 62, 68, 75, 68)
                c.lineTo(149, 68)
                c.quadraticCurveTo(159, 68, 159, 79)
                g = c.createLinearGradient(64, 69, 72, 126)
                g.addColorStop(0, "#ffe9a1")
                g.addColorStop(.28, "#ffda69")
                g.addColorStop(1, "#ffc432")
            } else {
                c.moveTo(2, 15)
                c.quadraticCurveTo(2, 3, 13, 3)
                c.lineTo(43, 3)
                c.bezierCurveTo(56, 3, 55, 20, 67, 20)
                c.lineTo(148, 20)
                c.quadraticCurveTo(159, 20, 159, 31)
                g = c.createLinearGradient(8, 2, 132, 103)
                g.addColorStop(0, "#ffca2b")
                g.addColorStop(1, "#dd9003")
            }
            c.lineTo(159, 116)
            c.quadraticCurveTo(159, 125, 149, 125)
            c.lineTo(12, 125)
            c.quadraticCurveTo(2, 125, 2, 116)
            c.closePath()
            c.fillStyle = g
            c.fill()
            c.lineWidth = .85
            c.strokeStyle = front ? "#63c88410" : "#7bc28700"
            c.stroke()
        }
    }
    Item {
        visible: cover.populated
        anchors.centerIn: parent
        width: parent.width * .97
        height: width * .8
        Pocket { front: false }
        Rectangle {
            id: insert
            x: parent.width * .042
            width: parent.width * .922
            y: parent.height * .204
            height: parent.height * .644
            color: "#fffefd"
            radius: width * .032
            clip: true
            Image {
                id: picture
                anchors.fill: parent
                source: cover.sample.image || ""
                asynchronous: true
                cache: false
                fillMode: Image.PreserveAspectCrop
            }
            Column {
                visible: !cover.sample.image
                x: insert.width * .07
                y: insert.width * .04
                width: insert.width - x * 2
                spacing: insert.width * .025
                Text {
                    width: parent.width
                    color: "#23568c"
                    font.pixelSize: Math.max(6, insert.width * .087)
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                    text: cover.sample.extension || ""
                }
                Text {
                    width: parent.width
                    color: "#344158"
                    font.pixelSize: Math.max(5, insert.width * .067)
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 3
                    text: cover.sample.text || cover.sample.name || ""
                }
            }
        }
        Pocket { front: true }
    }
}
