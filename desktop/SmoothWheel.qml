pragma ComponentBehavior: Bound
import QtQuick

// Drive a vertical Flickable on wheel detents, leaving trackpad gestures
// and other high-resolution deltas continuous. Manual mode also works with
// non-interactive views that dispatch wheel events through a MouseArea.
Item {
    parent: view
    anchors.fill: parent
    id: motion
    required property Flickable view
    property bool automatic: true
    property real step: 120
    property real extent: view.contentHeight
    readonly property bool moving: frame.running
    readonly property bool smooth: Theme.animations && (Theme.options.smoothScroll ?? true)
    readonly property int duration: Theme.ms(Theme.options.scrollDuration ?? 170)
    readonly property real minimum: view.originY - view.topMargin
    readonly property real maximum: Math.max(minimum, view.originY + extent + view.bottomMargin - view.height)
    property real destination: 0
    property real velocity: 0
    property real position: 0
    property real age: 0

    function stop() {
        frame.stop();
        velocity = 0;
    }
    function bounded(y) { return Math.max(minimum, Math.min(maximum, y)); }
    function scroll(wheel, immediate = false) {
        const angle = wheel.angleDelta.y;
        const pixels = wheel.pixelDelta.y;
        if ((!angle && !pixels) || maximum <= minimum) return false;
        // Some Wayland backends attach a small pixel delta to physical wheel
        // steps. Gestures with a scrolling phase carry real pixel distances.
        const precise = Math.abs(angle) < 120 || (pixels && wheel.phase !== Qt.NoScrollPhase);
        const delta = precise && pixels ? -pixels : -angle * step / 120;
        const y = view.contentY;
        if (view.flicking) view.cancelFlick();
        // Reversing the wheel must take effect now, even mid-fling.
        const animate = !immediate && !precise && smooth && duration > 0;
        const continuing = animate && moving && Math.abs(y - position) < 1 && (destination - y) * delta > 0;
        if (!continuing) stop();
        destination = bounded((continuing ? destination : y) + delta);
        if (!animate || destination === y) {
            stop();
            view.contentY = destination;
            return destination !== y;
        }
        position = y;
        age = 0;
        if (!moving) frame.start();
        return true;
    }
    WheelHandler {
        enabled: motion.automatic
        target: null
        acceptedModifiers: Qt.NoModifier
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        orientation: Qt.Vertical
        onWheel: event => event.accepted = motion.scroll(event)
    }
    FrameAnimation {
        id: frame
        onTriggered: {
            const v = motion.view;
            if (!v || !v.visible || v.dragging || v.flicking || Math.abs(v.contentY - motion.position) >= 1) {
                motion.stop();
                return;
            }
            // Closed-form critically damped spring. Keep momentum when
            // accumulating notches, independent of the monitor refresh rate.
            const dt = Math.max(.001, frameTime);
            motion.age += dt;
            const omega = 8 / Math.max(.001, motion.duration / 1000);
            const target = motion.bounded(motion.destination);
            const displacement = motion.position - target;
            const rate = motion.velocity + omega * displacement;
            const decay = Math.exp(-omega * dt);
            const next = target + (displacement + rate * dt) * decay;
            motion.velocity = (motion.velocity - rate * omega * dt) * decay;
            if (!motion.smooth || motion.age * 1000 >= motion.duration || Math.abs(next - target) <= .3) {
                motion.stop();
                v.contentY = target;
            } else {
                motion.position = motion.bounded(next);
                v.contentY = motion.position;
            }
        }
    }
}
