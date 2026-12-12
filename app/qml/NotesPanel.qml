import QtQuick
import QtQuick.Controls.Basic

// Notes and stats for the selected player. The opponent model is not built yet, so this shows an
// empty state: no numbers are made up.
Panel {
    id: panel
    property var screen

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
            anchors.right: parent.right
            text: "0 hands seen"
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
    }
    UiText {
        objectName: "notesEmpty"
        width: parent.width
        text: "No stats or notes yet. Stats (VPIP, PFR, 3-bet) and automatic notes will appear here once the opponent model is built."
        color: Theme.textMuted
    }
    Row {
        width: parent.width
        spacing: 8
        TextField {
            width: parent.width - addButton.width - 8
            enabled: false
            placeholderText: "Notes are not available yet"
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
