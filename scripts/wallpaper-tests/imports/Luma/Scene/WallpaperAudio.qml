import QtQuick

// The gallery test never opens a player; this test-only type lets the
// preview component compile without registering the native audio backend.
QtObject {
    property bool active: false
    property string error: ""
    signal spectrumChanged(var spectrum)
}
