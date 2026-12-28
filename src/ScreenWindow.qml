import QtQuick
import QtQuick.Window
import org.kde.layershell 1.0 as LayerShell

// Covers the output being read, above everything, bars included, so its
// coordinates are the output's. It takes the keyboard while it is up; the
// compositor gives it back to the app underneath when it goes.
Window {
    // The output (a QScreen) to cover. Without one, as for a message shown
    // before anything was picked, it goes where the user is.
    property var output: null

    color: "transparent"
    flags: Qt.FramelessWindowHint

    LayerShell.Window.scope: "omareader-screen"
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom
                               | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityExclusive
    // The layer shell has its own idea of the screen, which the window's
    // doesn't reach.
    LayerShell.Window.wantsToBeOnActiveScreen: !output
    LayerShell.Window.screen: output

    ScreenView {
        anchors.fill: parent
        focus: true
    }
}
