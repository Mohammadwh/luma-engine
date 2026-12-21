pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

Item {
    id: card
    required property bool preview
    required property color bright
    required property var provider
    readonly property int goal: provider?.water?.goal || 8
    readonly property int count: preview ? 3 : provider?.water?.count ?? 0
    readonly property int intervalMinutes: provider?.water?.interval || 0
    Timer {
        interval: 30000
        triggeredOnStart: true
        repeat: true
        running: !card.preview && !!card.provider
        onTriggered: card.provider.updateWater(0,true)
    }
    Column {
        x: 16; y: 13; width: parent.width-32; spacing: 9
        QuickLabel {
            text: card.count>=card.goal ? "GOAL REACHED" : "WATER BREAK"
            font.letterSpacing: 1.5
            font.pixelSize: 12
            color: card.bright
            height: 18
        }
        Row {
            spacing: 7
            QuickLabel {
                height: 35; width: card.width-140
                font.pixelSize: 19; font.weight: Font.DemiBold
                text: card.count+" / "+card.goal+" glasses"
            }
            QuickButton {
                text: "−"; hint: "Undo a glass"; enabled: !card.preview && card.count>0; framed: true
                onClicked: card.provider.updateWater(-1,false)
            }
            QuickButton {
                text: "+"; hint: "Log one glass"; enabled: !card.preview && card.count<99; primary: true
                onClicked: card.provider.updateWater(1,false)
            }
        }
        Rectangle {
            width: parent.width; color: Theme.line; radius: 4; height: 7
            Rectangle { height: parent.height; radius: 4; width: parent.width*Math.min(1,card.count/card.goal); color: card.bright }
        }
        QuickLabel {
            width: parent.width
            color: Theme.muted; font.pixelSize: 13
            text: card.intervalMinutes ? "Remind every "+card.intervalMinutes+" min" : "Reminders off  ·  Edit in Settings"
        }
    }
}
