import QtQuick
import QtQuick.Controls.Basic

// Notes and stats for the selected player. Stats count finished hands, in every session under
// the same name; each shows the share and how many chances it is based on. The line below says
// what the advice uses (shrunk toward the priors). Automatic and manual notes arrive in M8b.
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
    Row {
        width: parent.width
        spacing: 8
        TextField {
            width: parent.width - addButton.width - 8
            enabled: false
            placeholderText: "Notes arrive with automatic notes (M8b)"
            placeholderTextColor: Theme.textDisabled
            color: Theme.text
            font.pixelSize: Theme.body
            background: Rectangle { color: Theme.well; radius: 6; border.color: Theme.border }
            Accessible.name: "Add a note"
        }
        PokerButton {
            id: addButton
            text: "Add"
            enabled: false
        }
    }
}
