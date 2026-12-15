import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Says when Kavita has the open book's reading further on than here, as
// when it was read on another device, and offers to go there. omareader
// never moves the reading on its own.
Rectangle {
    id: notice
    objectName: "syncNotice"

    readonly property var offer: progressSync.offer

    visible: reader.hasBook && offer.percent !== undefined
    height: row.implicitHeight + 20
    radius: theme.radius
    color: Colors.raised
    border.color: theme.accent

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 8
        anchors.topMargin: 10
        anchors.bottomMargin: 10
        spacing: 10

        Label {
            objectName: "syncNoticeText"
            Layout.fillWidth: true
            text: notice.visible
                  ? qsTr("Kavita has you further on, at %1% (%2).")
                        .arg(notice.offer.percent.toLocaleString(Qt.locale(), 'f', 0)).arg(notice.offer.chapterTitle)
                  : ""
            wrapMode: Text.Wrap
            color: Colors.text
            font.pixelSize: 13
            textFormat: Text.PlainText
        }
        AccentButton {
            objectName: "syncNoticeAccept"
            implicitHeight: 34
            text: qsTr("Go there")
            onClicked: progressSync.acceptOffer()
        }
        ToolButton {
            objectName: "syncNoticeDismiss"
            text: "✕"
            onClicked: progressSync.dismissOffer()
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Stay here")
        }
    }
}
