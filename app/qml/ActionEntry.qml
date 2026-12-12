import QtQuick
import QtQuick.Controls.Basic

// Whose turn it is and the legal actions only. R opens raise entry: digits type the amount,
// Left and Right cycle the size chips, Enter confirms, Esc cancels. When the hand needs
// something other than a betting action, the prompt says what to enter.
Panel {
    id: panel
    property var screen
    property var controller
    readonly property var action: screen.action
    readonly property string recommended: screen.advice.state === "ready" ? screen.advice.recommended : ""
    signal done()

    UiText {
        objectName: "actionHeader"
        text: panel.action.header
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }
    UiText {
        objectName: "actionPrompt"
        visible: !panel.action.active
        width: parent.width
        text: panel.action.prompt
        color: Theme.textSoft
        font.pixelSize: 15
    }
    Row {
        visible: panel.action.active
        width: parent.width
        spacing: 8
        readonly property real buttonWidth: (width - 16) / 3
        PokerButton {
            objectName: "foldButton"
            width: parent.buttonWidth
            height: 46
            text: "Fold  F"
            fontSize: 14
            fontWeight: Font.DemiBold
            enabled: panel.action.canFold && !panel.action.raising
            primary: panel.recommended === "fold"
            onClicked: { panel.controller.fold(); panel.done() }
        }
        PokerButton {
            objectName: "callButton"
            width: parent.buttonWidth
            height: 46
            text: panel.action.checkCallText + "  C"
            fontSize: 14
            fontWeight: Font.DemiBold
            enabled: panel.action.canCheckCall && !panel.action.raising
            primary: panel.recommended === "checkcall"
            onClicked: { panel.controller.checkOrCall(); panel.done() }
        }
        PokerButton {
            objectName: "raiseButton"
            width: parent.buttonWidth
            height: 46
            text: panel.action.raising ? "Confirm  Enter" : panel.action.raiseText + "  R"
            fontSize: 14
            fontWeight: Font.DemiBold
            enabled: panel.action.canRaise
            primary: panel.recommended === "raise" || panel.action.raising
            onClicked: { panel.controller.raise(); panel.done() }
        }
    }
    Flow {
        visible: panel.action.active && panel.action.canRaise
        width: parent.width
        spacing: 6
        Accessible.role: Accessible.Grouping
        Accessible.name: "Raise size"
        Repeater {
            model: panel.action.chips
            PokerButton {
                required property var modelData
                required property int index
                text: modelData.text
                fontSize: Theme.small
                outlined: modelData.selected
                onClicked: {
                    if (!panel.action.raising) panel.controller.raise()
                    panel.controller.selectChip(index)
                    panel.done()
                }
            }
        }
    }
    Row {
        visible: panel.action.active
        width: parent.width
        spacing: 8
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            text: panel.action.amountLabel
            color: Theme.textSoft
            wrapMode: Text.NoWrap
        }
        TextField {
            id: amountField
            objectName: "amountField"
            width: 90
            enabled: panel.action.raising
            text: panel.action.amountText
            placeholderText: "R"
            placeholderTextColor: Theme.textDisabled
            color: Theme.text
            font.pixelSize: 14
            inputMethodHints: Qt.ImhDigitsOnly
            validator: RegularExpressionValidator { regularExpression: /[0-9]{0,12}/ }
            background: Rectangle { color: Theme.well; radius: 6; border.color: amountField.activeFocus ? Theme.select : Theme.border }
            Accessible.name: panel.action.amountLabel
            onTextEdited: panel.controller.setAmountText(text)
            onAccepted: { panel.controller.confirm(); panel.done() }
            Keys.onEscapePressed: { panel.controller.escape(); panel.done() }
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - amountField.width - 80
            text: panel.action.hint
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
    }
    UiText {
        objectName: "inputMessage"
        visible: panel.screen.message !== ""
        width: parent.width
        text: panel.screen.message
        color: Theme.warning
    }
}
