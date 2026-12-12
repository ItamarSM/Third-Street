import QtQuick
import QtQuick.Controls.Basic

// Edit, insert or delete a timeline step, or add a table event (table tools). The preview below
// the fields shows the effect before anything is applied. Tab moves between fields, Enter
// applies, Esc cancels.
Rectangle {
    id: dialog
    property var controller
    readonly property var editor: controller.screen.editor
    signal closed()

    // The field list only changes with the kind, so typing never rebuilds the fields.
    property string shownKind: ""
    property var specs: []
    function syncFields() {
        if (editor.kind !== shownKind || specs.length !== editor.fields.length) {
            shownKind = editor.kind
            specs = editor.fields.map(f => ({ key: f.key, label: f.label, value: f.value }))
            return
        }
        // Values changed elsewhere (not typed here) are copied into fields that are not being edited.
        for (let i = 0; i < fieldRepeater.count; ++i) {
            const item = fieldRepeater.itemAt(i)
            if (item && !item.input.activeFocus && item.input.text !== editor.fields[i].value) item.input.text = editor.fields[i].value
        }
    }
    function focusFirst() {
        syncFields()
        Qt.callLater(() => {
            const first = fieldRepeater.count > 0 ? fieldRepeater.itemAt(0).input : null
            if (first) first.forceActiveFocus()
            else if (kindBox.visible) kindBox.forceActiveFocus()
            else applyButton.forceActiveFocus()
        })
    }
    function apply() { if (editor.canApply) controller.applyEdit() }
    function cancel() { controller.closeEditor() }

    color: "#990b0e11"
    Accessible.role: Accessible.Dialog
    Accessible.name: editor.title
    Connections {
        target: dialog.controller
        function onScreenChanged() { if (dialog.visible) dialog.syncFields() }
    }
    onVisibleChanged: if (visible) focusFirst(); else closed()

    MouseArea { anchors.fill: parent }

    Panel {
        objectName: "editPanel"
        anchors.horizontalCenter: parent.horizontalCenter
        y: 90
        width: 640
        spacing: 12
        Keys.onEscapePressed: dialog.cancel()

        UiText {
            objectName: "editTitle"
            text: dialog.editor.title
            font.pixelSize: 18
            font.weight: Font.Bold
        }
        Flow {
            width: parent.width
            spacing: 12
            visible: dialog.editor.op !== "erase"
            Column {
                spacing: 4
                UiText { text: "Kind of step"; color: Theme.textSoft; font.pixelSize: Theme.small }
                ComboBox {
                    id: kindBox
                    objectName: "kindBox"
                    width: 170
                    height: 34
                    font.pixelSize: Theme.body
                    palette.base: Theme.well
                    palette.window: Theme.panel
                    palette.button: Theme.well
                    palette.text: Theme.text
                    palette.buttonText: Theme.text
                    palette.windowText: Theme.text
                    palette.highlight: Theme.select
                    palette.highlightedText: Theme.accentInk
                    palette.light: Theme.panel
                    palette.mid: Theme.border
                    palette.dark: Theme.textSoft
                    background: Rectangle { color: Theme.well; radius: 6; border.color: kindBox.activeFocus ? Theme.select : Theme.border }
                    contentItem: Text {
                        leftPadding: 10
                        text: kindBox.displayText
                        color: Theme.text
                        font: kindBox.font
                        verticalAlignment: Text.AlignVCenter
                    }
                    indicator: Text {
                        x: kindBox.width - width - 10
                        y: (kindBox.height - height) / 2
                        text: "▾"
                        color: Theme.textSoft
                        font.pixelSize: Theme.body
                    }
                    model: dialog.controller.eventKinds
                    textRole: "label"
                    valueRole: "id"
                    currentIndex: Math.max(0, dialog.controller.eventKinds.findIndex(k => k.id === dialog.editor.kind))
                    onActivated: dialog.controller.setDraftField("kind", currentValue)
                    Keys.onReturnPressed: dialog.apply()
                    Keys.onEscapePressed: dialog.cancel()
                    Accessible.name: "Kind of step"
                }
            }
            Repeater {
                id: fieldRepeater
                model: dialog.specs
                Column {
                    required property var modelData
                    property alias input: field
                    spacing: 4
                    UiText { text: modelData.label; color: Theme.textSoft; font.pixelSize: Theme.small }
                    TextField {
                        id: field
                        objectName: "field_" + modelData.key
                        width: modelData.key === "cards" || modelData.key === "winners" || modelData.key === "name" ? 200 : 110
                        text: modelData.value
                        color: Theme.text
                        font.pixelSize: Theme.body
                        selectByMouse: true
                        background: Rectangle { color: Theme.well; radius: 6; border.color: field.activeFocus ? Theme.select : Theme.border }
                        Accessible.name: modelData.label
                        onTextEdited: dialog.controller.setDraftField(modelData.key, text)
                        onAccepted: dialog.apply()
                        Keys.onEscapePressed: dialog.cancel()
                        onActiveFocusChanged: if (activeFocus) selectAll()
                    }
                }
            }
        }
        Rectangle { width: parent.width; height: 1; color: Theme.border }
        EditPreview {
            width: parent.width
            editor: dialog.editor
        }
        Row {
            spacing: 8
            PokerButton {
                id: applyButton
                objectName: "applyButton"
                text: dialog.editor.applyText + "  Enter"
                primary: dialog.editor.canApply
                enabled: dialog.editor.canApply
                focusPolicy: Qt.StrongFocus
                onClicked: dialog.apply()
                Keys.onReturnPressed: dialog.apply()
                Keys.onEscapePressed: dialog.cancel()
            }
            PokerButton {
                text: "Cancel  Esc"
                focusPolicy: Qt.StrongFocus
                onClicked: dialog.cancel()
                Keys.onEscapePressed: dialog.cancel()
            }
        }
    }
}
