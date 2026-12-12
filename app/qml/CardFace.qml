import QtQuick

// A playing card: white face, red for hearts and diamonds. `pending` cards are being entered.
Rectangle {
    property string label: ""
    property bool red: false
    property bool pending: false
    property int size: 15

    width: 30
    height: 42
    radius: 5
    color: "white"
    opacity: pending ? 0.6 : 1
    border.width: pending ? 2 : 0
    border.color: Theme.select
    Text {
        anchors.centerIn: parent
        text: parent.label
        color: parent.red ? Theme.cardRed : "#111111"
        font.pixelSize: parent.size
        font.weight: Font.Bold
        textFormat: Text.PlainText
    }
}
