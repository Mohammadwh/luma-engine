pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Column {
    id: shelf
    required property string category
    required property string heading
    required property var entries
    property string selected: ""
    signal pick(var entry)
    readonly property bool motion: category === "motion"
    readonly property bool wallpaper: motion || category === "picture"
    readonly property bool cursor: category === "cursor"
    readonly property int cols: Math.max(1,Math.min(wallpaper?4:cursor?5:8,Math.floor((width+9)/(wallpaper?205:cursor?145:90))))
    readonly property int pageSize: cursor ? cols*2 : Math.max(1,entries.length)
    property int offset: 0
    spacing: 10
    Row {
        visible: !!shelf.heading || next.visible
        width: parent.width; height: 34; spacing: 6
        QuickLabel {
            width: parent.width-(next.visible?100:0); height: parent.height
            verticalAlignment: Text.AlignVCenter
            text: shelf.heading
            font.pixelSize: Theme.px(16); font.weight: Font.DemiBold
        }
        QuickButton {
            visible: next.visible
            text: "Previous themes"; glyph: "arrow-left"; framed: true
            enabled: shelf.offset>0
            onClicked: shelf.offset=Math.max(0,shelf.offset-shelf.pageSize)
        }
        QuickButton {
            id: next
            visible: shelf.entries.length>shelf.pageSize
            text: "More themes"; glyph: "arrow-right"; framed: true
            enabled: shelf.offset+shelf.pageSize<shelf.entries.length
            onClicked: shelf.offset+=shelf.pageSize
        }
    }
    Grid {
        width: parent.width
        columns: shelf.cols; spacing: 8
        Repeater {
            model: shelf.entries.slice(shelf.offset,shelf.offset+shelf.pageSize)
            delegate: AbstractButton {
                id: card
                required property var modelData
                objectName: "preset-"+shelf.category+"-"+modelData.key
                readonly property bool current: shelf.selected===String(modelData.key)
                width: Math.floor((shelf.width-8*(shelf.cols-1))/shelf.cols)
                height: shelf.wallpaper ? Math.round((width-10)*9/16)+41 : shelf.cursor?102:105
                activeFocusOnTab: true
                hoverEnabled: true
                text: modelData.name
                Accessible.name: text
                Accessible.selected: current
                ToolTip.visible: hovered && (shelf.cursor || caption.truncated)
                ToolTip.text: modelData.key || text
                ToolTip.delay: 450
                onClicked: shelf.pick(modelData)
                background: Rectangle {
                    radius: 11
                    color: card.current?Qt.alpha(Theme.accent,.27):card.hovered?Theme.hover:Qt.alpha(Theme.panel,.78)
                    border.width: card.current || card.visualFocus?2:1
                    border.color: card.visualFocus?Theme.text:card.current?Theme.tint:Theme.line
                }
                contentItem: Item {
                    Item {
                        anchors { top: parent.top; left: parent.left; right: parent.right; margins: 6 }
                        height: card.height-41
                        clip: true
                        Image {
                            anchors.fill: parent
                            anchors.margins: shelf.wallpaper?0:6
                            sourceSize.width: shelf.category === "picture" ? 640 : -1
                            source: card.modelData.icon
                            asynchronous: true
                            mipmap: true
                            fillMode: shelf.wallpaper?Image.PreserveAspectCrop:Image.PreserveAspectFit
                        }
                        Loader {
                            anchors.fill: parent
                            active: shelf.motion && card.hovered && card.visible && !card.current && Theme.animations
                            source: active ? "MotionSample.qml" : ""
                            onLoaded: item.clipUrl=card.modelData.key
                        }
                    }
                    QuickLabel {
                        id: caption
                        anchors { bottom: parent.bottom; left: parent.left; right:parent.right; margins: 6 }
                        height: 27
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        font.pixelSize: Theme.px(12)
                        font.weight: card.current?Font.Bold:Font.Medium
                        color: card.current?Theme.tint:Theme.text
                        wrapMode: shelf.cursor?Text.Wrap:Text.NoWrap
                        maximumLineCount: shelf.cursor?2:1
                        text: card.text
                    }
                    Rectangle {
                        visible: card.current
                        anchors { top:parent.top; right:parent.right; margins:7 }
                        width: 20; height:20; radius:10; color: Theme.tint
                        Icon { anchors.centerIn: parent; name:"check"; color:Theme.base; size:14 }
                    }
                }
            }
        }
    }
}
