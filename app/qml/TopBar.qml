import QtQuick

// App name, table and street chips, session profit (finished hands, in money and big blinds, with
// the session time), Review (the Study review screen) and End session. The app has one mode,
// which always shows advice.
Item {
    id: bar
    property var screen
    property var controller
    signal done()
    implicitHeight: 44

    component Chip: Rectangle {
        property alias text: chipText.text
        implicitWidth: chipText.implicitWidth + 22
        implicitHeight: 26
        radius: 13
        color: "transparent"
        border.color: Theme.border
        UiText {
            id: chipText
            anchors.centerIn: parent
            color: Theme.textSoft
            wrapMode: Text.NoWrap
        }
    }

    Row {
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        spacing: 16
        UiText {
            text: "Poker Advisor"
            font.pixelSize: 18
            font.weight: Font.Bold
            anchors.verticalCenter: parent.verticalCenter
        }
        Chip {
            objectName: "tableChip"
            visible: bar.screen.hasHand
            text: bar.screen.tableText
            anchors.verticalCenter: parent.verticalCenter
        }
        Chip {
            objectName: "streetChip"
            visible: bar.screen.hasHand
            text: bar.screen.streetText
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Row {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 16
        Column {
            anchors.verticalCenter: parent.verticalCenter
            UiText {
                objectName: "sessionProfit"
                anchors.right: parent.right
                // The sign carries the meaning; the colour only repeats it.
                text: bar.screen.hasHand ? bar.screen.profit.text : "No session yet"
                color: !bar.screen.hasHand ? Theme.textSoft : bar.screen.profit.negative ? Theme.warning : Theme.accent
                font.weight: Font.DemiBold
            }
            UiText {
                objectName: "sessionProfitSub"
                anchors.right: parent.right
                text: bar.screen.hasHand ? bar.screen.profit.sub : "Session profit"
                color: Theme.textMuted
                font.pixelSize: Theme.small
            }
        }
        PokerButton {
            objectName: "openReview"
            anchors.verticalCenter: parent.verticalCenter
            text: "Review"
            fontSize: Theme.small
            onClicked: { bar.controller.openReview(); bar.done() }
        }
        PokerButton {
            objectName: "endSession"
            anchors.verticalCenter: parent.verticalCenter
            visible: bar.screen.hasHand
            text: "End session"
            fontSize: Theme.small
            onClicked: { bar.controller.openEndSession(); bar.done() }
        }
    }
}
