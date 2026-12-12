import QtQuick

// One seat around the table: name, position, stack, last action; hero's cards. Hero is outlined
// in green, the inspected (selected) opponent in blue. Folded seats are greyed.
Rectangle {
    id: card
    property var seat
    signal clicked()

    readonly property bool dim: seat.folded || !seat.occupied || seat.sittingOut
    width: 136
    height: content.implicitHeight + 16
    radius: Theme.radius
    color: Theme.panel
    opacity: seat.occupied ? 1 : 0.6
    border.width: seat.hero || (seat.selected && !seat.hero) ? 2 : 1
    border.color: seat.hero ? Theme.accent : seat.selected ? Theme.select : Theme.border
    Accessible.role: Accessible.Button
    Accessible.name: seat.name + " " + seat.position + " " + seat.stack + " " + seat.action + " " + seat.hint

    MouseArea {
        anchors.fill: parent
        onClicked: card.clicked()
    }

    Column {
        id: content
        x: 10
        y: 8
        width: card.width - 20
        spacing: 2
        Row {
            spacing: 4
            visible: card.seat.cards.length > 0
            bottomPadding: 4
            Repeater {
                model: card.seat.cards
                CardFace {
                    required property var modelData
                    label: modelData.text
                    red: modelData.red
                }
            }
        }
        Item {
            width: parent.width
            height: nameText.implicitHeight
            UiText {
                id: nameText
                text: card.seat.name
                font.weight: Font.DemiBold
                color: card.dim ? Theme.textMuted : Theme.text
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
                width: parent.width - posText.width - 4
            }
            UiText {
                id: posText
                anchors.right: parent.right
                text: card.seat.position
                color: Theme.textMuted
                font.pixelSize: Theme.small
            }
        }
        UiText {
            visible: card.seat.occupied
            text: card.seat.stack + (card.seat.toAct ? " · to act" : "")
            color: card.dim ? Theme.textMuted : Theme.textSoft
            font.pixelSize: Theme.small
            font.weight: card.seat.toAct ? Font.DemiBold : Font.Normal
        }
        UiText {
            visible: card.seat.action !== ""
            topPadding: 2
            text: card.seat.action
            color: card.dim ? Theme.textMuted : Theme.textSoft
            font.pixelSize: Theme.small
        }
        UiText {
            objectName: "seatHint"
            visible: card.seat.occupied && card.seat.hint !== ""
            topPadding: 2
            text: card.seat.hint
            color: Theme.warning
            font.pixelSize: Theme.small
        }
    }
}
