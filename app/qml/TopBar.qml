import QtQuick

// App name, table and street chips, and session profit (empty until session tracking arrives).
// The app has one mode, which always shows advice, so there is no mode switch.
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
                text: "No profit data yet"
                color: Theme.textSoft
                font.weight: Font.DemiBold
            }
            UiText {
                anchors.right: parent.right
                text: "Session profit · not tracked yet"
                color: Theme.textMuted
                font.pixelSize: Theme.small
            }
        }
    }
}
