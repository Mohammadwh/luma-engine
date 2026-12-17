pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Rectangle {
    id: calendar
    color: Theme.glass
    GlassPane {}
    border.color: Theme.rim
    radius: Theme.radius
    property date today: new Date()
    property date month: new Date(today.getFullYear(), today.getMonth(), 1)
    property date selected: today
    readonly property int first: (month.getDay() + 6) % 7
    readonly property real cell: (width - 28) / 7
    readonly property real step: Math.max(1, (height - 116) / 6)
    readonly property bool contextOpen: menu.visible
    AppMenu {
        id: menu
    }
    function goToday() {
        today = new Date();
        selected = today;
        month = new Date(today.getFullYear(), today.getMonth(), 1);
    }
    function dateMenu(target, x, y, date) {
        selected = date;
        menu.showAt(target, x, y, [
            ["copy", "Copy date", () => appActions.copyText(Qt.formatDate(date, "yyyy-MM-dd"))],
            ["clipboard", "Copy long date", () => appActions.copyText(Qt.formatDate(date, "dddd, d MMMM yyyy"))],
            ["clock", "Go to today", () => goToday()]
        ]);
    }
    function moveMonth(delta) {
        month = new Date(month.getFullYear(), month.getMonth() + delta, 1);
    }
    function equal(a, b) {
        return a.toDateString() === b.toDateString();
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                calendar.dateMenu(calendar, mouse.x, mouse.y, calendar.selected);
        }
    }
    component Caption: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(14)
        color: Theme.text
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    Caption {
        x: 22
        y: 12
        width: parent.width - 120
        height: 36
        font.weight: Font.DemiBold
        font.pixelSize: Theme.px(17)
        text: Qt.formatDate(calendar.month, "MMMM yyyy")
    }
    Row {
        x: parent.width - 88
        y: 12
        spacing: 2
        Repeater {
            model: 2
            AbstractButton {
                id: ctrl
                required property int index
                text: index ? "Next month" : "Previous month"
                width: 36
                height: 36
                hoverEnabled: true
                onClicked: calendar.moveMonth(index ? 1 : -1)
                background: Rectangle {
                    radius: 7
                    color: ctrl.hovered ? Theme.hover : "transparent"
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        size: 16
                        name: ctrl.index ? "chevron-right" : "chevron-left"
                    }
                }
            }
        }
    }
    Grid {
        x: 14
        y: 54
        columns: 7
        Repeater {
            model: ["Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"]
            Caption {
                required property string modelData
                width: calendar.cell
                height: 24
                font.pixelSize: Theme.px(12)
                color: Theme.muted
                text: modelData
                horizontalAlignment: Text.AlignHCenter
            }
        }
        Repeater {
            model: 42
            AbstractButton {
                id: day
                required property int index
                readonly property date date: new Date(calendar.month.getFullYear(), calendar.month.getMonth(), 1 + index - calendar.first)
                width: calendar.cell
                height: calendar.step
                hoverEnabled: true
                text: Qt.formatDate(date, "ddd, d MMM yyyy")
                objectName: "calendar-day-" + index
                onClicked: calendar.selected = date
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: mouse => calendar.dateMenu(day, mouse.x, mouse.y, day.date)
                }
                background: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.max(1, Math.min(parent.width, parent.height) - 4)
                        height: width
                        radius: width / 2
                        color: calendar.equal(day.date, calendar.today) ? Theme.accent : day.hovered ? Theme.hover : "transparent"
                        border.color: calendar.equal(day.date, calendar.selected) ? Theme.tint : "transparent"
                    }
                }
                contentItem: Caption {
                    horizontalAlignment: Text.AlignHCenter
                    text: day.date.getDate()
                    opacity: day.date.getMonth() === calendar.month.getMonth() ? 1 : .42
                }
            }
        }
    }
    Caption {
        x: 20
        y: parent.height - 29
        height: 22
        width: parent.width - 112
        text: Qt.formatDate(calendar.selected, "ddd, d MMM yyyy")
        color: Theme.muted
        font.pixelSize: Theme.px(13)
    }
    AbstractButton {
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: parent.height - 32
        height: 26
        width: 65
        text: "Today"
        contentItem: Caption {
            text: "Today"
            font.pixelSize: Theme.px(13)
            color: Theme.tint
            horizontalAlignment: Text.AlignHCenter
        }
        background: Rectangle {
            color: Theme.hover
            radius: 6
        }
        onClicked: calendar.goToday()
    }
}
