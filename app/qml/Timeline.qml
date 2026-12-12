import QtQuick

// Every event of the hand as a chip. Select a step (click, or Left and Right) to edit, insert
// before or delete it; each opens the edit dialog with a preview. Events the engine changed to
// fit are marked "fixed"; the first illegal event is outlined in red. Undo last removes the
// newest event.
Panel {
    id: panel
    property var screen
    property var controller
    signal undo()
    signal acted()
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
            text: "Select a step to change it. Advice recomputes after every change."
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
                required property int index
                objectName: "step" + index
                implicitWidth: chipText.implicitWidth + 20
                implicitHeight: chipText.implicitHeight + 12
                radius: 6
                color: Theme.well
                // The selected step is blue and thicker, so it is not shown by colour alone.
                border.width: modelData.conflict || modelData.selected ? 2 : 1
                border.color: modelData.selected ? Theme.select : modelData.conflict ? Theme.danger : Theme.border
                Accessible.role: Accessible.Button
                MouseArea {
                    anchors.fill: parent
                    onClicked: { panel.controller.selectStep(index); panel.acted() }
                    onDoubleClicked: { panel.controller.editStep(index); panel.acted() }
                }
                opacity: modelData.notApplied && !modelData.conflict ? 0.6 : 1
                Accessible.name: chipText.text
                UiText {
                    id: chipText
                    anchors.centerIn: parent
                    wrapMode: Text.NoWrap
                    font.pixelSize: Theme.small
                    color: modelData.selected ? Theme.text : Theme.textSoft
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
            objectName: "editButton"
            text: "Edit selected step  E"
            fontSize: Theme.small
            enabled: panel.screen.selectedStep >= 0
            onClicked: { panel.controller.editStep(-1); panel.acted() }
        }
        PokerButton {
            text: "Insert before  I"
            fontSize: Theme.small
            enabled: panel.screen.selectedStep >= 0
            onClicked: { panel.controller.insertBefore(-1); panel.acted() }
        }
        PokerButton {
            text: "Delete step  Del"
            fontSize: Theme.small
            enabled: panel.screen.selectedStep >= 0
            onClicked: { panel.controller.deleteStep(-1); panel.acted() }
        }
    }
}
