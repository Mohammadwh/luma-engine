pragma ComponentBehavior: Bound
import QtQuick

// Use the same mark for the launcher, layout gallery and logo choices.
// The caller supplies the bounding square, including any scaling.
Item {
    id: mark
    property int logoStyle: Theme.options.barStart ?? 0
    property bool fluent: !!Theme.options.barAppearance
    readonly property color ink: Theme.options.barStartColor || Theme.tint
    readonly property bool colored: !!Theme.options.barStartColor
    readonly property bool orb: logoStyle === 1
    readonly property bool image: logoStyle === 3 || logoStyle === 4
    readonly property bool missing: image && artwork.status !== Image.Ready
    implicitWidth: 24
    implicitHeight: width

    Rectangle {
        anchors.fill: parent
        visible: mark.orb
        radius: width / 2
        border.color: "#68ffffff"
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.lighter(Theme.selection,1.8) }
            GradientStop { position: .55; color: Theme.selection }
            GradientStop { position: 1; color: Qt.darker(Theme.selection,1.35) }
        }
    }
    Image {
        id: artwork
        visible: mark.image && status === Image.Ready
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit
        sourceSize: Qt.size(144,144)
        mipmap: true
        source: mark.logoStyle === 3 ? Theme.icon("planet")
              : mark.logoStyle === 4 ? Theme.store?.startLogoUrl || "" : ""
    }
    Grid {
        id: tiles
        visible: !mark.image || mark.missing
        anchors.centerIn: parent
        columns: 2
        spacing: Math.max(1, Math.round(mark.width * .075))
        Repeater {
            model: 4
            Rectangle {
                required property int index
                width: Math.max(1, Math.floor((mark.width * (mark.orb ? .56 : mark.fluent ? 1 : .96) - tiles.spacing) / 2))
                height: width
                radius: mark.fluent && mark.logoStyle === 0 ? .7 : Math.min(1.7,width*.12)
                color: mark.colored ? mark.ink
                     : mark.orb || mark.logoStyle === 2 ? ["#fc815b","#92d456","#5ab2fa","#ffdb67"][index]
                     : mark.fluent ? ["#13a7f5","#0794ec","#0586e1","#0076d4"][index]
                     : Qt.lighter(mark.ink, [1.14, 1, .92, .82][index])
            }
        }
    }
}
