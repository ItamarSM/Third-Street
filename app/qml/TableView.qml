import QtQuick

// The oval table: seats around it with hero at the bottom, the pot and five board slots in the
// middle, and the dealer button next to the button seat.
Item {
    id: table
    property var screen
    signal seatClicked(int seat)

    implicitWidth: 700
    implicitHeight: 450
    readonly property real cx: width / 2
    readonly property real cy: 222
    readonly property real rx: 262
    readonly property real ry: 186
    readonly property int count: screen.seats.length

    function angleOf(slot) { return Math.PI / 2 + slot * 2 * Math.PI / Math.max(1, count) }

    Rectangle {
        x: table.cx - 290
        y: 50
        width: 580
        height: 340
        radius: 170
        color: Theme.felt
        border.width: 6
        border.color: Theme.rail
    }

    UiText {
        objectName: "potText"
        x: table.cx - 124
        y: 150
        width: 248
        horizontalAlignment: Text.AlignHCenter
        text: table.screen.potText
        font.pixelSize: 15
        font.weight: Font.DemiBold
    }

    Row {
        objectName: "board"
        x: table.cx - 124
        y: 184
        spacing: 6
        Repeater {
            model: 5
            Item {
                required property int index
                readonly property var cardData: index < table.screen.board.length ? table.screen.board[index] : null
                width: 44
                height: 62
                Canvas {
                    anchors.fill: parent
                    visible: parent.cardData === null
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.reset()
                        ctx.strokeStyle = Theme.slot
                        ctx.setLineDash([4, 3])
                        ctx.lineWidth = 1
                        ctx.beginPath()
                        ctx.roundedRect(0.5, 0.5, width - 1, height - 1, 6, 6)
                        ctx.stroke()
                    }
                }
                CardFace {
                    visible: parent.cardData !== null
                    anchors.fill: parent
                    radius: 6
                    size: 17
                    label: parent.cardData ? parent.cardData.text : ""
                    red: parent.cardData ? parent.cardData.red : false
                    pending: parent.cardData ? parent.cardData.pending : false
                }
            }
        }
    }

    Repeater {
        model: table.screen.seats
        SeatCard {
            required property var modelData
            objectName: "seat" + modelData.seat
            seat: modelData
            width: table.count > 6 ? 124 : 136
            readonly property real a: table.angleOf(modelData.slot)
            x: table.cx + table.rx * Math.cos(a) - width / 2
            y: Math.max(0, Math.min(table.height - height, table.cy + table.ry * Math.sin(a) - height / 2))
            onClicked: table.seatClicked(modelData.seat)
        }
    }

    Repeater {
        model: table.screen.seats
        Rectangle {
            required property var modelData
            visible: modelData.button
            readonly property real a: table.angleOf(modelData.slot) + 0.42
            x: table.cx + table.rx * 0.62 * Math.cos(a) - 13
            y: table.cy + table.ry * 0.62 * Math.sin(a) - 13
            width: 26
            height: 26
            radius: 13
            color: "#f2f2f2"
            Accessible.name: "Dealer button"
            Text {
                anchors.centerIn: parent
                text: "D"
                color: "#111111"
                font.weight: Font.Bold
                font.pixelSize: Theme.body
            }
        }
    }
}
