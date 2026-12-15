import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Omareader

// The open book: the chapter as one scrolling column, the narration controls
// along the bottom, contents and settings in side panels.
FocusScope {
    id: root

    // Main owns the export dialog, so its progress shows from the library too.
    signal exportRequested()
    signal statsRequested()
    // Send the book to the pre-processing server, or pair one first.
    signal serverRequested()

    // The view keeps the spoken word in sight until the user scrolls away.
    property bool following: true
    // After going to a search match the reading place is the match, not
    // the paragraph that scrolling there leaves at the top, for as long as
    // the match's paragraph is in view.
    property bool holdPlace: false
    property int heldParagraph: -1
    // Reading keys step aside while a panel or the note has the keyboard.
    readonly property bool keysEnabled: visible && !contents.opened && !settings.opened && !noteEditor.opened
                                       && !pronunciationEditor.opened
    // Focus mode holds the spoken line at one height and scrolls the text
    // under it, instead of jumping when the voice nears the edge.
    readonly property bool steady: reader.focusMode && reader.steadyLine
    readonly property real readingLine: 0.33
    // In focus mode the bars step out of sight while the voice plays, and
    // come back for a while on any mouse movement or key.
    property bool awake: true
    readonly property bool controlsHidden: reader.focusMode && reader.hideControls && !root.awake
                                           && (narrator.state === Narrator.Playing || rsvp.running)
                                           && !contents.opened && !settings.opened
    // Whether a panel, card, menu or search mark is up, which Esc puts away
    // before it leaves RSVP.
    readonly property bool panelsOpen: card.opened || contents.opened || settings.opened || noteEditor.opened
                                       || pronunciationEditor.opened || selectionMenu.opened
                                       || reader.match.chapter !== undefined

    function wake() {
        // Moving the mouse or pressing a key is reading time.
        stats.noteActivity()
        root.awake = true
        idle.restart()
    }

    Timer {
        id: idle
        interval: 2500
        onTriggered: root.awake = false
    }

    // Only a real movement counts: Qt Quick also sends hover events when the
    // text scrolls under a still mouse.
    HoverHandler {
        id: pointer
        property point last
        onPointChanged: {
            const p = point.scenePosition
            if (Math.abs(p.x - last.x) + Math.abs(p.y - last.y) > 2) {
                last = p
                root.wake()
            }
        }
    }
    Keys.onShortcutOverride: event => {
        root.wake()
        event.accepted = false
    }
    Keys.onPressed: event => {
        root.wake()
        event.accepted = false
    }

    // Esc: what is open closes first, then RSVP gives way to the page.
    function handleEscape() {
        if (rsvp.active && !root.panelsOpen)
            rsvp.active = false
        else
            root.closePanels()
    }

    // Pauses whatever is reading, for a card or an editor to open over it;
    // true when something was.
    function pauseReading() {
        if (narrator.state === Narrator.Playing || narrator.state === Narrator.Preparing) {
            narrator.pause()
            return true
        }
        if (rsvp.running) {
            rsvp.pause()
            return true
        }
        return false
    }

    // Goes on reading after pauseReading(): the silent clock in RSVP, the voice otherwise.
    function resumeReading() {
        if (rsvp.active && !rsvp.aloud)
            rsvp.play()
        else if (narrator.state === Narrator.Paused)
            narrator.resume()
    }

    // Looks up the word RSVP shows, in a card beside the flash.
    function lookUpFlash() {
        const word = rsvp.word
        if (word === "")
            return
        card.wordRect = rsvpView.flashRect(page)
        if (root.pauseReading())
            card.resumeOnClose = true
        resume.stop()
        card.openedAt = list.contentY
        lookup.lookUp(word)
        card.open()
    }

    // Back on the page after RSVP: the last word flashed in view, a third
    // of the way down, and the reading place kept there.
    function revealFlash() {
        const paragraph = rsvp.paragraph
        if (paragraph < 0)
            return
        root.following = !narrator.active
        list.positionViewAtIndex(paragraph, ListView.Beginning)
        const item = list.itemAtIndex(paragraph)
        if (item) {
            const y = item.y + item.rectFor(Math.max(0, rsvp.start)).y
            const maxY = list.originY + Math.max(0, list.contentHeight - list.height)
            list.contentY = Math.max(list.originY, Math.min(maxY, y - list.height * 0.3))
        }
        root.holdPlace = true
        root.heldParagraph = paragraph
    }

    function closePanels() {
        reader.hideMatch()
        card.close()
        contents.close()
        settings.close()
        noteEditor.close()
        pronunciationEditor.close()
        selectionMenu.close()
        list.clearSelection()
    }

    // Looks up the word at a character of a paragraph on screen, in a card
    // beside it. The voice pauses while the card is open and goes on when
    // it closes.
    function lookUpAt(paragraph, position) {
        const word = lookup.wordAt(paragraph.modelData.text, position)
        if (word.text === undefined)
            return
        const start = paragraph.rectFor(word.start)
        const end = paragraph.rectFor(word.start + word.length)
        const at = paragraph.mapToItem(page, start.x, start.y)
        card.wordRect = Qt.rect(at.x, at.y, end.y === start.y ? Math.max(4, end.x - start.x) : 16, start.height)
        if (root.pauseReading())
            card.resumeOnClose = true
        resume.stop()
        scroll.stop()
        card.openedAt = list.contentY
        lookup.lookUp(word.text)
        card.open()
    }

    // The word being read, or else the word under the mouse, as the
    // paragraph on screen and a character in it; null when there is neither.
    function wordInFocus() {
        if (narrator.active && narrator.chapter === reader.chapter && narrator.paragraph >= 0
                && narrator.wordStart >= 0) {
            const spoken = list.itemAtIndex(narrator.paragraph)
            if (spoken)
                return { paragraph: spoken, position: narrator.wordStart }
        }
        if (!pointer.hovered)
            return null
        const p = list.mapFromItem(null, pointer.last.x, pointer.last.y)
        const item = list.itemAtIndex(list.indexAt(p.x + list.contentX, p.y + list.contentY))
        if (!item)
            return null
        const local = item.mapFromItem(null, pointer.last.x, pointer.last.y)
        return { paragraph: item, position: item.positionAt(local.x, local.y) }
    }

    // D: looks up the word being read, or else the word under the mouse.
    function lookUpWord() {
        if (card.opened) {
            card.close()
            return
        }
        if (rsvp.active) {
            root.lookUpFlash()
            return
        }
        const target = root.wordInFocus()
        if (target)
            root.lookUpAt(target.paragraph, target.position)
    }

    // Opens the pronunciation of a word or phrase, pausing the voice until
    // it closes.
    function pronounce(text, resume) {
        let resumeOnClose = resume === true
        if (root.pauseReading())
            resumeOnClose = true
        pronunciationEditor.resumeOnClose = resumeOnClose
        pronunciationEditor.edit(text)
    }

    // P: how the word being read, or else the word under the mouse, is said.
    function pronounceWord() {
        if (card.opened) {
            card.pronounceRequested(lookup.word)
            return
        }
        if (rsvp.active) {
            root.pronounce(rsvp.word)
            return
        }
        const target = root.wordInFocus()
        const word = target ? lookup.wordAt(target.paragraph.modelData.text, target.position) : ({})
        root.pronounce(word.text !== undefined ? word.text : "")
    }

    function scrollBy(amount) {
        root.holdPlace = false
        scroll.stop()
        const maxY = list.originY + Math.max(0, list.contentHeight - list.height)
        list.contentY = Math.max(list.originY, Math.min(maxY, list.contentY + amount))
        if (narrator.active)
            root.following = false
    }

    function reveal() {
        if (!narrator.active || narrator.chapter !== reader.chapter || narrator.paragraph < 0)
            return
        const item = list.itemAtIndex(narrator.paragraph)
        if (!item) {
            list.positionViewAtIndex(narrator.paragraph, ListView.Center)
            return
        }
        const position = narrator.wordStart >= 0 ? narrator.wordStart : narrator.sentenceStart
        const r = item.rectFor(position)
        const y = item.y + r.y
        const top = list.contentY
        const maxY = list.originY + Math.max(0, list.contentHeight - list.height)
        if (root.steady) {
            // Every word asks; only a new line moves the text.
            const to = Math.max(list.originY, Math.min(maxY, y - list.height * root.readingLine))
            if (Math.abs((scroll.running ? scroll.to : list.contentY) - to) >= 1) {
                scroll.to = to
                scroll.restart()
            }
        } else if (y < top + list.height * 0.12 || y + r.height > top + list.height * 0.72) {
            scroll.to = Math.max(list.originY, Math.min(maxY, y - list.height * 0.3))
            scroll.restart()
        }
    }

    // Brings the search match into view: its paragraph at the top, or the
    // match a third of the way down when it is further into a long one.
    function revealMatch() {
        const match = reader.match
        if (match.chapter !== reader.chapter)
            return
        let item = list.itemAtIndex(match.paragraph)
        if (!item) {
            list.positionViewAtIndex(match.paragraph, ListView.Beginning)
            item = list.itemAtIndex(match.paragraph)
            if (!item)
                return
        }
        const r = item.rectFor(match.start)
        const y = item.y + r.y
        if (y < list.contentY || y + r.height > list.contentY + list.height * 0.8) {
            const maxY = list.originY + Math.max(0, list.contentHeight - list.height)
            list.contentY = Math.max(list.originY, Math.min(maxY, y - list.height * 0.3))
        }
    }

    function follow() {
        root.following = true
        root.reveal()
    }

    Connections {
        target: narrator
        function onWordChanged() {
            if (root.following)
                root.reveal()
        }
        function onStateChanged() {
            // Pausing or playing by hand while the card is open settles it.
            if (card.opened && narrator.state !== Narrator.Paused)
                card.resumeOnClose = false
            if (narrator.state === Narrator.Preparing) {
                root.following = true
                // The voice's own highlight takes over from the match's.
                reader.hideMatch()
            }
            if (narrator.state === Narrator.Playing)
                root.wake()
        }
    }

    Connections {
        target: rsvp
        function onActiveChanged() {
            card.close()
            if (!rsvp.active)
                Qt.callLater(root.revealFlash)
        }
        function onRunningChanged() {
            if (rsvp.running)
                root.wake()
        }
    }

    Connections {
        target: reader
        function onFocusChanged() {
            root.wake()
            if (root.following)
                root.reveal()
        }
    }

    Connections {
        target: reader
        function onBookChanged() {
            card.close()
        }
    }

    Connections {
        target: reader
        function onMatchChanged() {
            if (reader.match.chapter === undefined)
                return
            root.holdPlace = true
            root.heldParagraph = reader.match.paragraph
            Qt.callLater(root.revealMatch)
        }
    }

    Connections {
        target: reader
        function onChapterChanged() {
            root.holdPlace = false
            card.close()
            list.clearSelection()
            selectionMenu.close()
            Qt.callLater(() => {
                list.positionViewAtIndex(Math.max(0, reader.anchorParagraph), ListView.Beginning)
                if (root.following)
                    root.reveal()
            })
        }
    }

    // In RSVP the reading keys act on the flash: Space on its clock, the
    // arrows step through it, and the speed is its rate unless the voice reads.
    Shortcut { sequence: "Space"; enabled: root.keysEnabled; onActivated: rsvp.active ? rsvp.toggle() : reader.togglePlay() }
    Shortcut { sequence: "Return"; enabled: root.keysEnabled; onActivated: rsvp.active ? rsvp.toggle() : reader.togglePlay() }
    Shortcut { sequences: ["Down", "J"]; enabled: root.keysEnabled; onActivated: rsvp.active ? rsvp.step(1) : root.scrollBy(80) }
    Shortcut { sequences: ["Up", "K"]; enabled: root.keysEnabled; onActivated: rsvp.active ? rsvp.step(-1) : root.scrollBy(-80) }
    Shortcut { sequence: "PgDown"; enabled: root.keysEnabled && !rsvp.active; onActivated: root.scrollBy(list.height * 0.9) }
    Shortcut { sequence: "PgUp"; enabled: root.keysEnabled && !rsvp.active; onActivated: root.scrollBy(-list.height * 0.9) }
    Shortcut { sequence: "Home"; enabled: root.keysEnabled && !rsvp.active; onActivated: { root.holdPlace = false; root.following = !narrator.active; list.positionViewAtBeginning() } }
    Shortcut { sequence: "End"; enabled: root.keysEnabled && !rsvp.active; onActivated: { root.holdPlace = false; root.following = !narrator.active; list.positionViewAtEnd() } }
    Shortcut { sequences: ["Right", "L"]; enabled: root.keysEnabled; onActivated: reader.nextChapter() }
    Shortcut { sequences: ["Left", "H"]; enabled: root.keysEnabled; onActivated: reader.previousChapter() }
    Shortcut { sequence: "."; enabled: root.keysEnabled; onActivated: rsvp.active ? rsvp.skip(1) : narrator.skip(1) }
    Shortcut { sequence: ","; enabled: root.keysEnabled; onActivated: rsvp.active ? rsvp.skip(-1) : narrator.skip(-1) }
    Shortcut {
        sequence: "]"
        enabled: root.keysEnabled
        onActivated: { if (rsvp.active && !rsvp.aloud) rsvp.wpm = rsvp.wpm + 25; else narrator.speed = narrator.speed + 0.1 }
    }
    Shortcut {
        sequence: "["
        enabled: root.keysEnabled
        onActivated: { if (rsvp.active && !rsvp.aloud) rsvp.wpm = rsvp.wpm - 25; else narrator.speed = narrator.speed - 0.1 }
    }
    Shortcut {
        sequences: ["=", "+", StandardKey.ZoomIn]
        enabled: root.keysEnabled
        onActivated: { if (rsvp.active) rsvp.fontSize = rsvp.fontSize + 4; else reader.fontSize = reader.fontSize + 1 }
    }
    Shortcut {
        sequences: ["-", StandardKey.ZoomOut]
        enabled: root.keysEnabled
        onActivated: { if (rsvp.active) rsvp.fontSize = rsvp.fontSize - 4; else reader.fontSize = reader.fontSize - 1 }
    }
    Shortcut { sequence: "R"; enabled: root.keysEnabled; onActivated: rsvp.active = !rsvp.active }
    Shortcut { sequence: "F"; enabled: root.keysEnabled; onActivated: root.follow() }
    Shortcut { sequence: "S"; enabled: root.keysEnabled; onActivated: { narrator.stop(); rsvp.pause() } }
    Shortcut { sequence: "C"; enabled: root.keysEnabled; onActivated: narrationBar.openSleepMenu() }
    Shortcut { sequence: "Z"; enabled: root.keysEnabled; onActivated: reader.focusMode = !reader.focusMode }
    Shortcut { sequence: "D"; enabled: root.keysEnabled; onActivated: root.lookUpWord() }
    Shortcut { sequence: "P"; enabled: root.keysEnabled; onActivated: root.pronounceWord() }
    Shortcut { sequence: "M"; enabled: root.keysEnabled; onActivated: reader.toggleBookmark() }
    Shortcut { sequence: "T"; enabled: root.visible && !settings.opened && !noteEditor.opened && !pronunciationEditor.opened; onActivated: contents.toggle(0) }
    Shortcut { sequence: "N"; enabled: root.visible && !settings.opened && !noteEditor.opened && !pronunciationEditor.opened; onActivated: contents.toggle(1) }
    Shortcut { sequences: ["/", StandardKey.Find]; enabled: root.visible && !settings.opened && !noteEditor.opened && !pronunciationEditor.opened; onActivated: contents.toggle(2) }
    // With nothing searched yet, they open the search instead.
    Shortcut {
        sequences: ["F3", "Ctrl+G"]
        enabled: root.keysEnabled
        onActivated: reader.searchCount > 0 ? reader.nextMatch() : contents.toggle(2)
    }
    Shortcut {
        sequences: ["Shift+F3", "Ctrl+Shift+G"]
        enabled: root.keysEnabled
        onActivated: reader.searchCount > 0 ? reader.previousMatch() : contents.toggle(2)
    }
    Shortcut { sequence: "Ctrl+,"; enabled: root.visible && !contents.opened && !noteEditor.opened && !pronunciationEditor.opened; onActivated: settings.opened ? settings.close() : settings.open() }
    Shortcut { sequence: "A"; enabled: root.visible && !contents.opened && !noteEditor.opened && !pronunciationEditor.opened; onActivated: settings.opened ? settings.close() : settings.open() }
    Shortcut { sequence: "E"; enabled: root.keysEnabled; onActivated: root.exportRequested() }
    Shortcut { sequence: "I"; enabled: root.keysEnabled; onActivated: root.statsRequested() }
    Shortcut { sequences: ["Backspace", "B"]; enabled: root.keysEnabled; onActivated: { root.closePanels(); reader.closeBook() } }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Title bar: back to the library, the book and chapter, the panels.
        Rectangle {
            objectName: "titleBar"
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            color: Colors.background
            // Hidden bars keep their place, so the text never moves when they go.
            opacity: root.controlsHidden ? 0 : 1
            // Hidden, they take no hover, so no tooltip stays behind.
            enabled: !root.controlsHidden
            Behavior on opacity { NumberAnimation { duration: 300 } }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 4
                ToolButton {
                    text: "‹"
                    font.pixelSize: 22
                    onClicked: reader.closeBook()
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: qsTr("Library (B)")
                }
                ToolButton {
                    text: "☰"
                    onClicked: contents.toggle(0)
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: qsTr("Contents (T)")
                }
                ToolButton {
                    objectName: "searchButton"
                    onClicked: contents.toggle(2)
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: qsTr("Search the book (/)")
                    SearchIcon {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        color: Colors.text
                    }
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: reader.chapterTitle !== "" && reader.chapterTitle !== reader.title
                          ? qsTr("%1 · %2").arg(reader.title).arg(reader.chapterTitle) : reader.title
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Colors.muted
                    font.pixelSize: 13
                }
                // The ribbon is drawn over the button, not as its content,
                // which Material would push off centre.
                ToolButton {
                    objectName: "bookmarkButton"
                    onClicked: reader.toggleBookmark()
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: reader.bookmarked ? qsTr("Remove the bookmark (M)") : qsTr("Bookmark this place (M)")
                    BookmarkIcon {
                        anchors.centerIn: parent
                        width: 12
                        height: 16
                        filled: reader.bookmarked
                        color: reader.bookmarked ? theme.accent : Colors.text
                    }
                }
                ToolButton {
                    text: exporter.running ? qsTr("%1%").arg(Math.floor(exporter.progress * 100)) : "⤓"
                    font.pixelSize: exporter.running ? 12 : 18
                    onClicked: root.exportRequested()
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: qsTr("Export as audio (E)")
                }
                ToolButton {
                    id: serverButton
                    objectName: "serverButton"
                    readonly property var progress: server.revision >= 0 ? server.progress(reader.path) : ({})
                    readonly property bool working: progress.state === "working" || progress.state === "sending"
                    onClicked: root.serverRequested()
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: !server.paired ? qsTr("Pre-process books on a server of yours")
                                  : serverButton.progress.state === "none" ? qsTr("Pre-process this book on %1").arg(server.name)
                                  : serverButton.working ? qsTr("On %1: %2.").arg(server.name).arg(serverButton.progress.text)
                                  : qsTr("On %1: %2. Press to send it again.").arg(server.name).arg(serverButton.progress.text)
                    // At work, the button shows how far the server has got,
                    // as the export button does.
                    ServerIcon {
                        anchors.centerIn: parent
                        visible: !serverButton.working
                        width: 15
                        height: 14
                        color: Colors.text
                    }
                    Label {
                        objectName: "serverButtonPercent"
                        anchors.centerIn: parent
                        visible: serverButton.working
                        text: serverButton.progress.percent || ""
                        textFormat: Text.PlainText
                        color: theme.accent
                        font.pixelSize: 12
                    }
                }
                ToolButton {
                    objectName: "statsButton"
                    onClicked: root.statsRequested()
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: qsTr("Reading statistics (I)")
                    StatsIcon {
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        color: Colors.text
                    }
                }
                ToolButton {
                    objectName: "rsvpButton"
                    text: "RSVP"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    highlighted: rsvp.active
                    onClicked: rsvp.active = !rsvp.active
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: rsvp.active ? qsTr("RSVP is on (R)") : qsTr("RSVP: one word at a time (R)")
                }
                ToolButton {
                    objectName: "focusButton"
                    text: "◎"
                    font.pixelSize: 18
                    highlighted: reader.focusMode
                    onClicked: reader.focusMode = !reader.focusMode
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: reader.focusMode ? qsTr("Focus mode is on (Z)") : qsTr("Focus mode (Z)")
                }
                ToolButton {
                    text: "Aa"
                    onClicked: settings.open()
                    ToolTip.visible: hovered && enabled
                    ToolTip.text: qsTr("Voice and appearance (A)")
                }
            }
        }

        Item {
            id: page
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: list
                objectName: "chapterList"
                // RSVP takes the page's place; the page stays where it was.
                visible: !rsvp.active
                // A paragraph asks for the word at a character to be looked up.
                signal lookUpRequested(Item paragraph, int position)
                onLookUpRequested: (paragraph, position) => root.lookUpAt(paragraph, position)
                anchors.fill: parent
                clip: true
                model: reader.paragraphs
                cacheBuffer: 2400
                boundsBehavior: Flickable.StopAtBounds
                header: Item { height: 32; width: 1 }
                footer: Item {
                    width: list.width
                    height: 160
                    Button {
                        anchors.centerIn: parent
                        visible: reader.chapter + 1 < reader.chapterCount
                        flat: true
                        text: qsTr("Next chapter →")
                        onClicked: reader.nextChapter()
                    }
                }
                delegate: BookParagraph {}
                ScrollBar.vertical: ScrollBar {}

                // A selection made by dragging over the text: where the drag
                // started and where the pointer is now, as a paragraph and a
                // character in it, and the same put in reading order and
                // widened to whole words, as a highlight of it would be.
                property int anchorParagraph: -1
                property int anchorOffset: -1
                property int pointerParagraph: -1
                property int pointerOffset: -1
                readonly property bool pointerAfter: pointerParagraph > anchorParagraph
                                                     || (pointerParagraph === anchorParagraph && pointerOffset >= anchorOffset)
                readonly property int selectionStartParagraph: pointerAfter ? anchorParagraph : pointerParagraph
                readonly property int selectionStart: annotations.wordEdge(selectionStartParagraph,
                                                                           pointerAfter ? anchorOffset : pointerOffset, false)
                readonly property int selectionEndParagraph: pointerAfter ? pointerParagraph : anchorParagraph
                readonly property int selectionEnd: annotations.wordEdge(selectionEndParagraph,
                                                                         pointerAfter ? pointerOffset : anchorOffset, true)
                readonly property bool hasSelection: anchorParagraph >= 0 && pointerParagraph >= 0
                                                     && (anchorParagraph !== pointerParagraph || anchorOffset !== pointerOffset)
                // Whether the mouse is still held, and where it is in the list.
                property bool selecting: false
                property point dragPoint

                signal highlightClicked(string id)
                onHighlightClicked: id => noteEditor.edit(id)

                function clearSelection() {
                    selecting = false
                    anchorParagraph = anchorOffset = pointerParagraph = pointerOffset = -1
                }
                function beginSelection(paragraph, offset) {
                    selectionMenu.close()
                    clearSelection()
                    anchorParagraph = paragraph
                    anchorOffset = offset
                }
                function dragSelection(x, y) {
                    selecting = true
                    dragPoint = Qt.point(x, y)
                    extendSelection()
                }
                // Moves the selection's end to the character under the pointer;
                // past the text it takes the chapter's start or end.
                function extendSelection() {
                    if (anchorParagraph < 0 || count === 0)
                        return
                    const y = Math.max(0, Math.min(height - 1, dragPoint.y))
                    const index = indexAt(width / 2, contentY + y)
                    if (index < 0) {
                        const first = itemAtIndex(0)
                        if (first && contentY + y < first.y) {
                            pointerParagraph = 0
                            pointerOffset = 0
                        } else {
                            pointerParagraph = count - 1
                            pointerOffset = reader.paragraphs[count - 1].text.length
                        }
                        return
                    }
                    const item = itemAtIndex(index)
                    if (!item)
                        return
                    const p = item.mapFromItem(list, dragPoint.x, y)
                    pointerParagraph = index
                    pointerOffset = item.positionAt(p.x, p.y)
                }
                function finishSelection() {
                    if (!selecting)
                        return
                    selecting = false
                    if (hasSelection)
                        selectionMenu.show(mapToItem(root, dragPoint.x, dragPoint.y))
                    else
                        clearSelection()
                }

                // Dragging past the top or bottom scrolls on, so a selection
                // can run longer than the window.
                Timer {
                    interval: 30
                    repeat: true
                    running: list.selecting && (list.dragPoint.y < 24 || list.dragPoint.y > list.height - 24)
                    onTriggered: {
                        const maxY = list.originY + Math.max(0, list.contentHeight - list.height)
                        const step = list.dragPoint.y < 24 ? -16 : 16
                        list.contentY = Math.max(list.originY, Math.min(maxY, list.contentY + step))
                        list.extendSelection()
                    }
                }

                onMovementStarted: {
                    root.holdPlace = false
                    if (narrator.active)
                        root.following = false
                }
                onContentYChanged: {
                    visibleTimer.restart()
                    // The card belongs beside its word, so scrolling closes it.
                    if (card.opened && Math.abs(list.contentY - card.openedAt) > 2)
                        card.close()
                }

                NumberAnimation {
                    id: scroll
                    target: list
                    property: "contentY"
                    duration: root.steady ? 420 : 260
                    easing.type: root.steady ? Easing.InOutSine : Easing.OutCubic
                }
            }

            // The paragraph at the top is the reading position while nothing is read aloud.
            Timer {
                id: visibleTimer
                interval: 400
                onTriggered: {
                    // RSVP moves the reading place itself.
                    if (rsvp.active)
                        return
                    // However the view got away from the match (a key, the
                    // wheel, the scroll bar), the place follows it again.
                    if (root.holdPlace) {
                        const held = list.itemAtIndex(root.heldParagraph)
                        if (held && held.y + held.height > list.contentY && held.y < list.contentY + list.height)
                            return
                        root.holdPlace = false
                    }
                    const index = list.indexAt(list.width / 2, list.contentY + 40)
                    if (index >= 0)
                        reader.setVisibleParagraph(index)
                }
            }

            RsvpView {
                id: rsvpView
                anchors.fill: parent
                visible: rsvp.active
            }

            // The word being looked up, outlined while its card is open.
            Rectangle {
                objectName: "lookedUpWord"
                visible: card.opened
                x: card.wordRect.x - 3
                y: card.wordRect.y - 1
                width: card.wordRect.width + 6
                height: card.wordRect.height + 2
                radius: 4
                color: Qt.alpha(theme.accent, 0.16)
                border.color: theme.accent
                border.width: 1.5
            }

            WordCard {
                id: card
                parent: page
                // Where the list was when the card opened, and whether the
                // voice was paused for it.
                property real openedAt: 0
                property bool resumeOnClose: false
                // The voice stays paused for the pronunciation, and goes on
                // when that closes instead.
                onPronounceRequested: word => {
                    const resume = card.resumeOnClose
                    card.resumeOnClose = false
                    card.close()
                    root.pronounce(word, resume)
                }
                onClosed: {
                    lookup.clear()
                    // A right-click on another word closes the card on the
                    // press and opens it again on the release; wait for that
                    // before the voice goes on.
                    if (resumeOnClose)
                        resume.restart()
                }
            }

            Timer {
                id: resume
                interval: 250
                onTriggered: {
                    card.resumeOnClose = false
                    root.resumeReading()
                }
            }

            AccentButton {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                visible: narrator.active && !root.following && !rsvp.active
                text: qsTr("Back to the voice (F)")
                onClicked: root.follow()
            }
        }

        NarrationBar {
            id: narrationBar
            objectName: "narrationBar"
            Layout.fillWidth: true
            opacity: root.controlsHidden ? 0 : 1
            // Hidden, they take no hover, so no tooltip stays behind.
            enabled: !root.controlsHidden
            Behavior on opacity { NumberAnimation { duration: 300 } }
        }
    }

    // What to do with a selection, beside where the drag ended.
    Popup {
        id: selectionMenu
        objectName: "selectionMenu"
        padding: 4
        closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: Colors.raised
            radius: Math.min(8, theme.radius)
            border.color: Colors.line
        }

        // Kept while the menu acts on it; otherwise closing lets it go.
        property bool acting: false

        function show(point) {
            x = Math.max(8, Math.min(root.width - width - 8, point.x - width / 2))
            y = point.y + height + 24 < root.height ? point.y + 16 : point.y - height - 16
            open()
        }
        function act(action) {
            acting = true
            close()
            acting = false
            const sp = list.selectionStartParagraph, s = list.selectionStart
            const ep = list.selectionEndParagraph, e = list.selectionEnd
            list.clearSelection()
            if (action === "highlight") {
                annotations.addHighlight(sp, s, ep, e)
            } else if (action === "note") {
                const id = annotations.addHighlight(sp, s, ep, e)
                if (id !== "")
                    noteEditor.edit(id)
            } else if (action === "copy") {
                reader.copyPassage(sp, s, ep, e)
            } else if (action === "read") {
                reader.readFrom(sp, s)
            } else if (action === "pronounce") {
                root.pronounce(reader.passage(sp, s, ep, e))
            }
        }
        onAboutToHide: if (!acting) list.clearSelection()

        contentItem: Row {
            spacing: 0
            Button { objectName: "highlightSelection"; flat: true; text: qsTr("Highlight"); onClicked: selectionMenu.act("highlight") }
            Button { objectName: "noteSelection"; flat: true; text: qsTr("Add a note"); onClicked: selectionMenu.act("note") }
            Button { flat: true; text: qsTr("Copy"); onClicked: selectionMenu.act("copy") }
            Button { flat: true; text: qsTr("Read aloud"); onClicked: selectionMenu.act("read") }
            Button { objectName: "pronounceSelection"; flat: true; text: qsTr("Pronunciation"); onClicked: selectionMenu.act("pronounce") }
        }
    }

    NoteEditor {
        id: noteEditor
    }

    PronunciationEditor {
        id: pronunciationEditor
        // Above the voice panel, which it can open from.
        z: 2
    }

    ContentsPanel {
        id: contents
        height: root.height
    }

    SettingsPanel {
        id: settings
        objectName: "settingsPanel"
        height: root.height
        pronunciationEditor: pronunciationEditor
    }
}
