import QtQuick

// Every event of the hand as a chip. Events the engine changed to fit are marked "fixed"; the
// first illegal event is outlined in red and marked. Undo last removes the newest event.
Panel {
    id: panel
    property var screen
    signal undo()
    spacing: 8

    Item {
        width: parent.width
        height: Math.max(title.implicitHeight, hint.implicitHeight)
        UiText {
            id: title
            text: panel.screen.hasHand ? panel.screen.timelineTitle : "Hand timeline"
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        UiText {
            id: hint
            anchors.right: parent.right
            text: "Undo with Ctrl+Z. Advice recomputes after every change."
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
    }

    Flow {
        objectName: "timeline"
        width: parent.width
        spacing: 6
        Repeater {
            model: panel.screen.timeline
            Rectangle {
                required property var modelData
                implicitWidth: chipText.implicitWidth + 20
                implicitHeight: chipText.implicitHeight + 12
                radius: 6
                color: Theme.well
                border.width: modelData.conflict ? 2 : 1
                border.color: modelData.conflict ? Theme.danger : Theme.border
                opacity: modelData.notApplied && !modelData.conflict ? 0.6 : 1
                Accessible.name: chipText.text
                UiText {
                    id: chipText
                    anchors.centerIn: parent
                    wrapMode: Text.NoWrap
                    font.pixelSize: Theme.small
                    color: Theme.textSoft
                    text: modelData.text + (modelData.adjusted ? "  (fixed: was “" + modelData.originalText + "”)" : "")
                          + (modelData.conflict ? "  (illegal: fix this)" : "")
                }
            }
        }
        UiText {
            visible: panel.screen.action.active
            topPadding: 6
            leftPadding: 4
            text: panel.screen.action.actor + ": to act"
            color: Theme.accent
            font.pixelSize: Theme.small
            font.weight: Font.DemiBold
        }
    }

    Row {
        spacing: 8
        PokerButton {
            objectName: "undoButton"
            text: "Undo last"
            fontSize: Theme.small
            enabled: panel.screen.timeline.length > 0
            onClicked: panel.undo()
        }
        PokerButton {
            text: "Edit selected step"
            fontSize: Theme.small
            enabled: false
            Accessible.description: "Not available yet"
        }
    }
}
