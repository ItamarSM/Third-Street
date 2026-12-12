import QtQuick
import QtQuick.Controls.Basic

// Ctrl+K: type a step as a short command ("rebuy 4 100", "button 3", "sit 7 200 Dana"); the same
// preview as the edit dialog shows what it does. Enter adds it, Esc closes.
Rectangle {
    id: palette
    property var controller
    readonly property var editor: controller.screen.editor
    signal closed()

    color: "#990b0e11"
    Accessible.role: Accessible.Dialog
    Accessible.name: "Command palette"
    onVisibleChanged: {
        if (visible) {
            input.text = palette.controller.screen.editor.command  // not the binding: it may update later
            Qt.callLater(() => input.forceActiveFocus())
        } else {
            closed()
        }
    }

    MouseArea { anchors.fill: parent }

    Panel {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 70
        width: 640
        spacing: 12
        UiText {
            text: "Command"
            font.pixelSize: 18
            font.weight: Font.Bold
        }
        TextField {
            id: input
            objectName: "paletteInput"
            width: parent.width
            placeholderText: "For example: rebuy 4 100"
            placeholderTextColor: Theme.textMuted
            color: Theme.text
            font.pixelSize: 15
            background: Rectangle { color: Theme.well; radius: 6; border.color: input.activeFocus ? Theme.select : Theme.border }
            Accessible.name: "Command"
            onTextEdited: palette.controller.setCommand(text)
            onAccepted: if (palette.editor.canApply) palette.controller.applyEdit()
            Keys.onEscapePressed: palette.controller.closeEditor()
        }
        EditPreview {
            width: parent.width
            editor: palette.editor
        }
        UiText {
            width: parent.width
            color: Theme.textMuted
            font.pixelSize: Theme.small
            text: "Seats are numbered from 1. Table: button 3 · blinds 2 3 (0 = dead small blind) · sit 7 200 Dana · stand 4 · rebuy 4 100 · addon 4 50 · move 2 8\n"
                  + "Players: rename Mika to Mikka · merge Mikka into Mika · reset Mika\n"
                  + "Hand: fold 4 · check 4 · call 4 · bet 4 10 · raise 4 20 · allin 4 · post 2 1 · ante 3 1 · straddle 4 4 · hero Ah Kd · board Qs 9d 4c · show 4 Jh Jd · award 1 4"
        }
    }
}
