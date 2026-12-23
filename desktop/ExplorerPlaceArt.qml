pragma ComponentBehavior: Bound
import QtQuick

// Small navigation artwork. Draw once at the display scale and reuse the
// texture when scrolling. Folder and application artwork still use the pack.
Canvas {
    id: art
    required property string symbol
    property color ink: Theme.muted
    property bool filled: true
    readonly property real scaleFactor: Math.max(1, Screen.devicePixelRatio)
    implicitWidth: 22
    implicitHeight: implicitWidth
    canvasSize: Qt.size(Math.round(width * scaleFactor), Math.round(height * scaleFactor))
    onCanvasSizeChanged: requestPaint()
    onSymbolChanged: requestPaint()
    onInkChanged: requestPaint()
    onFilledChanged: requestPaint()
    onAvailableChanged: if (available) requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const c = getContext("2d");
        c.reset();
        c.clearRect(0,0,canvasSize.width,canvasSize.height);
        c.scale(canvasSize.width / 24, canvasSize.height / 24);
        c.lineCap = "round";
        c.lineJoin = "round";
        function gradient(top, bottom, diagonal = false) {
            const g = c.createLinearGradient(2, 2, diagonal ? 22 : 2, 22);
            g.addColorStop(0, top);
            g.addColorStop(1, bottom);
            return g;
        }
        function box(x,y,w,h,r,fill) {
            c.beginPath();
            c.roundedRect(x,y,w,h,r,r);
            c.fillStyle = fill;
            c.fill();
        }
        function path(points, fill, line, stroke = 1.5) {
            c.beginPath();
            c.moveTo(points[0],points[1]);
            for (let i=2;i<points.length;i+=2) c.lineTo(points[i],points[i+1]);
            if (fill) { c.closePath(); c.fillStyle = fill; c.fill(); }
            if (line) { c.lineWidth = stroke; c.strokeStyle = line; c.stroke(); }
        }
        switch (art.symbol) {
        case "star":
            path([12,1,15.2,8.2,23,9.1,17.2,14.4,18.9,22,12,18.1,5.1,22,6.8,14.4,1,9.1,8.8,8.2],
                 gradient("#ffde41","#efa617"),"#edb925",.65);
            break;
        case "pin":
            path([13,1.8,22.2,11,19.5,11.8,14,16.9,13.7,21.7,2.3,10.3,7.1,10,12.2,4.5],
                 art.filled ? art.ink : null,art.ink,1.5);
            path([8,16,2,22],null,art.ink,2.2);
            break;
        case "monitor":
            box(9.8,17,4.4,4,0,gradient("#c9d6df","#77838e"));
            box(5.5,20.5,13,1.6,.8,"#94a2af");
            box(1,3,22,15.7,1.6,"#3e4c54");
            box(2.2,4.2,19.6,13.1,.65,gradient("#6ce4f8","#0785ac",true));
            break;
        case "grid":
            box(.7,3.8,22.6,16.4,1.5,gradient("#50e2ef","#007ab7",true));
            box(.7,18.2,22.6,2,1,"#1d7bac");
            for (let y=6;y<15;y+=3.5) box(2.4,y,2,2,.4,"#e2ffff");
            break;
        case "download":
            path([12,2,12,17],null,gradient("#46c5b0","#00836e"),2.25);
            path([5.8,11.1,12,17.5,18.2,11.1],null,"#099784",2.25);
            box(3.2,20,17.6,2.1,1,"#088974");
            break;
        case "file":
            box(3.5,1.3,17,21.4,1.7,gradient("#b9cddd","#748d9f",true));
            box(6.7,5.7,6,3,.4,"#f7ffff");
            box(14,5.7,3.5,1,.3,"#f7ffff");
            box(14,7.7,3.5,1,.3,"#f7ffff");
            for(let i=0;i<4;i++) box(6.7,10.6+2.55*i,i===3?7.6:10.7,1.1,.4,"#f7ffff");
            break;
        case "image":
            box(1.6,2.3,20.8,19.4,1.8,gradient("#1bb5d3","#0059b1",true));
            c.beginPath();
            c.arc(16.6,7.2,2.25,0,2*Math.PI);
            c.fillStyle = "#fff6b8"; c.fill();
            path([3.2,18.6,9,10.3,15.2,20,3.2,20],"#d4f4fa");
            path([9.8,20,16.7,12.3,20.8,17.3,20.8,20],gradient("#c3f6e1","#58c9ae"));
            break;
        }
    }
}
