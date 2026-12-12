import QtQuick

// Rank, then suit. After a rank is chosen, suits with no copy left are disabled (and dashed).
// Keyboard: type the rank, then the suit (for example a, then h).
Panel {
    id: panel
    property var screen
    property var controller
    readonly property var picker: screen.picker
    signal done()

    // Ranks shown A to 2; the controller's rank index is 0 (Two) to 12 (Ace).
    readonly property var ranks: ["A", "K", "Q", "J", "T", "9", "8", "7", "6", "5", "4", "3", "2"]
    // Suits in the mockup's order; index is the controller's suit (0 clubs, 1 diamonds, 2 hearts, 3 spades).
    readonly property var suits: [{ symbol: "♠", index: 3, name: "Spades" }, { symbol: "♥", index: 2, name: "Hearts" },
                                  { symbol: "♦", index: 1, name: "Diamonds" }, { symbol: "♣", index: 0, name: "Clubs" }]

    Item {
        width: parent.width
        height: Math.max(title.implicitHeight, inUse.implicitHeight)
        UiText {
            id: title
            text: "Card picker: rank, then suit"
            font.pixelSize: 14
            font.weight: Font.DemiBold
        }
        UiText {
            id: inUse
            objectName: "inUse"
            anchors.right: parent.right
            text: panel.picker.inUse
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
    }
    Flow {
        width: parent.width
        spacing: 4
        Accessible.role: Accessible.Grouping
        Accessible.name: "Rank"
        Repeater {
            model: panel.ranks
            PokerButton {
                required property string modelData
                required property int index
                readonly property int rank: 12 - index
                width: 36
                height: 40
                padding: 0
                text: modelData
                fontSize: 14
                fontWeight: Font.DemiBold
                enabled: panel.picker.active
                primary: panel.picker.pendingRank === rank
                Accessible.name: "Rank " + modelData
                onClicked: { panel.controller.pickRank(rank); panel.done() }
            }
        }
    }
    Row {
        width: parent.width
        spacing: 8
        Accessible.role: Accessible.Grouping
        Accessible.name: "Suit"
        Repeater {
            model: panel.suits
            PokerButton {
                required property var modelData
                objectName: "suit" + modelData.name
                width: (parent.width - 24) / 4
                height: 44
                text: modelData.symbol
                fontSize: 20
                textColor: modelData.index === 1 || modelData.index === 2 ? Theme.suitRed : Theme.text
                enabled: panel.picker.suitEnabled[modelData.index]
                dashedWhenDisabled: true
                Accessible.name: modelData.name + (enabled ? "" : ", not available")
                onClicked: { panel.controller.pickSuit(modelData.index); panel.done() }
            }
        }
    }
    Row {
        spacing: 4
        visible: panel.picker.pending.length > 0
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            text: "Entering:"
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
        Repeater {
            model: panel.picker.pending
            CardFace {
                required property var modelData
                label: modelData.text
                red: modelData.red
            }
        }
    }
    UiText {
        width: parent.width
        text: panel.picker.active
              ? "After picking a rank, only suits still left in the deck are enabled. Keyboard: type the rank, then the suit (for example A, then H). Backspace removes the last."
              : "No cards are needed right now."
        color: Theme.textMuted
        font.pixelSize: Theme.small
    }
}
