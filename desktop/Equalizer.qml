pragma ComponentBehavior: Bound
import QtQuick

Canvas {
    id: graph
    required property string mode
    required property color ink
    required property var levels
    required property bool sample
    onLevelsChanged: requestPaint()
    onModeChanged: requestPaint()
    onInkChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const c = getContext("2d")
        c.reset()
        c.clearRect(0,0,width,height)
        const w = width-24, h = height-24, n = mode === "line" ? 64 : 32, dx = w/n
        c.translate(12,12)
        const grad = c.createLinearGradient(0,0,w,h)
        grad.addColorStop(0,Qt.lighter(ink,1.22))
        grad.addColorStop(.55,ink)
        grad.addColorStop(1,Qt.darker(ink,1.35))
        c.strokeStyle = grad
        c.fillStyle = grad
        c.lineCap = "round"
        c.lineJoin = "round"
        function value(i) {
            if (mode==="line") {
                const v = sample ? Math.sin(i*.65)*Math.cos(i*.19) : (levels[i] || 0)
                return v*Math.sin(Math.PI*i/(n-1))
            }
            if (sample) return .1+.76*Math.abs(Math.sin(i*.32)*Math.cos(.13*i+.4))
            return Math.max(.015,Math.min(1,(levels[i] || 0)/100))
        }
        function line(x,y,a,b,size) {
            c.beginPath(); c.lineWidth=size; c.moveTo(x,y); c.lineTo(a,b); c.stroke()
        }
        if (["radial","orb","spiral","aura"].includes(mode)) {
            const r = Math.min(w,h)*.47
            c.translate(w/2,h/2)
            for (let j=0;j<(mode==="aura"?5:1);j++) {
                c.beginPath()
                for (let i=0;i<=128;i++) {
                    const t = i/128, a = t*Math.PI*(mode==="spiral"?6:2)
                    const v = value(Math.round(31*Math.abs(2*t-1)))
                    const dist = r*(mode==="spiral" ? .08+.71*t+.19*v : .49+j*.044+v*(.44-j*.04))
                    const x=Math.cos(a), y=Math.sin(a)
                    if (mode==="radial") {
                        if (i%2===0) line(r*.42*x,r*.42*y,dist*x,dist*y,4)
                    } else if (i===0) c.moveTo(dist*x,dist*y)
                    else c.lineTo(dist*x,dist*y)
                }
                if (mode!=="radial") {
                    c.lineWidth=3; c.globalAlpha=1-j*.18; c.stroke()
                    if (mode==="orb") { c.globalAlpha=.18; c.fill() }
                }
            }
            return
        }
        if (["wave","line","ribbon"].includes(mode)) {
            function y(i) { return h*(.5-value(i)*(mode==="line" ? .44 : .45*Math.sin(i*.64))) }
            c.beginPath(); c.moveTo(0,h/2)
            for (let i=0;i<n-1;i++)
                c.quadraticCurveTo((i+.5)*dx,y(i),(i+1)*dx,(y(i)+y(i+1))/2)
            c.lineTo(w,h/2)
            c.lineWidth=9; c.globalAlpha=.18; c.stroke()
            c.lineWidth=3; c.globalAlpha=1; c.stroke()
            if (mode==="ribbon") {
                for (let i=n-1;i>=0;i--) c.lineTo((i+.5)*dx,h-y(i))
                c.closePath(); c.globalAlpha=.4; c.fill()
            }
            return
        }
        for (let i=0;i<n;i++) {
            const x=(i+.5)*dx, a=value(i)*h
            if (mode==="dots" || mode==="segments") {
                for (let j=0;j<Math.ceil(value(i)*10);j++) {
                    const y=h-(j+.5)*h/10
                    if (mode==="dots") { c.beginPath(); c.arc(x,y,3.8,0,Math.PI*2); c.fill() }
                    else c.fillRect(x-dx*.39,y-3,dx*.78,6)
                }
            } else if (mode==="frame") {
                line(x,0,x,a*.25,5); line(x,h,x,h-a*.25,5)
                if (i%3===0) {
                    const y=h*i/n
                    line(0,y,a*.25,y,5); line(w,y,w-a*.25,y,5)
                }
            } else if (mode==="split") line(x,(h-a)/2,x,(h+a)/2,dx*.57)
            else if (mode==="curtain") line(x,0,x,a,dx*.6)
            else line(x,h,x,h-a,dx*.62)
        }
    }
}
