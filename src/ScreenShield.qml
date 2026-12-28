import QtQuick
import QtQuick.Window
import org.kde.layershell 1.0 as LayerShell

// An empty sheet over an output that hides the mouse pointer while a picture
// is taken of it.
Window {
    // The output (a QScreen) to cover.
    property var output: null
    // Whether the pointer is over it, and so hidden.
    property alias covering: area.containsMouse

    color: "transparent"
    flags: Qt.FramelessWindowHint

    LayerShell.Window.screen: output
    LayerShell.Window.scope: "omareader-shield"
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom
                               | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        cursorShape: Qt.BlankCursor
    }
}
