import QtQuick

// Table tools. They arrive with the table-event dialogs; until then they are shown disabled.
Flow {
    spacing: 8
    Accessible.role: Accessible.Grouping
    Accessible.name: "Table tools"
    Repeater {
        model: ["Set dealer", "Set blinds", "Seat player", "Stand up", "Rebuy"]
        PokerButton {
            required property string modelData
            text: modelData
            enabled: false
            Accessible.description: "Not available yet"
        }
    }
}
