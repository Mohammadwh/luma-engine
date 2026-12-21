pragma ComponentBehavior: Bound
import QtQuick

// Eclipse's line icons use a common 24-unit drawing grid. Canvas stores
// its texture between paints so idle controls require no animation timer.
Canvas {
    id: icon
    property string name: ""
    property real size: 18
    property color color: Theme.text
    property real stroke: 1.65
    implicitWidth: size
    implicitHeight: size
    antialiasing: true
    onAvailableChanged: if (available) requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onNameChanged: requestPaint()
    onColorChanged: requestPaint()
    onStrokeChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        const p = getContext("2d");
        p.reset();
        p.clearRect(0, 0, width, height);
        if (width <= 0 || height <= 0 || name.length === 0)
            return;
        p.scale(width / 24, height / 24);
        p.lineCap = "round";
        p.lineJoin = "round";
        p.lineWidth = stroke;
        p.strokeStyle = color;
        p.fillStyle = color;

        function path(points, closed) {
            p.moveTo(points[0], points[1]);
            for (let i = 2; i < points.length; i += 2)
                p.lineTo(points[i], points[i + 1]);
            if (closed)
                p.closePath();
        }
        function ring(x, y, r, start, end) {
            const a = start === undefined ? 0 : start;
            const b = end === undefined ? 2 * Math.PI : end;
            p.moveTo(x + r * Math.cos(a), y + r * Math.sin(a));
            p.arc(x, y, r, a, b, false);
        }
        function box(x, y, w, h, r) {
            p.moveTo(x + r, y);
            p.lineTo(x + w - r, y);
            p.quadraticCurveTo(x + w, y, x + w, y + r);
            p.lineTo(x + w, y + h - r);
            p.quadraticCurveTo(x + w, y + h, x + w - r, y + h);
            p.lineTo(x + r, y + h);
            p.quadraticCurveTo(x, y + h, x, y + h - r);
            p.lineTo(x, y + r);
            p.quadraticCurveTo(x, y, x + r, y);
        }
        function arrow(angle) {
            p.save();
            p.translate(12, 12);
            p.rotate(angle);
            path([-9, 0, 9, 0]);
            path([2, -7, 9, 0, 2, 7]);
            p.restore();
        }
        p.beginPath();
        switch (name) {
        case "music":
            ring(5.5, 18, 3); ring(17.5, 15, 3);
            path([8.5,18,8.5,6,20.5,3,20.5,15]);
            path([8.5,10,20.5,7]);
            break;
        case "archive":
            box(3, 5, 18, 16, 2);
            path([4, 9, 20, 9]);
            path([10, 5, 10, 2, 5, 2, 5, 5]);
            path([11, 11, 13, 11]); path([11, 14, 13, 14]);
            box(10.5, 16.5, 3, 2.5, .6);
            break;
        case "extract":
            path([3, 12, 3, 20, 21, 20, 21, 12, 17, 12]);
            path([3, 12, 7, 12]);
            path([12, 3, 12, 15]);
            path([8, 11, 12, 15, 16, 11]);
            break;
        case "link":
            path([7, 14, 7, 20, 3, 20, 3, 4, 19, 4, 19, 8]);
            path([10, 20, 10, 18, 12, 15, 16, 13, 21, 13]);
            path([17, 9, 21, 13, 17, 17]);
            break;
        case "font":
            path([4, 20, 11, 4, 13, 4, 20, 20]);
            path([7, 14, 17, 14]);
            break;
        case "x":
            path([5, 5, 19, 19]);
            path([19, 5, 5, 19]);
            break;
        case "minus":
            path([5, 12, 19, 12]);
            break;
        case "square":
            box(4.5, 4.5, 15, 15, 1);
            break;
        case "restore":
            box(4, 8, 12, 12, 1.3);
            path([8, 6, 8, 4, 20, 4, 20, 16, 18, 16]);
            break;
        case "plus-circle":
            ring(12, 12, 9.8);
            path([7, 12, 17, 12]);
            path([12, 7, 12, 17]);
            break;
        case "plus":
            path([4, 12, 20, 12]);
            path([12, 4, 12, 20]);
            break;
        case "arrow-left":
            arrow(Math.PI);
            break;
        case "arrow-right":
            arrow(0);
            break;
        case "arrow-up":
            arrow(-Math.PI / 2);
            break;
        case "arrow-down":
            arrow(Math.PI / 2);
            break;
        case "arrow-down-up":
            path([3, 16, 7, 20, 11, 16]);
            path([7, 20, 7, 4]);
            path([13, 8, 17, 4, 21, 8]);
            path([17, 4, 17, 20]);
            break;
        case "chevron-up":
            path([6, 15, 12, 9, 18, 15]);
            break;
        case "chevron-down":
            path([6, 9, 12, 15, 18, 9]);
            break;
        case "chevron-right":
            path([9, 6, 15, 12, 9, 18]);
            break;
        case "chevron-left":
            path([15, 6, 9, 12, 15, 18]);
            break;
        case "home":
            path([3, 10, 12, 2.8, 21, 10, 21, 21, 14.5, 21, 14.5, 15, 9.5, 15, 9.5, 21, 3, 21], true);
            break;
        case "search":
            ring(10, 10, 7.5);
            path([15.5, 15.5, 21.5, 21.5]);
            break;
        case "copy":
            box(7, 7, 14, 14, 2.5);
            p.moveTo(4.5, 17);
            p.quadraticCurveTo(2.5, 17, 2.5, 15);
            p.lineTo(2.5, 5);
            p.quadraticCurveTo(2.5, 2.5, 5, 2.5);
            p.lineTo(15, 2.5);
            p.quadraticCurveTo(17, 2.5, 17, 4.5);
            break;
        case "scissors":
            ring(5.5, 6, 3.2);
            ring(5.5, 18, 3.2);
            path([8, 8, 20.5, 20.5]);
            path([8, 16, 20.5, 3.5]);
            break;
        case "clipboard":
            box(8.5, 2, 7, 5, 1.5);
            path([8.5, 4.5, 4.5, 4.5, 4.5, 21, 19.5, 21, 19.5, 4.5, 15.5, 4.5]);
            path([8.5, 11, 15.5, 11]);
            path([8.5, 15, 13, 15]);
            break;
        case "rename":
            path([9, 2.5, 12, 4, 15, 2.5]);
            path([9, 21.5, 12, 20, 15, 21.5]);
            path([12, 4, 12, 20]);
            path([9, 7, 2.5, 7, 2.5, 17, 9, 17]);
            path([15, 7, 21.5, 7, 21.5, 17, 15, 17]);
            break;
        case "trash":
            path([3, 5.5, 21, 5.5]);
            path([8.5, 5.5, 9, 2.5, 15, 2.5, 15.5, 5.5]);
            path([5, 5.5, 6, 21, 18, 21, 19, 5.5]);
            path([10, 9, 10, 17]);
            path([14, 9, 14, 17]);
            break;
        case "grid":
            for (let i = 0; i < 4; ++i)
                box(3 + (i % 2) * 10.5, 3 + Math.floor(i / 2) * 10.5, 7.5, 7.5, 1.6);
            break;
        case "list":
            for (let i = 5; i <= 19; i += 7) {
                path([3, i, 4, i]);
                path([8, i, 21, i]);
            }
            break;
        case "ellipsis":
            for (let i = 5; i <= 19; i += 7)
                ring(i, 12, 1.45);
            p.fill();
            return;
        case "clock":
            ring(12, 12, 10);
            path([12, 5.5, 12, 12, 16.5, 14.5]);
            break;
        case "folder":
            path([2, 19, 2, 5, 9, 5, 12, 8, 22, 8, 22, 19], true);
            path([2, 10, 22, 10]);
            break;
        case "file":
            path([5, 2, 14, 2, 20, 8, 20, 22, 5, 22], true);
            path([14, 2, 14, 8, 20, 8]);
            break;
        case "download":
            path([12, 2, 12, 16]);
            path([6, 10, 12, 16, 18, 10]);
            path([3, 16, 3, 21, 21, 21, 21, 16]);
            break;
        case "image":
            box(2.5, 3.5, 19, 17, 2);
            ring(7.5, 8.5, 1.9);
            path([4, 20, 15, 10, 21, 16]);
            break;
        case "camera":
            box(2, 6.5, 20, 13.5, 2.5);
            path([7, 6.5, 9, 3.5, 15, 3.5, 17, 6.5]);
            ring(12, 13.25, 3.8);
            break;
        case "video-camera":
            box(2, 5, 13.5, 14, 2.5);
            path([15.5, 10, 22, 6, 22, 18, 15.5, 14]);
            break;
        case "hard-drive":
            box(2, 13.5, 20, 6.5, 2);
            path([2.3, 14.4, 6, 5, 18, 5, 21.7, 14.4]);
            path([17.4, 17, 18, 17]);
            break;
        case "terminal":
            path([4, 6, 10, 12, 4, 18]);
            path([12, 18, 20, 18]);
            break;
        case "refresh-cw":
            ring(12, 12, 8.5, 0.05, 2.65);
            ring(12, 12, 8.5, Math.PI + 0.05, 5.79);
            path([14, 8, 20, 8, 20, 2]);
            path([4, 22, 4, 16, 10, 16]);
            break;
        case "ethernet":
            // The lower-right corner opens around the stepped RJ45 socket.
            path([9.6, 16.2, 4.2, 16.2]);
            p.quadraticCurveTo(1.8, 16.2, 1.8, 13.8);
            p.lineTo(1.8, 5.4);
            p.quadraticCurveTo(1.8, 3, 4.2, 3);
            p.lineTo(17.4, 3);
            p.quadraticCurveTo(19.8, 3, 19.8, 5.4);
            p.lineTo(19.8, 7.2);
            path([7.2, 16.2, 7.2, 21]); path([4.2, 21, 9.6, 21]);
            path([12.6, 13.8, 15, 13.8, 15, 10.8, 19.8, 10.8,
                  19.8, 13.8, 22.2, 13.8, 22.2, 21, 12.6, 21], true);
            break;
        case "globe":
            ring(12,12,9.5);
            p.moveTo(12,2.5); p.bezierCurveTo(6,5,6,19,12,21.5);
            p.bezierCurveTo(18,19,18,5,12,2.5);
            path([3,9,21,9]); path([3,15,21,15]);
            break;
        case "edit":
            path([3,21,4.5,15,17,2.5,21.5,7,9,19.5], true);
            path([14.5,5,19,9.5]);
            break;
        case "gamepad":
            p.moveTo(8, 5.5); p.lineTo(16, 5.5);
            p.bezierCurveTo(20, 5.5, 21, 9, 22, 16);
            p.bezierCurveTo(22.5, 20, 19.5, 21, 17.5, 18.5);
            path([17.5, 18.5, 15, 15.5, 9, 15.5, 6.5, 18.5]);
            p.bezierCurveTo(4.5, 21, 1.5, 20, 2, 16);
            p.bezierCurveTo(3, 9, 4, 5.5, 8, 5.5);
            path([6,10.5,10,10.5]); path([8,8.5,8,12.5]);
            ring(15,11.5,0.6); ring(17.5,9,0.6);
            break;
        case "saver":
            p.moveTo(20.5, 2.8);
            p.bezierCurveTo(20, 6, 3, 4, 3, 14);
            p.bezierCurveTo(3, 25, 24, 22, 20.5, 2.8);
            p.moveTo(2,22); p.quadraticCurveTo(4,16,15,11);
            break;
        case "access":
            ring(12, 4.2, 2.3);
            path([3,8,12,9.5,21,8]); path([12,9.5,12,14]);
            path([7,22,12,14,17,22]);
            break;
        case "mic":
        case "mic-off":
            box(8.5,2,7,13,3.5); ring(12,11.5,7,0,Math.PI);
            path([12,19,12,22]); if (name === "mic-off") path([3,3,21,21]);
            break;
        case "headphones":
            ring(12,12,9,Math.PI,Math.PI*2);
            box(3,12,4.5,8,1.5); box(16.5,12,4.5,8,1.5);
            break;
        case "keyboard":
            box(1.5,5,21,14,2);
            for (let i = 5; i <= 19; i+=3.5) { path([i,9,i+.2,9]);path([i,12,i+.2,12]); }
            path([8,15.5,16,15.5]);
            break;
        case "mouse":
            box(5.5,2,13,20,6.5);path([12,6,12,10]);
            break;
        case "speaker":
            box(5,2,14,20,2); ring(12,14.5,4);ring(12,6.5,1);
            break;
        case "mixer":
            path([3,5,6,5]); ring(8,5,2); path([10,5,21,5]);
            path([3,12,14,12]); ring(16,12,2); path([18,12,21,12]);
            path([3,19,8,19]); ring(10,19,2); path([12,19,21,19]);
            break;
        case "wifi-low":
        case "wifi-mid":
        case "wifi":
        case "wifi-off":
            for (let r = 5; r <= (name === "wifi-low" ? 5 : name === "wifi-mid" ? 11 : 17); r += 6)
                ring(12, 21, r, -2.23, -0.91);
            ring(12, 21, 0.65);
            if (name === "wifi-off")
                path([3, 3, 21, 21]);
            break;
        case "bluetooth":
            path([5, 6, 18, 16.6, 11, 22, 11, 2, 18, 7.4, 5, 18]);
            break;
        case "monitor":
            box(2, 3.5, 20, 14, 2);
            path([12, 17.5, 12, 21]);
            path([7, 21, 17, 21]);
            break;
        case "volume-0":
        case "volume-1":
        case "volume-2":
        case "volume-3":
        case "volume-x":
            // Keep the cone fixed when the volume crosses a wave threshold.
            path([3, 8.4, 5.4, 8.4, 10.2, 4.2, 10.2, 19.8, 5.4, 15.6, 3, 15.6]);
            p.quadraticCurveTo(1.8, 15.6, 1.8, 14.4);
            p.lineTo(1.8, 9.6);
            p.quadraticCurveTo(1.8, 8.4, 3, 8.4);
            p.closePath();
            if (name === "volume-x") {
                path([15, 9, 21, 15]);
                path([15, 15, 21, 9]);
            } else {
                const waves = Number(name.slice(-1));
                for (let i = 0; i < waves; ++i)
                    ring(10.2, 12, 4.2 + i * 3.9, -0.68, 0.68);
            }
            break;
        case "bell":
            p.moveTo(4, 18);
            p.bezierCurveTo(7, 13, 3, 3.5, 12, 3.5);
            p.bezierCurveTo(21, 3.5, 17, 13, 20, 18);
            p.closePath();
            path([12, 2, 12, 3.5]);
            path([10.5, 21, 13.5, 21]);
            break;
        case "user":
            ring(12, 7, 4.6);
            p.moveTo(4, 21);
            p.bezierCurveTo(4, 12, 20, 12, 20, 21);
            break;
        case "lock":
            box(4.5, 10, 15, 11.5, 2.5);
            p.moveTo(7.5, 10);
            p.lineTo(7.5, 7);
            p.arc(12, 7, 4.5, Math.PI, 2 * Math.PI, false);
            p.lineTo(16.5, 10);
            path([12, 15, 12, 17]);
            break;
        case "moon":
            p.moveTo(10.5, 2.5);
            p.bezierCurveTo(-2, 5, 0, 22, 13, 21.5);
            p.quadraticCurveTo(20, 21, 21.5, 14);
            p.bezierCurveTo(14, 17, 7, 10, 10.5, 2.5);
            break;
        case "airplane":
            path([9.5, 9, 10.5, 3, 12, 1.5, 13.5, 3, 14.5, 9, 22, 13, 22, 15, 14.5, 13.5, 14, 18, 17, 20, 17, 22, 12, 21, 7, 22, 7, 20, 10, 18, 9.5, 13.5, 2, 15, 2, 13], true);
            break;
        case "check":
            path([4, 12, 9, 17, 20, 6]);
            break;
        case "sun":
            ring(12, 12, 5.2);
            for (let i = 0; i < 8; ++i) {
                const a = Math.PI * i / 4;
                path([12 + 8 * Math.cos(a), 12 + 8 * Math.sin(a), 12 + 11 * Math.cos(a), 12 + 11 * Math.sin(a)]);
            }
            break;
        case "settings":
            for (let i = 0; i < 32; ++i) {
                const a = i * Math.PI / 16 + Math.PI / 32;
                const r = i % 4 < 2 ? 10.5 : 8.4;
                const x = 12 + r * Math.cos(a);
                const y = 12 + r * Math.sin(a);
                if (i === 0)
                    p.moveTo(x, y);
                else
                    p.lineTo(x, y);
            }
            p.closePath();
            ring(12, 12, 3.2);
            break;
        case "battery":
            box(1.5, 6.5, 19, 11, 2);
            path([22.5, 10, 22.5, 14]);
            break;
        case "power":
            ring(12, 12.5, 9, -0.94, 4.08);
            path([12, 2, 12, 11]);
            break;
        case "logout":
            path([10, 3, 3, 3, 3, 21, 10, 21]);
            path([8, 12, 21, 12]);
            path([16, 7, 21, 12, 16, 17]);
            break;
        case "restart":
            ring(12, 12.5, 8.5, -2.29, 2.96);
            path([6, 1.5, 6, 6.2, 11, 6.2]);
            break;
        default:
            ring(12, 12, 8);
            path([9, 12, 15, 12]);
        }
        p.stroke();
    }
}
