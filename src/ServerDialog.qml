import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Pairs this computer with a pre-processing server (omareader serve on a
// computer of yours), and says which engines it reads books with.
Popup {
    id: dialog
    objectName: "serverDialog"
    modal: true
    focus: true
    closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
    anchors.centerIn: Overlay.overlay
    width: Math.min(600, (parent ? parent.width : 600) - 48)
    padding: 24
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: Colors.surface
        radius: theme.radius
        border.color: Colors.line
    }

    function start() {
        server.clearError()
        addressField.text = server.address.replace(/^http:\/\//, "")
        codeField.clear()
        open()
    }

    onOpened: {
        if (!server.paired)
            addressField.forceActiveFocus()
    }

    Connections {
        target: server
        function onPairedChanged() {
            codeField.clear()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            text: qsTr("Pre-processing server")
            font.pixelSize: 20
            font.family: "serif"
            color: Colors.text
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("A computer of yours can read your books aloud ahead of time, with both voices, so reading here starts at once. On it, run omareader serve --lan --install once, then omareader pair for a code.")
            color: Colors.muted
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }

        // Not paired: where the server is and the code it printed.
        ColumnLayout {
            Layout.fillWidth: true
            visible: !server.paired
            spacing: 8
            TextField {
                id: addressField
                objectName: "serverAddress"
                Layout.fillWidth: true
                placeholderText: qsTr("Address, such as 192.168.1.20:7373")
                selectByMouse: true
                color: Colors.text
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                Keys.onReturnPressed: codeField.forceActiveFocus()
                Keys.onEnterPressed: codeField.forceActiveFocus()
            }
            TextField {
                id: codeField
                objectName: "serverCode"
                Layout.fillWidth: true
                placeholderText: qsTr("Pairing code, such as ABCD-EFGH-JKLM")
                selectByMouse: true
                color: Colors.text
                inputMethodHints: Qt.ImhUppercaseOnly | Qt.ImhNoPredictiveText
                Keys.onReturnPressed: server.pair(addressField.text, codeField.text)
                Keys.onEnterPressed: server.pair(addressField.text, codeField.text)
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                BusyIndicator {
                    running: server.busy
                    visible: server.busy
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                }
                AccentButton {
                    objectName: "serverPairButton"
                    text: qsTr("Pair")
                    enabled: !server.busy && addressField.text.trim() !== "" && codeField.text.trim() !== ""
                    onClicked: server.pair(addressField.text, codeField.text)
                }
            }
        }

        // Paired: which server, and which engines it reads with.
        ColumnLayout {
            Layout.fillWidth: true
            visible: server.paired
            spacing: 8
            Label {
                objectName: "serverPairedLabel"
                Layout.fillWidth: true
                text: qsTr("Paired with %1 at %2.").arg(server.name).arg(server.address)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Colors.text
            }
            Label {
                Layout.fillWidth: true
                Layout.topMargin: 6
                text: qsTr("Read books with")
                color: Colors.body
            }
            CheckBox {
                objectName: "serverKokoro"
                text: qsTr("Kokoro")
                checked: server.engines.indexOf("kokoro") >= 0
                // One engine stays: a server reading with none does nothing.
                enabled: !checked || server.engines.length > 1
                onToggled: server.engines = checked ? server.engines.concat(["kokoro"])
                                                    : server.engines.filter(e => e !== "kokoro")
            }
            CheckBox {
                objectName: "serverQwen"
                text: qsTr("Qwen3-TTS")
                checked: server.engines.indexOf("qwen") >= 0
                enabled: !checked || server.engines.length > 1
                onToggled: server.engines = checked ? server.engines.concat(["qwen"])
                                                    : server.engines.filter(e => e !== "qwen")
            }
            Switch {
                objectName: "serverStreaming"
                Layout.topMargin: 6
                text: qsTr("Read aloud through the server what isn't ready yet")
                checked: server.streaming
                onToggled: server.streaming = checked
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Each engine reads in its default voice, or the first that reads the book's language. Kokoro goes first, being quicker. Press P on a book in the library, or the server button in the reader, to send it.")
                color: Colors.muted
                wrapMode: Text.Wrap
                font.pixelSize: 12
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button {
                    objectName: "serverUnpairButton"
                    flat: true
                    text: qsTr("Unpair")
                    onClicked: server.unpair()
                }
                AccentButton {
                    text: qsTr("Done")
                    onClicked: dialog.close()
                }
            }
        }

        Label {
            objectName: "serverError"
            Layout.fillWidth: true
            visible: server.error !== ""
            text: server.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#f2a4aa"
        }
    }
}
