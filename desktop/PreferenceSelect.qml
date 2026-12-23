pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

ComboBox {
    id: box
    implicitHeight: 34
    implicitWidth: 164
    leftPadding: 11
    rightPadding: 31
    hoverEnabled: true
    background: Rectangle {
        radius: 6
        color: box.hovered || box.down ? Theme.hover : Theme.light ? "#acffffff" : "#11ffffff"
        border.color: box.visualFocus || box.down ? Theme.tint : Theme.line
    }
    indicator: Icon {
        x: box.width - 25
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron-down"
        color: Theme.muted
        size: 15
    }
    contentItem: Text {
        font.family: Theme.fontFamily
        font.pixelSize: Theme.px(13)
        text: box.displayText
        color: Theme.text
        elide: Text.ElideRight
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
    }
    delegate: ItemDelegate {
        id: entry
        required property string modelData
        required property int index
        objectName: box.objectName + "-option-" + index
        width: ListView.view.width
        height: 35
        hoverEnabled: true
        highlighted: box.highlightedIndex === index
        background: Rectangle {
            radius: 5
            color: box.currentIndex === entry.index ? Theme.selection : entry.highlighted ? Theme.hover : "transparent"
        }
        contentItem: Text {
            text: entry.modelData
            textFormat: Text.PlainText
            color: box.currentIndex === entry.index ? Theme.text : Theme.panelText
            font.family: Theme.fontFamily
            font.pixelSize: Theme.px(13)
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }
    popup: Popup {
        onAboutToShow: list.forceLayout()
        y: box.height + 3
        width: box.width
        margins: 8
        padding: 5
        implicitHeight: Math.min(248, box.count * 35 + 10)
        background: Rectangle {
            color: Theme.panel
            radius: 9
            border.color: Theme.rim
        }
        contentItem: ListView {
            id: list
            clip: true
            // Avoid a dead first click while the menu is still creating rows.
            model: box.delegateModel
            interactive: count > 6
            highlightMoveDuration: 0
            currentIndex: box.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
        }
    }
}
