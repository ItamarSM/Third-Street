import QtQuick

// What a change does, before it is applied: the step before and after, the pot, the advice and
// the stats, the steps the engine will fix automatically, and the first later step that becomes
// illegal.
Column {
    id: preview
    property var editor
    spacing: 8

    component Row2: Item {
        property string label
        property string value
        property color valueColor: Theme.text
        width: preview.width
        height: Math.max(l.implicitHeight, v.implicitHeight)
        UiText { id: l; width: 130; text: parent.label; color: Theme.textMuted; font.pixelSize: Theme.small }
        UiText { id: v; x: 136; width: parent.width - 136; text: parent.value; color: parent.valueColor }
    }

    Row2 {
        visible: preview.editor.op !== "insert" && preview.editor.op !== "append"
        label: "Now"
        value: preview.editor.oldText
        valueColor: Theme.textSoft
    }
    Row2 {
        objectName: "previewNew"
        visible: preview.editor.newText !== ""
        label: preview.editor.op === "replace" ? "After the change" : preview.editor.op === "erase" ? "After" : "New step"
        value: preview.editor.newText
        valueColor: preview.editor.op === "erase" ? Theme.warning : Theme.accent
    }
    Row2 { objectName: "previewPot"; visible: preview.editor.potText !== ""; label: "Pot"; value: preview.editor.potText }
    Row2 {
        objectName: "previewAdvice"
        visible: preview.editor.potText !== ""
        label: "Advice"
        value: preview.editor.adviceBefore + "  →  " + preview.editor.adviceAfter
    }
    Row2 { visible: preview.editor.potText !== ""; label: "Stats"; value: preview.editor.statsText; valueColor: Theme.textSoft }
    Row2 { visible: preview.editor.note !== ""; label: "Note"; value: preview.editor.note; valueColor: Theme.textSoft }
    Row2 {
        objectName: "previewFixes"
        visible: preview.editor.potText !== ""
        label: "Automatic fixes"
        value: preview.editor.fixes.length > 0 ? preview.editor.fixes.join("\n") : "None"
        valueColor: preview.editor.fixes.length > 0 ? Theme.warning : Theme.textSoft
    }
    Rectangle {
        objectName: "previewConflict"
        visible: preview.editor.conflictText !== ""
        width: preview.width
        height: conflict.implicitHeight + 12
        radius: 6
        color: "transparent"
        border.color: Theme.danger
        UiText {
            id: conflict
            x: 8
            y: 6
            width: parent.width - 16
            text: preview.editor.conflictText
            color: Theme.danger
        }
    }
    UiText {
        objectName: "previewError"
        visible: preview.editor.error !== ""
        width: preview.width
        text: preview.editor.error
        color: Theme.warning
    }
}
