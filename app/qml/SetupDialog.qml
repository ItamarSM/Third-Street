import QtQuick
import QtQuick.Controls.Basic

// New table: stakes, players, starting stack, hero's seat, the button and player names. Every
// field has a working default, so Enter alone starts a 6-player $1/$2 table. Tab moves between
// fields.
Rectangle {
    id: dialog
    property var controller
    signal started()
    property string error: ""

    color: "#cc0b0e11"
    Accessible.role: Accessible.Dialog
    Accessible.name: "New table"

    function focusFirst() { playersField.input.forceActiveFocus() }

    function submit() {
        const names = []
        for (let i = 0; i < nameRepeater.count; ++i) names.push(nameRepeater.itemAt(i).text)
        const result = dialog.controller.startTable({
            players: parseInt(playersField.text), smallBlind: parseInt(sbField.text), bigBlind: parseInt(bbField.text),
            ante: parseInt(anteField.text || "0"), stack: parseInt(stackField.text), heroSeat: parseInt(heroField.text),
            button: parseInt(buttonField.text), names: names })
        dialog.error = result
        if (result === "") dialog.started()
    }

    MouseArea { anchors.fill: parent }  // blocks clicks to the screen behind

    component Field: Column {
        property alias label: fieldLabel.text
        property alias text: input.text
        property alias input: input
        spacing: 4
        width: 130
        UiText { id: fieldLabel; color: Theme.textSoft; font.pixelSize: Theme.small }
        TextField {
            id: input
            width: parent.width
            color: Theme.text
            font.pixelSize: Theme.body
            selectByMouse: true
            validator: IntValidator { bottom: 0; top: 100000000 }
            background: Rectangle { color: Theme.well; radius: 6; border.color: input.activeFocus ? Theme.select : Theme.border }
            Accessible.name: fieldLabel.text
            onAccepted: dialog.submit()
            onActiveFocusChanged: if (activeFocus) selectAll()
        }
    }

    Panel {
        objectName: "setupPanel"
        anchors.centerIn: parent
        width: 620
        spacing: 14

        UiText {
            text: "New table"
            font.pixelSize: 18
            font.weight: Font.Bold
        }
        UiText {
            width: parent.width
            text: "Enter each hand as it is played; the advice updates after every step. Press Enter to start with these settings; Tab moves between fields."
            color: Theme.textSoft
        }
        Flow {
            width: parent.width
            spacing: 12
            Field { id: playersField; objectName: "playersField"; label: "Players (2 to 9)"; text: "6" }
            Field { id: sbField; label: "Small blind ($)"; text: "1" }
            Field { id: bbField; label: "Big blind ($)"; text: "2" }
            Field { id: anteField; label: "Ante ($)"; text: "0" }
            Field { id: stackField; label: "Starting stack ($)"; text: "200" }
            Field { id: heroField; label: "Your seat"; text: "1" }
            Field { id: buttonField; label: "Button seat"; text: "1" }
        }
        UiText {
            text: "Player names"
            color: Theme.textSoft
            font.pixelSize: Theme.small
        }
        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                id: nameRepeater
                model: Math.max(2, Math.min(9, parseInt(playersField.text) || 0))
                TextField {
                    required property int index
                    readonly property bool hero: index + 1 === parseInt(heroField.text)
                    width: 140
                    text: ""
                    placeholderText: hero ? "You" : "Seat " + (index + 1)
                    placeholderTextColor: Theme.textMuted
                    enabled: !hero
                    color: Theme.text
                    font.pixelSize: Theme.body
                    selectByMouse: true
                    background: Rectangle { color: Theme.well; radius: 6; border.color: parent.activeFocus ? Theme.select : Theme.border }
                    Accessible.name: "Name for seat " + (index + 1)
                    onAccepted: dialog.submit()
                }
            }
        }
        UiText {
            objectName: "setupError"
            visible: dialog.error !== ""
            width: parent.width
            text: dialog.error
            color: Theme.warning
        }
        PokerButton {
            objectName: "startButton"
            text: "Start table  Enter"
            primary: true
            onClicked: dialog.submit()
        }
    }
}
