import QtQuick

// A rounded panel with the mockup's padding; children go in a column.
Rectangle {
    id: panel
    default property alias content: column.data
    property int spacing: 10
    property color borderColor: Theme.border
    property int borderWidth: 1

    color: Theme.panel
    radius: Theme.radius
    border.color: borderColor
    border.width: borderWidth
    implicitHeight: column.implicitHeight + 28

    Column {
        id: column
        x: 14
        y: 14
        width: panel.width - 28
        spacing: panel.spacing
    }
}
