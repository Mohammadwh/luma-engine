import QtQuick
import QtTest
import "../../desktop" as Desktop

Item {
    width: 360
    height: 900
    QtObject {
        id: mock
        property var wireless: radio
        property var blue: null
        property var audio: null
        property bool airplane: !radio.enabled
        property bool airplaneAvailable: true
        property bool bluetoothAvailable: false
        property bool wifi: radio.enabled
        property bool wifiAvailable: true
        property bool busy: false
        property string message: ""
        function hasTool(tool) { return false }
    }
    QtObject {
        id: radio
        signal changed()
        property bool available: true
        property bool enabled: true
        property bool busy: false
        property bool scanning: false
        property bool canScan: true
        property string ssid: ""
        property string scanIssue: ""
        property string adapterId: "wlan0"
        property var adapters: [{ id: adapterId, name: adapterId, connected: false }]
        property var networks: []
        property var links: [
            {id:"enp4s0", type:"Ethernet", enabled:true, connected:false, canToggle:true, status:"Cable unplugged"},
            {id:"wlan0", type:"Wi-Fi", enabled:radio.enabled, connected:false, canToggle:true, status:radio.enabled ? "Disconnected" : "Disabled"}]
        property string last: ""
        function setAdapterEnabled(name, on) { last = name + "/" + on }
        function scan() { last = "scan" }
        function toggle() { enabled = !enabled }
    }
    Desktop.DeviceSettings {
        id: page
        property var controls: mock
        section: "Network"
        width: parent.width
    }
    TestCase {
        name: "LumaNetwork"
        when: windowShown
        function items(root, test) {
            let found = test(root) ? [root] : []
            for (const child of root.children) found = found.concat(items(child, test))
            return found
        }
        function test_adapters() {
            const eth = findChild(page, "network-toggle-enp4s0")
            const wifi = findChild(page, "network-toggle-wlan0")
            const scan = findChild(page, "network-scan")
            verify(!!(eth && wifi && scan))
            tryVerify(() => eth.width > 0 && wifi.width > 0 && scan.width > 0)
            verify(eth.enabled && eth.active && wifi.enabled && wifi.active)
            mouseClick(eth)
            compare(radio.last, "enp4s0/false")
            mouseClick(wifi)
            compare(radio.last, "wlan0/false")
            radio.busy = true
            verify(!eth.enabled && !wifi.enabled && !scan.enabled)
            radio.busy = false
            radio.canScan = false
            verify(!scan.enabled)
            radio.canScan = true
            radio.scanning = true
            verify(!scan.enabled)
            radio.scanning = false
            verify(scan.enabled)
            mouseClick(scan)
            compare(radio.last, "scan")
            radio.scanIssue = "Test scan error"
            const messages = () => items(page, i => i.visible && i.text === radio.scanIssue)
            compare(messages().length, 1)
            compare(items(page, i => i.visible && (i.text || "").startsWith("No networks found")).length, 0)
            radio.enabled = false
            // Rebuilding the adapter delegates and hiding the scan row changes the layout.
            waitForRendering(page)
            verify(mock.airplane && !scan.visible)
            const inactive = findChild(page, "network-toggle-wlan0")
            verify(inactive.enabled && !inactive.active)
            mouseClick(inactive)
            compare(radio.last, "wlan0/true")
            verify(findChild(page, "network-toggle-enp4s0").enabled)
            compare(messages().length, 1)
            const master = items(page, i => i.text === "Wi-Fi" && i.active !== undefined)[0]
            verify(master && master.enabled)
            mouseClick(master)
            waitForRendering(page)
            verify(radio.enabled && scan.enabled)
        }
    }
}
