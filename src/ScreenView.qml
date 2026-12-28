import QtQuick
import QtQuick.Window
import Omareader

// A reading of the screen: the frozen picture where it was taken, the
// sentence being read tinted and its current word lit over it, and a small
// bar beside it. A scrolled page shows in the same way where it was, and
// follows the reading. In a message's case, only the message.
FocusScope {
    id: view
    objectName: "screenView"

    readonly property rect region: screenReader.region
    readonly property bool failed: screenReader.state === ScreenReader.Failed
    readonly property bool capturing: screenReader.state === ScreenReader.Capturing
    readonly property bool frozen: region.width > 0 && !failed && !capturing
    readonly property bool whole: frozen && screenReader.whole
    // The areas that take the mouse; clicks anywhere else go to the apps.
    readonly property var blocked: {
        if (failed)
            return [Qt.rect(card.x, card.y, card.width, card.height)]
        if (capturing)
            return [Qt.rect(0, 0, width, height)]
        return [region, Qt.rect(bar.x, bar.y, bar.width, bar.height)]
    }

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_Escape: screenReader.close(); break
        case Qt.Key_Space: if (!event.isAutoRepeat) screenReader.toggle(); break
        case Qt.Key_Left: screenReader.previous(); break
        case Qt.Key_Right: screenReader.next(); break
        case Qt.Key_Return:
        case Qt.Key_Enter: view.capturing ? screenReader.readNow() : screenReader.retry(); break
        case Qt.Key_W: screenReader.readWhole(); break
        case Qt.Key_Up: pages.scroll(-60); break
        case Qt.Key_Down: pages.scroll(60); break
        case Qt.Key_PageUp: pages.scroll(-pages.height * 0.9); break
        case Qt.Key_PageDown: pages.scroll(pages.height * 0.9); break
        default: return
        }
        event.accepted = true
    }

    ScreenImage {
        objectName: "screenPicture"
        visible: view.frozen && !view.whole
        x: view.region.x
        y: view.region.y
        width: view.region.width
        height: view.region.height
        image: screenReader.picture
    }

    // The page, of which only the strips in sight are drawn.
    ListView {
        id: pages
        objectName: "screenPages"

        // Whole pixels of the output, or the letters would blur.
        readonly property real pixel: 1 / Screen.devicePixelRatio
        readonly property real end: Math.max(0, screenReader.pageHeight - height)
        property real target: 0
        // Off once the listener looks elsewhere, until the reading is in
        // sight again or they move it.
        property bool following: true

        function go(y, smoothly) {
            target = Math.round(Math.max(0, Math.min(end, y)) / pixel) * pixel
            glide.stop()
            if (smoothly) {
                glide.to = target
                glide.start()
            } else {
                contentY = target
            }
        }
        function scroll(distance) {
            if (!view.whole)
                return
            following = false
            go(target + distance, false)
        }
        // Keeps the line being heard in the upper half, moving only when it
        // leaves the middle, so the page isn't always on the move.
        function follow() {
            const lit = screenReader.word.length ? screenReader.word : screenReader.sentence
            if (!view.whole || !lit.length)
                return
            const top = lit[0].rect.y, bottom = lit[lit.length - 1].rect.y + lit[lit.length - 1].rect.height
            const inSight = top >= target && bottom <= target + height
            if (!following && !inSight)
                return
            following = true
            const low = bar.over ? height - bar.height - 40 : height * 0.75
            if (top < target + Math.min(40, height * 0.1) || bottom > target + low)
                go(top - height * 0.25, true)
        }

        visible: view.whole
        x: view.region.x
        y: view.region.y
        width: view.region.width
        height: view.region.height
        clip: true
        interactive: false
        cacheBuffer: 600
        model: screenReader.stripCount
        delegate: ScreenImage {
            required property int index
            objectName: "screenStrip"
            image: screenReader.strip(index)
            width: pages.width
            height: Math.min(screenReader.stripHeight, screenReader.pageHeight - index * screenReader.stripHeight)
        }
        onVisibleChanged: if (visible) { following = true; go(0, false) }

        NumberAnimation {
            id: glide
            target: pages
            property: "contentY"
            duration: 260
            easing.type: Easing.OutCubic
        }
        Connections {
            target: screenReader
            function onHighlightChanged() { pages.follow() }
        }
    }

    // Over the page its highlights move with it, and stop at its edges.
    Item {
        x: view.whole ? view.region.x : 0
        y: view.whole ? view.region.y : 0
        width: view.whole ? view.region.width : view.width
        height: view.whole ? view.region.height : view.height
        clip: view.whole

        Item {
            x: -parent.x
            y: view.whole ? -pages.contentY : 0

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
        }
    }

    // How far down the page it is.
    Rectangle {
        objectName: "screenScrollBar"
        visible: view.whole && pages.end > 0
        x: view.region.x + view.region.width - width - 4
        y: view.region.y + 4 + (view.region.height - 8 - height) * (pages.contentY / Math.max(1, pages.end))
        width: 4
        height: Math.max(24, (view.region.height - 8) * view.region.height / Math.max(1, screenReader.pageHeight))
        radius: 2
        color: theme.accent
        opacity: 0.7
    }

    // The picture's edge, so it is never taken for the live app. Inside the
    // picture where it meets the edge of the screen.
    Rectangle {
        objectName: "screenFrame"
        visible: view.frozen || view.capturing
        // While a page is taken, never over it: it would be in the pictures.
        readonly property real least: view.capturing ? -2 : 0
        readonly property real beyond: view.capturing ? 2 : 0
        x: Math.max(least, view.region.x - 2)
        y: Math.max(least, view.region.y - 2)
        width: Math.min(view.width + beyond, view.region.x + view.region.width + 2) - x
        height: Math.min(view.height + beyond, view.region.y + view.region.height + 2) - y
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
        onWheel: wheel => {
            // A wheel by the notch, a touchpad by the pixel.
            pages.scroll(wheel.pixelDelta.y ? -wheel.pixelDelta.y : -wheel.angleDelta.y / 120 * 90)
            wheel.accepted = true
        }
    }

    // And the live app while its page is taken, with no pointer in the
    // pictures.
    MouseArea {
        anchors.fill: parent
        visible: view.capturing
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        cursorShape: Qt.BlankCursor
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

    component WholeButton: Item {
        id: wholeButton
        objectName: "screenWhole"
        implicitWidth: content.implicitWidth + 8
        implicitHeight: 24
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Whole page")
        Accessible.onPressAction: screenReader.readWhole()
        Rectangle {
            anchors.fill: parent
            radius: Math.min(6, theme.radius)
            color: wholeArea.containsMouse ? Colors.line : "transparent"
        }
        Row {
            id: content
            anchors.centerIn: parent
            spacing: 5
            Key { text: "W" }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Whole page")
                color: Colors.body
                font.pixelSize: 13
            }
        }
        MouseArea {
            id: wholeArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: screenReader.readWhole()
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
        readonly property bool over: !below && !above
        readonly property bool inTheWay: {
            // A page is moved instead, and one being taken has its bar at
            // the bottom.
            if (view.whole || view.capturing)
                return false
            for (const line of screenReader.sentence)
                if (line.rect.y + line.rect.height > low - 12)
                    return true
            return false
        }

        visible: view.frozen || (view.capturing && !screenReader.uncovered)
        width: Math.max(row.implicitWidth, note.visible ? Math.min(note.implicitWidth, view.width - 40) : 0) + 20
        height: note.visible ? 68 : 46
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

        Text {
            id: note
            objectName: "screenNotice"
            visible: view.whole && text !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            y: 44
            width: Math.min(implicitWidth, parent.width - 20)
            text: screenReader.notice
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Colors.body
            font.pixelSize: 12
        }

        Row {
            id: row
            anchors.horizontalCenter: parent.horizontalCenter
            y: (46 - height) / 2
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
                    text: view.capturing ? qsTr("Taking the whole page") : view.whole ? qsTr("Whole page") : qsTr("Frozen picture")
                    color: Colors.text
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
            }

            Row {
                visible: !view.capturing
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
                text: view.capturing
                      ? (screenReader.screens === 1 ? qsTr("1 screen") : qsTr("%1 screens").arg(screenReader.screens))
                    : screenReader.state === ScreenReader.Recognising ? qsTr("Recognising the text…")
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
                Key { anchors.verticalCenter: parent.verticalCenter; visible: view.capturing; text: qsTr("Enter") }
                Text {
                    visible: view.capturing
                    anchors.verticalCenter: parent.verticalCenter
                    rightPadding: 6
                    text: qsTr("Read what there is")
                    color: Colors.body
                    font.pixelSize: 13
                }
                Key { anchors.verticalCenter: parent.verticalCenter; visible: !view.capturing; text: qsTr("Space") }
                Key { anchors.verticalCenter: parent.verticalCenter; visible: !view.capturing; text: "←" }
                Key { anchors.verticalCenter: parent.verticalCenter; visible: !view.capturing; text: "→" }
                WholeButton { visible: view.frozen && !view.whole }
                Key { anchors.verticalCenter: parent.verticalCenter; text: "Esc" }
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
