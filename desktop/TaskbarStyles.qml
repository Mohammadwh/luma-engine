pragma ComponentBehavior: Bound
import QtQuick

// Layouts own geometry and grouping. Finish, colors, size and the user's
// Start logo remain independent, including across profile switches.
QtObject {
    readonly property var base: ({
        barAppearance:0, barEdge:0, barShape:0, barRadius:0, barMargin:0, barFinder:false,
        barButtonRadius:7, barIndicator:0, barCombine:0, barLabels:false,
        showSearch:true, showTaskView:true, barSearch:0, taskbarLeft:false,
        barTray:0, barClock:0
    })
    function layout(name, patch) {
        return {name:name, values:Object.assign({},base,patch)};
    }
    function windows11(mode) {
        return layout(mode === 1 ? "Windows 11 Light" : "Windows 11 Dark",
                      {barAppearance:mode, barSearch:1});
    }
    readonly property var presets: [
        layout("Classic",{}),
        layout("Floating",{barShape:1,barMargin:6,barRadius:34,barButtonRadius:14,barSearch:1,barIndicator:1}),
        layout("Windows",{taskbarLeft:true,barCombine:2,barLabels:true,barTray:1,barSearch:1,barButtonRadius:4}),
        layout("Finder",{barEdge:1,taskbarLeft:true,barFinder:true,barClock:1,
                         showTaskView:false,showSearch:false,barTray:1}),
        layout("Islands",{barShape:2,barMargin:5,barRadius:16,barButtonRadius:11,barSearch:1}),
        layout("Tiles",{barShape:3,barMargin:4,barRadius:12,barButtonRadius:11,
                        barSearch:1,showTaskView:false,barIndicator:1}),
        windows11(1), windows11(2)
    ]
}
