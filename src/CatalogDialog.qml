import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Adds an OPDS catalogue from its address. The address goes to the keyring,
// since a Kavita address carries the reader's key.
Popup {
    id: dialog
    objectName: "catalogDialog"
    modal: true
    focus: true
    closePolicy: Popup.CloseOnPressOutside
    anchors.centerIn: Overlay.overlay
    width: Math.min(600, (parent ? parent.width : 600) - 48)
    padding: 24
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: Colors.surface
        radius: theme.radius
        border.color: Colors.line
    }

    signal added(string id)

    readonly property bool canAdd: addressField.text.trim() !== ""

    function start() {
        catalogs.clearError()
        nameField.clear()
        addressField.clear()
        open()
    }

    function add() {
        if (!dialog.canAdd)
            return
        const id = catalogs.add(nameField.text, addressField.text)
        if (id !== "") {
            close()
            dialog.added(id)
        }
    }

    onOpened: addressField.forceActiveFocus()
    onClosed: {
        nameField.clear()
        addressField.clear()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            text: qsTr("Add a library")
            font.pixelSize: 20
            font.family: "serif"
            color: Colors.text
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Paste the address of an OPDS catalogue. For Kavita, it's the OPDS address in your account settings, which ends in your key; omareader keeps it in the keyring.")
            color: Colors.muted
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }
        TextField {
            id: addressField
            objectName: "catalogAddress"
            Layout.fillWidth: true
            Layout.topMargin: 4
            placeholderText: "https://kavita.example/api/opds/…"
            selectByMouse: true
            color: Colors.text
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhSensitiveData
            Keys.onReturnPressed: dialog.add()
            Keys.onEnterPressed: dialog.add()
            Keys.onEscapePressed: dialog.close()
        }
        TextField {
            id: nameField
            objectName: "catalogName"
            Layout.fillWidth: true
            placeholderText: qsTr("Name (optional), such as Kavita")
            selectByMouse: true
            color: Colors.text
            Keys.onReturnPressed: dialog.add()
            Keys.onEnterPressed: dialog.add()
            Keys.onEscapePressed: dialog.close()
        }
        Label {
            Layout.fillWidth: true
            visible: catalogs.error !== "" && dialog.opened
            text: catalogs.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#f2a4aa"
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: 6
            Button {
                flat: true
                text: qsTr("Cancel")
                onClicked: dialog.close()
            }
            AccentButton {
                objectName: "catalogAddButton"
                text: qsTr("Add")
                enabled: dialog.canAdd
                onClicked: dialog.add()
            }
        }
    }
}
