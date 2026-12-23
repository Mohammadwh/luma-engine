import QtQuick
import QtTest
import "../../desktop" as Desktop

TestCase {
    id: test
    name: "LumaAuthorization"
    when: windowShown
    QtObject {
        id: mock
        signal opened(string action, string message, string program, var users, int index)
        signal prompt(string label, bool echo)
        signal failed()
        signal dismissed()
        signal notice(string text)
        property int chosen: -1
        property int responses: 0
        function respond(value) { if (value === "example") ++responses }
        function cancelAuthentication() { dismissed() }
        function choose(index) { chosen = index }
    }
    Desktop.Authorize { id: dialog; agent: mock }
    function test_palette() {
        const input = findChild(dialog, "authAnswer")
        const surface = findChild(dialog, "authSurface")
        verify(surface !== null && input !== null)
        mock.opened("org.example.test", "Test", "", ["a"], 0)
        mock.prompt("Password", false)
        compare(surface.color, Desktop.Theme.base)
        compare(input.color, Desktop.Theme.panelText)
        compare(input.background.color, Desktop.Theme.panel)
        compare(input.selectedTextColor, Desktop.Theme.inkFor(input.selectionColor))
        verify(Desktop.Theme.isLight(input.color) !== Desktop.Theme.isLight(input.background.color))
        verify(Desktop.Theme.isLight(dialog.errorInk) !== Desktop.Theme.isLight(surface.color))
        mock.dismissed()
    }
    function test_request() {
        const input = findChild(dialog, "authAnswer")
        verify(input !== null)
        mock.opened("io.splitix.network.start", "Start TUN", "", ["a","b"], 1)
        compare(dialog.stage, "choose")
        dialog.submit()
        compare(mock.chosen, 1)
        mock.prompt("Password", false)
        compare(input.echoMode, TextInput.Password)
        compare(input.passwordMaskDelay, 0)
        input.text = "example"
        dialog.submit()
        dialog.submit()
        compare(mock.responses, 1)
        compare(input.text, "")
        mock.failed()
        compare(dialog.stage, "retry")
        dialog.submit()
        mock.prompt("Password", false)
        input.text = "example"
        dialog.close()
        compare(input.text, "")
        compare(dialog.visible, false)
        compare(dialog.accounts.length, 0)
        mock.opened("org.example.test", "Test", "", ["a"], 0)
        mock.prompt("Password", false)
        compare(input.text, "")
        mock.dismissed()
        compare(dialog.visible, false)
    }
}
