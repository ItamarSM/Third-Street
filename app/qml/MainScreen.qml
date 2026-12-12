import QtQuick
import QtQuick.Controls.Basic
import PokerAdvisor

// The main table screen (docs/ui.md, docs/ui-mockup/Main.dc.html). All keys go to the
// controller unless a text field has focus; clicks return focus here so shortcuts keep working.
Rectangle {
    id: root
    property string databasePath: ""
    property alias controller: ctl
    readonly property var screen: ctl.screen
    readonly property bool resumeOpen: ctl.ready && ctl.resumeOffer.handNumber !== undefined
    readonly property bool setupOpen: ctl.ready && !resumeOpen && !screen.hasHand

    color: Theme.page
    focus: true

    HandController {
        id: ctl
        databasePath: root.databasePath
    }

    function refocus() { keyTarget.forceActiveFocus() }

    // Session time in the top bar.
    Timer {
        interval: 30000
        repeat: true
        running: ctl.ready && root.screen.hasHand
        onTriggered: ctl.tick()
    }

    Component.onCompleted: {
        ctl.start()
        if (setupOpen) setup.focusFirst()
        else if (resumeOpen) resumeDialog.forceActiveFocus()
        else refocus()
    }

    Item {
        id: keyTarget
        anchors.fill: parent
        focus: true
        Keys.onPressed: (event) => {
            event.accepted = ctl.handleKey(event.key, event.text, event.modifiers)
            // N adds a note for the selected player when the key had no other use.
            if (!event.accepted && event.text.toLowerCase() === "n" && !(event.modifiers & (Qt.ControlModifier | Qt.MetaModifier))) {
                notesPanel.focusNote()
                event.accepted = true
            }
        }

        ScrollView {
            id: scroll
            anchors.fill: parent
            contentWidth: availableWidth
            contentHeight: page.implicitHeight + 40

            Column {
                id: page
                x: 24
                y: 20
                width: Math.min(1312, scroll.availableWidth - 48)
                spacing: 16

                TopBar {
                    width: parent.width
                    screen: root.screen
                    controller: ctl
                    onDone: root.refocus()
                }

                Row {
                    width: parent.width
                    spacing: 16
                    readonly property real leftWidth: Math.max(700, (width - 16) * 0.615)

                    Column {
                        width: parent.leftWidth
                        spacing: 12
                        TableView {
                            objectName: "table"
                            width: 700
                            height: 450
                            anchors.horizontalCenter: parent.horizontalCenter
                            screen: root.screen
                            onSeatClicked: (seat) => { ctl.selectSeat(seat); root.refocus() }
                        }
                        TableTools {
                            anchors.horizontalCenter: parent.horizontalCenter
                            controller: ctl
                            enabledTools: root.screen.hasHand
                        }
                        Timeline {
                            width: parent.width
                            screen: root.screen
                            controller: ctl
                            onUndo: { ctl.undo(); root.refocus() }
                            onActed: if (!root.screen.editor.open) root.refocus()
                        }
                        NotesPanel {
                            id: notesPanel
                            width: parent.width
                            screen: root.screen
                            controller: ctl
                            onOpened: if (!root.screen.editor.open) root.refocus()
                        }
                    }

                    Column {
                        width: parent.width - parent.leftWidth - 16
                        spacing: 12
                        AdviceCard {
                            objectName: "adviceCard"
                            width: parent.width
                            advice: root.screen.advice
                        }
                        ActionEntry {
                            width: parent.width
                            screen: root.screen
                            controller: ctl
                            onDone: root.refocus()
                        }
                        CardPicker {
                            width: parent.width
                            screen: root.screen
                            controller: ctl
                            onDone: root.refocus()
                        }
                    }
                }

                UiText {
                    visible: ctl.dataErrors.length > 0
                    width: parent.width
                    color: Theme.warning
                    text: "Some data files did not load; advice works without them: " + ctl.dataErrors.join("; ")
                }
            }
        }
    }

    ReviewScreen {
        objectName: "reviewScreen"
        anchors.fill: parent
        visible: root.screen.review.open
        screen: root.screen
        controller: ctl
        onDone: root.refocus()
    }

    EditDialog {
        id: editDialog
        objectName: "editDialog"
        anchors.fill: parent
        visible: root.screen.editor.open && !root.screen.editor.palette
        controller: ctl
        onClosed: root.refocus()
    }

    CommandPalette {
        objectName: "commandPalette"
        anchors.fill: parent
        visible: root.screen.editor.open && root.screen.editor.palette
        controller: ctl
        onClosed: root.refocus()
    }

    SetupDialog {
        id: setup
        objectName: "setupDialog"
        anchors.fill: parent
        visible: root.setupOpen
        controller: ctl
        onStarted: root.refocus()
        onVisibleChanged: if (visible) focusFirst()
    }

    ResumeDialog {
        id: resumeDialog
        objectName: "resumeDialog"
        anchors.fill: parent
        visible: root.resumeOpen
        offer: ctl.resumeOffer
        onResume: { ctl.resume(); root.refocus() }
        onDecline: ctl.declineResume()
    }

    Rectangle {
        objectName: "startupError"
        visible: ctl.startupError !== ""
        anchors.fill: parent
        color: Theme.page
        UiText {
            anchors.centerIn: parent
            width: Math.min(600, parent.width - 48)
            text: ctl.startupError
            color: Theme.warning
            font.pixelSize: 15
        }
    }
}
