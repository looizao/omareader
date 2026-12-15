import QtQuick

// Two stacked boxes, each with a light: the pre-processing server's icon,
// drawn so it looks the same in every font.
Item {
    id: icon
    property color color: "white"
    implicitWidth: 16
    implicitHeight: 16

    Repeater {
        model: 2
        Rectangle {
            required property int index
            x: 0
            y: index * (icon.height / 2 + 1)
            width: icon.width
            height: icon.height / 2 - 1
            radius: 2
            color: "transparent"
            border.color: icon.color
            border.width: 1.5
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                x: parent.width - width - 3
                width: 2.5
                height: 2.5
                radius: 1.25
                color: icon.color
            }
        }
    }
}
