import QtQuick
import Omareader

// A reading of the screen: the frozen picture where it was taken, the
// sentence being read tinted and its current word lit over it, and a small
// bar beside it. In a message's case, only the message.
FocusScope {
    id: view
    objectName: "screenView"

    readonly property rect region: screenReader.region
    readonly property bool failed: screenReader.state === ScreenReader.Failed
    readonly property bool frozen: region.width > 0 && !failed
    // The areas that take the mouse; clicks anywhere else go to the apps.
    readonly property var blocked: {
        if (failed)
            return [Qt.rect(card.x, card.y, card.width, card.height)]
        return [region, Qt.rect(bar.x, bar.y, bar.width, bar.height)]
    }

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Escape: screenReader.close(); break
        case Qt.Key_Space: if (!event.isAutoRepeat) screenReader.toggle(); break
        case Qt.Key_Left: screenReader.previous(); break
        case Qt.Key_Right: screenReader.next(); break
        case Qt.Key_Return:
        case Qt.Key_Enter: screenReader.retry(); break
        default: return
        }
        event.accepted = true
    }

    ScreenImage {
        objectName: "screenPicture"
        visible: view.frozen
        x: view.region.x
        y: view.region.y
        width: view.region.width
        height: view.region.height
        image: screenReader.picture
    }

    Repeater {
        model: screenReader.sentence
        ScreenImage {
            required property var modelData
            objectName: "screenSentence"
            x: modelData.rect.x
            y: modelData.rect.y
            width: modelData.rect.width
            height: modelData.rect.height
            image: modelData.image
        }
    }

    Repeater {
        model: screenReader.word
        ScreenImage {
            required property var modelData
            objectName: "screenWord"
            x: modelData.rect.x
            y: modelData.rect.y
            width: modelData.rect.width
            height: modelData.rect.height
            image: modelData.image
        }
    }

    // The picture's edge, so it is never taken for the live app. Inside the
    // picture where it meets the edge of the screen.
    Rectangle {
        objectName: "screenFrame"
        visible: view.frozen
        x: Math.max(0, view.region.x - 2)
        y: Math.max(0, view.region.y - 2)
        width: Math.min(view.width, view.region.x + view.region.width + 2) - x
        height: Math.min(view.height, view.region.y + view.region.height + 2) - y
        color: "transparent"
        border.color: theme.accent
        border.width: 2
    }

    // The frozen picture stands in the way of the app under it on purpose:
    // a click there would land on something that may have moved.
    MouseArea {
        visible: view.frozen
        x: view.region.x
        y: view.region.y
        width: view.region.width
        height: view.region.height
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
    }

    component Key: Rectangle {
        property alias text: label.text
        implicitWidth: label.implicitWidth + 10
        implicitHeight: 18
        radius: Math.min(4, theme.radius)
        color: "transparent"
        border.color: Colors.muted
        Text {
            id: label
            anchors.centerIn: parent
            color: Colors.body
            font.pixelSize: 11
        }
    }

    component BarButton: Item {
        id: button
        property string kind
        property string label
        signal clicked
        implicitWidth: 34
        implicitHeight: 34
        opacity: enabled ? 1 : 0.4
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.onPressAction: clicked()
        Rectangle {
            anchors.fill: parent
            radius: Math.min(8, theme.radius)
            color: area.containsMouse && button.enabled ? Colors.line : "transparent"
        }
        MediaIcon {
            anchors.centerIn: parent
            width: 16
            height: 16
            kind: button.kind
            color: Colors.text
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            onClicked: button.clicked()
        }
    }

    Rectangle {
        id: bar
        objectName: "screenBar"

        readonly property real gap: 10
        readonly property bool below: view.region.y + view.region.height + gap + height <= view.height - 6
        readonly property bool above: view.region.y - gap - height >= 6
        // With no room beside the picture it goes over it, at the bottom,
        // and out of the way when the reading gets there.
        readonly property real low: view.region.y + view.region.height - height - 16
        readonly property bool inTheWay: {
            for (const line of screenReader.sentence)
                if (line.rect.y + line.rect.height > low - 12)
                    return true
            return false
        }

        visible: view.frozen
        width: row.implicitWidth + 20
        height: 46
        x: Math.round(Math.max(6, Math.min(view.width - width - 6, view.region.x + (view.region.width - width) / 2)))
        y: Math.round(below ? view.region.y + view.region.height + gap
                    : above ? view.region.y - gap - height
                    : inTheWay ? view.region.y + 16 : low)
        radius: Math.min(12, theme.radius)
        color: Colors.raised
        border.color: Colors.line

        readonly property bool reading: screenReader.state === ScreenReader.Preparing
                                        || screenReader.state === ScreenReader.Playing
                                        || screenReader.state === ScreenReader.Paused

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = true
        }

        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8

            Row {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 4
                spacing: 7
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8
                    height: 8
                    radius: 4
                    color: theme.accent
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Frozen picture")
                    color: Colors.text
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
            }

            Row {
                anchors.verticalCenter: parent.verticalCenter
                BarButton {
                    objectName: "screenPrevious"
                    kind: "previous"
                    label: qsTr("Previous sentence")
                    enabled: bar.reading
                    onClicked: screenReader.previous()
                }
                BarButton {
                    objectName: "screenToggle"
                    kind: screenReader.state === ScreenReader.Paused ? "play" : "pause"
                    label: screenReader.state === ScreenReader.Paused ? qsTr("Play") : qsTr("Pause")
                    enabled: bar.reading
                    onClicked: screenReader.toggle()
                }
                BarButton {
                    objectName: "screenNext"
                    kind: "next"
                    label: qsTr("Next sentence")
                    enabled: bar.reading
                    onClicked: screenReader.next()
                }
            }

            Text {
                objectName: "screenStatus"
                anchors.verticalCenter: parent.verticalCenter
                // As wide as it gets, so the bar doesn't shift as it reads.
                width: Math.max(implicitWidth, 130)
                text: screenReader.state === ScreenReader.Recognising ? qsTr("Recognising the text…")
                    : screenReader.state === ScreenReader.Preparing ? qsTr("Preparing the voice…")
                    : screenReader.state === ScreenReader.Paused
                      ? qsTr("Paused, %1 of %2").arg(screenReader.number).arg(screenReader.count)
                      : qsTr("Sentence %1 of %2").arg(screenReader.number).arg(screenReader.count)
                color: Colors.body
                font.pixelSize: 13
                font.features: { "tnum": 1 }
            }

            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5
                Key { text: qsTr("Space") }
                Key { text: "←" }
                Key { text: "→" }
                Key { text: "Esc" }
            }
        }
    }

    Rectangle {
        id: card
        objectName: "screenMessage"
        visible: view.failed
        anchors.centerIn: parent
        width: Math.min(460, view.width - 32)
        height: message.implicitHeight + hints.implicitHeight + 58
        radius: Math.min(12, theme.radius)
        color: Colors.raised
        border.color: Colors.line

        Text {
            id: message
            x: 22
            y: 20
            width: parent.width - 44
            text: screenReader.message
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Colors.text
            font.pixelSize: 15
            lineHeight: 1.3
        }
        Row {
            id: hints
            x: 22
            anchors.top: message.bottom
            anchors.topMargin: 16
            spacing: 6
            Key { visible: screenReader.canRetry; text: qsTr("Enter") }
            Text {
                visible: screenReader.canRetry
                rightPadding: 12
                text: qsTr("Choose again")
                color: Colors.body
                font.pixelSize: 13
            }
            Key { text: "Esc" }
            Text {
                text: qsTr("Close")
                color: Colors.body
                font.pixelSize: 13
            }
        }
        MouseArea {
            anchors.fill: parent
            onClicked: screenReader.canRetry ? screenReader.retry() : screenReader.close()
        }
    }
}
