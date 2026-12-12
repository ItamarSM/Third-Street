import QtQuick

// Shown at start-up when the app was closed in the middle of a hand. Enter resumes it, Esc sets
// up a new table instead (the unfinished hand stays saved).
Rectangle {
    id: dialog
    property var offer
    signal resume()
    signal decline()

    color: "#cc0b0e11"
    focus: visible
    Accessible.role: Accessible.Dialog
    Accessible.name: "Resume hand"
    Keys.onReturnPressed: dialog.resume()
    Keys.onEnterPressed: dialog.resume()
    Keys.onEscapePressed: dialog.decline()

    MouseArea { anchors.fill: parent }

    Panel {
        anchors.centerIn: parent
        width: 520
        spacing: 14
        UiText {
            objectName: "resumeTitle"
            text: "Resume hand " + (dialog.offer.handNumber || "") + "?"
            font.pixelSize: 18
            font.weight: Font.Bold
        }
        UiText {
            width: parent.width
            text: "The app was closed in the middle of hand " + dialog.offer.handNumber + " (" + dialog.offer.eventCount
                  + " events entered, session started " + dialog.offer.startedAt + ")."
            color: Theme.textSoft
        }
        Row {
            spacing: 8
            PokerButton { objectName: "resumeButton"; text: "Resume  Enter"; primary: true; onClicked: dialog.resume() }
            PokerButton { text: "New table  Esc"; onClicked: dialog.decline() }
        }
    }
}
