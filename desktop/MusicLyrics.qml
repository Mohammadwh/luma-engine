pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

WidgetPanel {
    id: lyrics
    title: "Luma · Lyrics"
    iconName: "music"
    property string fetched: ""
    readonly property string track: (provider?.title || "") + "   ·   " + (provider?.artist || "")
    readonly property string sourceText: fetched || provider?.embeddedLyrics || ""
    property int lineIndex: -1
    property double positionAt: Date.now()
    property double sampledPosition: provider?.positionMs || 0
    readonly property var lines: {
        const result=[]
        for (const text of sourceText.split("\n")) {
            const re=/\[(\d+):(\d{2})(?:\.(\d{1,3}))?\]/g
            let match, synced=false
            while ((match=re.exec(text)) !== null) {
                const time=Number(match[1])*60000+Number(match[2])*1000+Number((match[3]||"").padEnd(3,"0"))
                result.push({time:time,text:text.replace(/\[[\d:.]+\]/g,"").trim()})
                synced=true
            }
            if (!synced && text.trim()) result.push({time:-1,text:text})
        }
        return result.sort((a,b) => a.time-b.time)
    }
    function sync() {
        const ms=sampledPosition + (provider?.playing ? Math.max(0,Date.now()-positionAt) : 0)
        let current=-1
        for (let i=0; i<lines.length; ++i) {
            if (lines[i].time>ms) break
            if (lines[i].time>=0) current=i
        }
        if (current===lineIndex) return
        lineIndex=current
        if (current>=0) words.positionViewAtIndex(current,ListView.Center)
    }
    function resample() {
        sampledPosition=provider?.positionMs || 0
        positionAt=Date.now()
        sync()
    }
    onTrackChanged: { cancel(); fetched=""; warning=""; resample() }
    onLinesChanged: Qt.callLater(sync)
    Timer {
        interval: 250; repeat: true
        running: lyrics.visible && !!lyrics.provider?.playing && lyrics.lines.length>0 &&
                 lyrics.lines[lyrics.lines.length-1].time>=0
        onTriggered: lyrics.sync()
    }
    Connections {
        target: lyrics.provider
        function onPositionChanged() { lyrics.resample() }
        function onMediaChanged() { lyrics.resample() }
    }
    onCompleted: reply => fetched=reply.text
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 18; spacing: 12
        QuickLabel { Layout.fillWidth: true; wrapMode: Text.Wrap; text: lyrics.provider?.title ? lyrics.track : "No track playing"; color: Theme.tint; font.weight: Font.Bold }
        ListView {
            id: words
            clip: true; spacing: 12
            Layout.fillHeight: true; Layout.fillWidth: true
            model: lyrics.lines
            ScrollBar.vertical: ScrollBar {}
            delegate: QuickLabel {
                required property int index
                required property var modelData
                width: words.width-10
                font.pixelSize: Theme.px(19)
                font.weight: index===lyrics.lineIndex ? Font.Bold : Font.Medium
                wrapMode: Text.Wrap
                text: modelData.text
                color: lyrics.lineIndex<0 ? Theme.text : index===lyrics.lineIndex ? Theme.tint : Theme.muted
            }
        }
        QuickLabel {
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.muted
            text: lyrics.warning || "The player may provide lyrics. Online lookup sends only this title and artist to LRCLIB."
        }
        QuickButton {
            enabled: !!lyrics.provider?.title && !!lyrics.provider?.artist && !lyrics.job
            text: lyrics.job ? "Looking up lyrics…" : "Look up online"
            primary: true
            onClicked: lyrics.send({op:"lyrics",title:lyrics.provider.title,artist:lyrics.provider.artist})
        }
    }
}
