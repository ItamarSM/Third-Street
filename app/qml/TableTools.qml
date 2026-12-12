import QtQuick

// Table tools: each opens the edit dialog for that table event, with a preview of its effect.
// They work at any moment, including mid-hand (stack and seat changes apply at the next hand).
Flow {
    id: tools
    property var controller
    property bool enabledTools: true
    signal opened()
    spacing: 8
    Accessible.role: Accessible.Grouping
    Accessible.name: "Table tools"
    Repeater {
        model: [{ label: "Set dealer", kind: "button" }, { label: "Set blinds", kind: "blinds" },
                { label: "Seat player", kind: "sit" }, { label: "Stand up", kind: "stand" },
                { label: "Rebuy", kind: "rebuy" }, { label: "Sit out", kind: "sitout" },
                { label: "Back in", kind: "back" }, { label: "Post dead", kind: "dead" }]
        PokerButton {
            required property var modelData
            objectName: "tool_" + modelData.kind
            text: modelData.label
            enabled: tools.enabledTools
            onClicked: { tools.controller.openTool(modelData.kind); tools.opened() }
        }
    }
    PokerButton {
        text: "Commands  Ctrl+K"
        enabled: tools.enabledTools
        onClicked: { tools.controller.openPalette(); tools.opened() }
    }
}
