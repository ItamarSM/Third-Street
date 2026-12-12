import QtQuick
import QtQuick.Controls.Basic

// Notes and stats for the selected player. Stats count finished hands, in every session under
// the same name; each shows the share and how many chances it is based on. The line below says
// what the advice uses (shrunk toward the priors). Automatic notes (from shown hands) nudge the
// note stats; deleting one removes its nudge. Manual notes (N) are shown, never used in the math.
Panel {
    id: panel
    property var screen
    property var controller
    signal opened()
    readonly property var stats: screen.stats

    Item {
        width: parent.width
        height: title.implicitHeight
        UiText {
            id: title
            objectName: "notesTitle"
            text: panel.screen.hasHand ? panel.screen.notesTitle : "Notes and stats"
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        UiText {
            objectName: "handsSeen"
            anchors.right: parent.right
            text: panel.screen.hasHand ? panel.stats.handsText : "0 hands seen"
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
    }
    Flow {
        objectName: "statChips"
        visible: panel.screen.hasHand && panel.stats.chips.length > 0
        width: parent.width
        spacing: 8
        Repeater {
            model: panel.screen.hasHand ? panel.stats.chips : []
            Rectangle {
                required property string modelData
                implicitWidth: chip.implicitWidth + 20
                implicitHeight: chip.implicitHeight + 8
                radius: 6
                color: Theme.well
                UiText { id: chip; anchors.centerIn: parent; text: parent.modelData; wrapMode: Text.NoWrap }
            }
        }
    }
    UiText {
        objectName: "statsUsed"
        visible: panel.screen.hasHand && panel.stats.usedText !== ""
        width: parent.width
        text: panel.stats.usedText
        color: Theme.textMuted
        font.pixelSize: Theme.small
    }
    UiText {
        objectName: "notesEmpty"
        visible: !panel.screen.hasHand || panel.stats.emptyText !== ""
        width: parent.width
        text: panel.screen.hasHand ? panel.stats.emptyText : "No stats yet."
        color: Theme.textMuted
    }
    Row {
        visible: panel.screen.hasHand
        spacing: 8
        PokerButton {
            objectName: "renamePlayer"
            text: "Rename"
            fontSize: Theme.small
            onClicked: { panel.controller.openPlayerCommand("rename"); panel.opened() }
        }
        PokerButton {
            text: "Merge into…"
            fontSize: Theme.small
            onClicked: { panel.controller.openPlayerCommand("merge"); panel.opened() }
        }
        PokerButton {
            text: "Reset stats"
            fontSize: Theme.small
            onClicked: { panel.controller.openPlayerCommand("reset"); panel.opened() }
        }
    }
    Column {
        objectName: "notesList"
        visible: panel.screen.hasHand
        width: parent.width
        spacing: 6
        Repeater {
            model: panel.screen.hasHand ? panel.stats.notes : []
            Rectangle {
                required property var modelData
                objectName: "note" + modelData.id
                width: parent.width
                height: Math.max(noteText.implicitHeight, deleteButton.height) + 16
                radius: 6
                color: Theme.well
                UiText {
                    id: noteText
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - deleteButton.width - 30
                    color: Theme.textSoft
                    textFormat: Text.StyledText
                    text: "<b><font color=\"" + Theme.text + "\">" + modelData.title + "</font></b> · " + modelData.text
                          .replace(/&/g, "&amp;").replace(/</g, "&lt;")
                }
                PokerButton {
                    id: deleteButton
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Delete"
                    fontSize: Theme.small
                    Accessible.description: modelData.automatic ? "Delete note and undo its nudge" : "Delete note"
                    onClicked: { panel.controller.deleteNote(modelData.id); panel.opened() }
                }
            }
        }
        UiText {
            objectName: "notesText"
            visible: panel.stats.notesText !== ""
            width: parent.width
            text: panel.stats.notesText
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
    }
    UiText {
        id: noteError
        objectName: "noteError"
        visible: text !== ""
        width: parent.width
        color: Theme.warning
        text: ""
    }
    Row {
        width: parent.width
        spacing: 8
        TextField {
            id: noteInput
            objectName: "noteInput"
            width: parent.width - addButton.width - 8
            enabled: panel.screen.hasHand && panel.stats.canAddNote
            placeholderText: "Add a note (press N). Notes are shown, never used in the advice."
            placeholderTextColor: Theme.textMuted
            color: Theme.text
            font.pixelSize: Theme.body
            selectByMouse: true
            background: Rectangle { color: Theme.well; radius: 6; border.color: noteInput.activeFocus ? Theme.select : Theme.border }
            Accessible.name: "Add a note for " + panel.stats.playerName
            onAccepted: panel.submitNote()
            Keys.onEscapePressed: { text = ""; panel.opened() }
        }
        PokerButton {
            id: addButton
            text: "Add"
            enabled: noteInput.enabled
            onClicked: panel.submitNote()
        }
    }

    function focusNote() { if (noteInput.enabled) noteInput.forceActiveFocus() }
    function submitNote() {
        const error = panel.controller.addNote(noteInput.text)
        noteError.text = error
        if (error === "") {
            noteInput.text = ""
            panel.opened()
        }
    }
}
