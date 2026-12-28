import QtQuick
import QtQuick.Window

// An ordinary window for a message, when there is no layer shell to draw
// over the screen with.
Window {
    property var output: null

    width: 520
    height: 220
    title: qsTr("Read the screen")
    color: Colors.background

    ScreenView {
        anchors.fill: parent
        focus: true
    }
    onClosing: screenReader.close()
}
