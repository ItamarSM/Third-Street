import QtQuick

// App name, table and street chips, session profit (empty until session tracking arrives) and
// the Study / Live switch. Study is the starting mode; Live works the same way.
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
        Rectangle {
            width: modeRow.width + 2
            height: 36
            radius: Theme.radius
            color: "transparent"
            border.color: Theme.border
            clip: true
            Row {
                id: modeRow
                x: 1
                y: 1
                PokerButton {
                    objectName: "studyMode"
                    text: "Study"
                    height: 34
                    primary: !bar.screen.live
                    background: Rectangle { color: bar.screen.live ? Theme.panel : Theme.accent; radius: Theme.radius - 1 }
                    Accessible.description: "Study mode: enter hands and review the advice"
                    onClicked: { bar.controller.setLive(false); bar.done() }
                }
                PokerButton {
                    objectName: "liveMode"
                    text: "Live"
                    height: 34
                    primary: bar.screen.live
                    background: Rectangle { color: bar.screen.live ? Theme.accent : Theme.panel; radius: Theme.radius - 1 }
                    Accessible.description: "Live mode: advice while the hand is played"
                    onClicked: { bar.controller.setLive(true); bar.done() }
                }
            }
        }
    }
}
