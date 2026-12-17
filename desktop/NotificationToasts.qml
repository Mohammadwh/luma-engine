pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: stack
    readonly property int position: Theme.options.toastPosition ?? 0
    readonly property bool atTop: position === 0 ? (Theme.options.barTop ?? false) : position <= 2
    implicitWidth: Math.min(374, Screen.width - 32)
    implicitHeight: Math.max(1, cards.implicitHeight)
    clip: true
    Column {
        id: cards
        width: parent.width
        anchors.bottom: stack.atTop ? undefined : parent.bottom
        anchors.top: stack.atTop ? parent.top : undefined
        spacing: 8
        Repeater {
            model: stack.atTop ? notifications.popups : Array.from(notifications.popups).reverse()
            NotificationCard {
                toast: true
                width: cards.width
                height: implicitHeight
            }
        }
        add: Transition {
            enabled: Theme.animations
            NumberAnimation {
                property: "opacity"
                from: .1
                to: 1
                duration: Theme.ms(115)
            }
        }
    }
}
