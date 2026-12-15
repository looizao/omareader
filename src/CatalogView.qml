import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// An OPDS catalogue, such as a Kavita library: its folders to open and its
// books to download and read. Each catalogue the reader added is a tab.
FocusScope {
    id: root

    signal closeRequested()
    signal serverRequested()

    readonly property bool keysFree: root.visible && !addDialog.opened && !removeDialog.opened

    function start() {
        if (!catalogs.browsing && catalogs.list.length > 0)
            catalogs.browse(catalogs.list[0].id)
        grid.forceActiveFocus()
    }

    // Esc puts away what is on top: a dialog, a download, a search, the
    // folder opened, and last the catalogue itself.
    function handleEscape() {
        if (addDialog.opened)
            addDialog.close()
        else if (removeDialog.opened)
            removeDialog.close()
        else if (catalogs.busy)
            root.stopLoading()
        else if (searchField.activeFocus) {
            searchField.clear()
            grid.forceActiveFocus()
        } else if (catalogs.canGoBack)
            catalogs.back()
        else
            root.leave()
    }

    function leave() {
        catalogs.close()
        root.closeRequested()
    }

    function openCurrent() {
        if (grid.currentIndex >= 0 && grid.currentIndex < grid.count)
            catalogs.openEntry(grid.currentIndex)
    }

    Shortcut {
        sequences: ["/", StandardKey.Find]
        enabled: root.keysFree && catalogs.canSearch
        onActivated: {
            searchField.forceActiveFocus()
            searchField.selectAll()
        }
    }
    Shortcut {
        sequence: "Backspace"
        enabled: root.keysFree && !searchField.activeFocus && catalogs.canGoBack
        onActivated: catalogs.back()
    }
    Shortcut {
        sequence: "L"
        enabled: root.keysFree && !searchField.activeFocus
        onActivated: root.leave()
    }
    Shortcut {
        sequence: "R"
        enabled: root.keysFree && !searchField.activeFocus && catalogs.browsing
        onActivated: catalogs.refresh()
    }

    // A page that doesn't fill the view never scrolls to its end, so the
    // next one is asked for as soon as it shows. Stopped by hand, it waits
    // for a scroll or another page.
    property bool autoFill: true
    property int shownEntries: 0
    function fillView() {
        if (root.autoFill && grid.visible && grid.atYEnd && catalogs.hasMore && !catalogs.busy)
            catalogs.loadMore()
    }
    function stopLoading() {
        root.autoFill = false
        catalogs.cancel()
    }

    Connections {
        target: catalogs
        function onFeedChanged() {
            if (grid.currentIndex >= grid.count)
                grid.currentIndex = 0
            if (catalogs.entries.length < root.shownEntries)
                root.autoFill = true
            root.shownEntries = catalogs.entries.length
            Qt.callLater(root.fillView)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 32
        spacing: 20

        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            Button {
                objectName: "catalogLibraryButton"
                flat: true
                text: qsTr("‹ Library")
                onClicked: root.leave()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Back to your books (L)")
            }
            Label {
                Layout.fillWidth: true
                text: catalogs.browsing ? catalogs.currentName : qsTr("Libraries")
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.family: "serif"
                font.pixelSize: 30
                color: Colors.text
            }
            Button {
                objectName: "catalogServerButton"
                flat: true
                text: qsTr("Server")
                onClicked: root.serverRequested()
                ToolTip.visible: hovered
                ToolTip.text: server.paired ? qsTr("Pre-processing server: %1").arg(server.name)
                                            : qsTr("Pair a computer of yours that reads books aloud ahead of time")
            }
            Button {
                objectName: "removeCatalogButton"
                flat: true
                visible: catalogs.browsing
                text: qsTr("Remove")
                onClicked: removeDialog.open()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Forget this library; books already downloaded stay")
            }
            AccentButton {
                objectName: "addCatalogButton"
                text: qsTr("Add library")
                onClicked: addDialog.start()
            }
        }

        // Every catalogue, one tab each.
        ListView {
            id: tabs
            objectName: "catalogTabs"
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            visible: catalogs.list.length > 1
            orientation: ListView.Horizontal
            spacing: 6
            clip: true
            model: catalogs.list
            delegate: Rectangle {
                id: tab
                required property var modelData
                readonly property bool chosen: modelData.id === catalogs.current
                width: tabLabel.implicitWidth + 28
                height: 34
                radius: Math.min(theme.radius, height / 2)
                color: chosen ? theme.accent : Colors.surface
                border.color: chosen ? theme.accent : Colors.line
                Label {
                    id: tabLabel
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: tab.modelData.name
                    color: tab.chosen ? theme.accentForeground : Colors.body
                    font.pixelSize: 13
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        catalogs.browse(tab.modelData.id)
                        grid.forceActiveFocus()
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: catalogs.browsing
            spacing: 12
            Button {
                objectName: "catalogBackButton"
                flat: true
                visible: catalogs.canGoBack
                text: qsTr("‹ Back")
                onClicked: catalogs.back()
                ToolTip.visible: hovered
                ToolTip.text: qsTr("The page before (Backspace)")
            }
            // Every book in the catalogue, or one of its lists.
            ComboBox {
                id: shelfPicker
                objectName: "catalogShelves"
                readonly property bool shown: catalogs.shelves.length > 0 && !catalogs.canGoBack && catalogs.searching === ""
                visible: shown
                Layout.preferredWidth: 240
                model: catalogs.shelves
                currentIndex: catalogs.shelf
                onActivated: index => {
                    catalogs.showShelf(index)
                    grid.forceActiveFocus()
                }
                ToolTip.visible: hovered && !popup.visible
                ToolTip.text: qsTr("Show every book, or only one of the library's lists")
            }
            Item {
                Layout.fillWidth: true
                visible: shelfPicker.shown
            }
            Label {
                Layout.fillWidth: true
                visible: !shelfPicker.shown
                text: catalogs.searching !== "" ? qsTr("Results for “%1”").arg(catalogs.searching) : catalogs.title
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: Colors.body
                font.pixelSize: 16
            }
            TextField {
                id: searchField
                objectName: "catalogSearch"
                visible: catalogs.canSearch
                Layout.preferredWidth: 260
                placeholderText: qsTr("Search this library")
                selectByMouse: true
                color: Colors.text
                onAccepted: {
                    catalogs.search(text)
                    grid.forceActiveFocus()
                }
                Keys.onEscapePressed: {
                    clear()
                    grid.forceActiveFocus()
                }
                Keys.onDownPressed: grid.forceActiveFocus()
            }
        }

        // What is being fetched, with a way to stop it.
        RowLayout {
            objectName: "catalogBusy"
            Layout.fillWidth: true
            visible: catalogs.busy
            spacing: 12
            BusyIndicator {
                running: catalogs.busy
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
            }
            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: catalogs.downloading !== ""
                      ? qsTr("Downloading “%1”… %2%").arg(catalogs.downloading)
                            .arg(Math.round(catalogs.downloadProgress * 100).toLocaleString(Qt.locale(), 'f', 0))
                      : qsTr("Loading…")
                color: Colors.muted
            }
            Button {
                flat: true
                text: qsTr("Stop")
                onClicked: root.stopLoading()
            }
        }

        Label {
            objectName: "catalogError"
            Layout.fillWidth: true
            visible: catalogs.error !== ""
            text: catalogs.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#f2a4aa"
        }

        GridView {
            id: grid
            objectName: "catalogGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: catalogs.browsing
            clip: true
            focus: true
            model: catalogs.entries
            cellWidth: 196
            cellHeight: 344
            keyNavigationEnabled: true
            ScrollBar.vertical: ScrollBar {}
            Keys.onReturnPressed: root.openCurrent()
            Keys.onEnterPressed: root.openCurrent()
            // The next page comes as the end comes into view.
            onAtYEndChanged: {
                root.autoFill = true
                root.fillView()
            }

            delegate: Item {
                id: card
                objectName: "catalogEntry"
                required property var modelData
                required property int index
                width: grid.cellWidth
                height: grid.cellHeight

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 6
                    radius: theme.radius
                    color: grid.currentIndex === card.index && grid.activeFocus ? Colors.raised : "transparent"
                    border.color: grid.currentIndex === card.index && grid.activeFocus ? theme.accent : "transparent"
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 8

                    Item {
                        Layout.preferredWidth: 164
                        Layout.preferredHeight: 240
                        // A folder is a stack of covers, a book one cover.
                        Rectangle {
                            visible: !card.modelData.book
                            x: 8
                            y: 0
                            width: parent.width - 8
                            height: parent.height - 8
                            radius: Math.min(4, theme.radius)
                            color: Colors.surface
                            border.color: Colors.line
                        }
                        BookCover {
                            x: 0
                            y: card.modelData.book ? 0 : 8
                            width: card.modelData.book ? parent.width : parent.width - 8
                            height: card.modelData.book ? parent.height : parent.height - 8
                            source: card.modelData.cover
                            title: card.modelData.title
                            author: card.modelData.author
                        }
                    }
                    Label {
                        Layout.preferredWidth: 164
                        text: card.modelData.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Colors.text
                        font.pixelSize: 14
                    }
                    Label {
                        Layout.preferredWidth: 164
                        textFormat: Text.PlainText
                        text: !card.modelData.book ? qsTr("Open")
                              : card.modelData.downloaded ? qsTr("%1 · downloaded").arg(card.modelData.format.toUpperCase())
                              : card.modelData.format.toUpperCase()
                        elide: Text.ElideRight
                        color: card.modelData.downloaded ? theme.accent : Colors.muted
                        font.pixelSize: 12
                    }
                    Item { Layout.fillHeight: true }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        grid.currentIndex = card.index
                        grid.forceActiveFocus()
                        catalogs.openEntry(card.index)
                    }
                }
            }
        }

        Item {
            visible: catalogs.browsing && grid.count === 0 && !catalogs.busy && catalogs.error === ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            Label {
                anchors.centerIn: parent
                width: Math.min(520, parent.width)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: catalogs.searching !== "" ? qsTr("Nothing found. Try other words.")
                                                : qsTr("Nothing here to read. omareader lists only EPUB and PDF books.")
                color: Colors.muted
            }
        }

        // No catalogue yet: how to add one.
        Item {
            objectName: "catalogIntro"
            visible: catalogs.list.length === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Column {
                anchors.centerIn: parent
                width: Math.min(560, parent.width)
                spacing: 12
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Read from your own library")
                    font.family: "serif"
                    font.pixelSize: 26
                    color: Colors.text
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Add a library that offers an OPDS catalogue, such as Kavita, Calibre-Web or Komga, and read its EPUB and PDF books here. In Kavita, copy the OPDS address from your account settings (the admin turns OPDS on under Server settings). A book is downloaded once, when you open it, and reads offline after that.")
                    color: Colors.muted
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: catalogs.browsing && grid.count > 0
            text: qsTr("Enter opens · Backspace goes back · / searches · R reloads · L returns to your books")
            color: Colors.muted
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }

    CatalogDialog {
        id: addDialog
        onAdded: id => {
            catalogs.browse(id)
            grid.forceActiveFocus()
        }
    }

    Popup {
        id: removeDialog
        objectName: "removeCatalogDialog"
        modal: true
        focus: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(460, (parent ? parent.width : 460) - 48)
        padding: 24
        background: Rectangle {
            color: Colors.surface
            radius: theme.radius
            border.color: Colors.line
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 14
            focus: true
            Keys.onReturnPressed: removeDialog.accept()
            Keys.onEnterPressed: removeDialog.accept()
            Keys.onEscapePressed: removeDialog.close()
            Label {
                Layout.fillWidth: true
                text: qsTr("Forget “%1”?").arg(catalogs.currentName)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.pixelSize: 18
                color: Colors.text
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Its address and key leave the keyring. The books you downloaded from it stay in your library.")
                wrapMode: Text.Wrap
                color: Colors.muted
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button {
                    flat: true
                    text: qsTr("Cancel")
                    onClicked: removeDialog.close()
                }
                AccentButton {
                    objectName: "confirmRemoveCatalogButton"
                    text: qsTr("Forget")
                    onClicked: removeDialog.accept()
                }
            }
        }
        function accept() {
            catalogs.remove(catalogs.current)
            close()
            root.start()
        }
    }
}
