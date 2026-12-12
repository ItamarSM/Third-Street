import QtQuick
import QtQuick.Controls.Basic

// A real, focusable button (Tab reaches it; Space presses it). Clicking does not take keyboard
// focus away from the screen, so typed shortcuts keep working after a click.
Button {
    id: control
    property bool primary: false      // filled green: the recommended action
    property bool outlined: false     // green outline: the selected chip or rank
    property int fontSize: Theme.body
    property int fontWeight: Font.Normal
    property color textColor: Theme.text
    property bool dashedWhenDisabled: false

    focusPolicy: Qt.TabFocus
    padding: 8
    leftPadding: 12
    rightPadding: 12
    font.pixelSize: fontSize
    font.weight: primary ? Font.Bold : fontWeight

    contentItem: Text {
        text: control.text
        font: control.font
        color: !control.enabled ? Theme.textDisabled : control.primary ? Theme.accentInk : control.textColor
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }
    background: Rectangle {
        radius: 6
        color: control.primary ? Theme.accent : (control.down ? Theme.border : Theme.well)
        border.width: control.outlined || control.visualFocus ? 2 : (control.primary ? 0 : 1)
        border.color: control.visualFocus ? Theme.select : control.outlined ? Theme.accent : Theme.border
        opacity: control.enabled ? 1 : 0.75
        // Disabled suits are also dashed, so the state is not carried by colour alone.
        Canvas {
            anchors.fill: parent
            visible: control.dashedWhenDisabled && !control.enabled
            onVisibleChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.strokeStyle = Theme.textDisabled
                ctx.setLineDash([4, 3])
                ctx.lineWidth = 1
                ctx.strokeRect(1, 1, width - 2, height - 2)
            }
        }
    }
}
