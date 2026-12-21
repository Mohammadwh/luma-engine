import QtQuick

Canvas {
    id: mark
    property bool filled: false
    property color ink: filled ? Theme.tint : Theme.text
    implicitWidth: 18
    implicitHeight: 18
    onFilledChanged: requestPaint()
    onInkChanged: requestPaint()
    onPaint: {
        const p = getContext("2d")
        p.reset()
        p.scale(width / 20, height / 20)
        p.lineWidth = 1.55
        p.lineJoin = "round"
        p.strokeStyle = ink
        p.fillStyle = ink
        p.beginPath()
        p.moveTo(4, 17.5)
        p.lineTo(4, 4)
        p.quadraticCurveTo(4, 2, 6, 2)
        p.lineTo(14, 2)
        p.quadraticCurveTo(16, 2, 16, 4)
        p.lineTo(16, 17.5)
        p.lineTo(10, 13.4)
        p.closePath()
        if (filled) p.fill()
        p.stroke()
    }
}
