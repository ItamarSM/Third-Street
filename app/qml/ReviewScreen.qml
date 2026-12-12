import QtQuick
import QtQuick.Controls.Basic
import PokerAdvisor

// Study review (M10b, docs/ui.md): saved hands on the left; on the right the open hand's table
// at the selected decision, step controls, and one card per decision with the app's advice
// beside what you did. Read-only. Keys go to the controller (see AppModel::pressReview):
// Up/Down choose a hand, Enter opens it, Left/Right move between decisions, F filters, Esc closes.
Rectangle {
    id: review
    property var screen
    property var controller
    readonly property var view: screen.review
    signal done()

    color: Theme.page
    Accessible.role: Accessible.Pane
    Accessible.name: "Study review"

    // Clicks anywhere on the screen must not reach the live table underneath.
    MouseArea { anchors.fill: parent; onClicked: review.done() }

    Column {
        id: header
        x: 24
        y: 20
        width: Math.min(1312, review.width - 48)
        spacing: 6
        Item {
            width: parent.width
            height: 40
            Row {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                spacing: 16
                UiText {
                    text: "Study review"
                    font.pixelSize: 18
                    font.weight: Font.Bold
                    anchors.verticalCenter: parent.verticalCenter
                }
                UiText {
                    objectName: "reviewListTitle"
                    text: review.view.listTitle
                    color: Theme.textSoft
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PokerButton {
                    objectName: "reviewFilter"
                    text: "Only hands that differed  F"
                    outlined: review.view.differedOnly
                    fontSize: Theme.small
                    onClicked: { review.controller.reviewSetDifferedOnly(!review.view.differedOnly); review.done() }
                }
                PokerButton {
                    objectName: "reviewClose"
                    text: "Back to the table  Esc"
                    fontSize: Theme.small
                    onClicked: { review.controller.closeReview(); review.done() }
                }
            }
        }
        UiText {
            objectName: "reviewHelp"
            width: parent.width
            text: review.view.help
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
    }

    // Hands list.
    Panel {
        id: listPanel
        x: header.x
        y: header.y + header.height + 14
        width: 380
        height: review.height - y - 20
        UiText {
            visible: review.view.rows.length === 0
            width: parent.width
            text: review.view.emptyText
            color: Theme.textSoft
        }
        ListView {
            id: hands
            objectName: "reviewHands"
            width: parent.width
            height: listPanel.height - 28
            clip: true
            spacing: 6
            model: review.view.rows
            currentIndex: review.view.selectedRow
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                required property var modelData
                required property int index
                objectName: "reviewRow" + index
                width: hands.width
                height: rowColumn.implicitHeight + 16
                radius: 6
                color: modelData.open ? Theme.well : "transparent"
                border.width: modelData.selected ? 2 : 1
                border.color: modelData.selected ? Theme.select : Theme.border
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.title + ", " + modelData.cards + ", " + modelData.result + ", " + modelData.decisions
                Column {
                    id: rowColumn
                    x: 10
                    y: 8
                    width: parent.width - 20
                    spacing: 2
                    Item {
                        width: parent.width
                        height: titleText.implicitHeight
                        UiText {
                            id: titleText
                            text: modelData.title
                            font.weight: Font.DemiBold
                        }
                        UiText {
                            anchors.right: parent.right
                            text: modelData.result
                            color: modelData.negative ? Theme.warning : Theme.textSoft
                        }
                    }
                    UiText {
                        text: modelData.cards
                        color: Theme.textSoft
                        font.pixelSize: Theme.small
                    }
                    UiText {
                        text: modelData.decisions
                        color: modelData.differed ? Theme.warning : Theme.textMuted
                        font.pixelSize: Theme.small
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: { review.controller.reviewOpenHand(index); review.done() }
                }
            }
        }
    }

    // The open hand.
    ScrollView {
        id: handScroll
        x: listPanel.x + listPanel.width + 16
        y: listPanel.y
        width: header.width - listPanel.width - 16
        height: listPanel.height
        contentWidth: availableWidth
        contentHeight: handColumn.implicitHeight
        clip: true

        Column {
            id: handColumn
            width: handScroll.availableWidth
            spacing: 12

            Panel {
                visible: !review.view.handOpen
                width: parent.width
                UiText {
                    objectName: "reviewPrompt"
                    width: parent.width
                    text: review.view.rows.length > 0 ? "Choose a hand with ↑ ↓ (or click it) and press Enter to open it."
                                                      : "Saved hands appear here."
                    color: Theme.textSoft
                }
            }

            Column {
                visible: review.view.handOpen
                width: parent.width
                spacing: 4
                UiText {
                    objectName: "reviewHandTitle"
                    text: review.view.handTitle
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                UiText {
                    objectName: "reviewHandSub"
                    text: review.view.handSub
                    color: Theme.textSoft
                }
            }

            TableView {
                objectName: "reviewTable"
                visible: review.view.handOpen
                width: 700
                height: 450
                anchors.horizontalCenter: parent.horizontalCenter
                screen: review.view
            }

            Row {
                visible: review.view.handOpen
                spacing: 12
                anchors.horizontalCenter: parent.horizontalCenter
                PokerButton {
                    objectName: "reviewPrevious"
                    text: "← Previous"
                    enabled: review.view.decision > 0
                    onClicked: { review.controller.reviewStep(-1); review.done() }
                }
                UiText {
                    objectName: "reviewStepText"
                    anchors.verticalCenter: parent.verticalCenter
                    text: review.view.stepText
                    color: Theme.textSoft
                }
                PokerButton {
                    objectName: "reviewNext"
                    text: "Next →"
                    enabled: review.view.decision >= 0 && review.view.decision < review.view.decisions.length - 1
                    onClicked: { review.controller.reviewStep(1); review.done() }
                }
            }

            Repeater {
                model: review.view.handOpen ? review.view.decisions : []
                Panel {
                    required property var modelData
                    required property int index
                    objectName: "reviewDecision" + index
                    width: handColumn.width
                    spacing: 4
                    // Differences are amber, and the verdict text says so too.
                    borderColor: modelData.differed || modelData.sizeDiffers ? Theme.warning
                                 : modelData.selected ? Theme.select : Theme.border
                    borderWidth: modelData.selected ? 2 : 1
                    Accessible.role: Accessible.Grouping
                    Accessible.name: modelData.title + ". Advice " + modelData.advice + ". " + modelData.yours + ". " + modelData.verdict
                    UiText {
                        text: modelData.title + (modelData.selected ? "  \u00b7  shown on the table" : "")
                        color: modelData.selected ? Theme.select : Theme.textMuted
                        font.pixelSize: Theme.small
                        font.weight: modelData.selected ? Font.DemiBold : Font.Normal
                    }
                    Row {
                        spacing: 24
                        Column {
                            spacing: 2
                            UiText { text: "Advice"; color: Theme.textMuted; font.pixelSize: Theme.small }
                            UiText { text: modelData.advice; font.pixelSize: 16; font.weight: Font.DemiBold; color: Theme.accent }
                        }
                        Column {
                            spacing: 2
                            UiText { text: "You"; color: Theme.textMuted; font.pixelSize: Theme.small }
                            UiText {
                                readonly property string action: modelData.yours.replace(/^You /, "")
                                text: action.charAt(0).toUpperCase() + action.slice(1)
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                                color: modelData.differed ? Theme.warning : Theme.text
                            }
                        }
                    }
                    UiText {
                        objectName: "reviewVerdict" + index
                        width: parent.width
                        text: modelData.verdict
                        color: modelData.differed || modelData.sizeDiffers ? Theme.warning : Theme.textSoft
                        font.weight: Font.DemiBold
                    }
                    UiText {
                        visible: modelData.mix !== "" || modelData.equity !== ""
                        width: parent.width
                        text: [modelData.mix, modelData.equity].filter(t => t !== "").join("  ·  ")
                        color: Theme.textSoft
                        font.pixelSize: Theme.small
                    }
                    UiText {
                        width: parent.width
                        text: modelData.reason
                        color: Theme.textSoft
                        font.pixelSize: Theme.small
                    }
                    UiText {
                        objectName: "reviewLabel" + index
                        visible: modelData.label !== ""
                        width: parent.width
                        text: modelData.label
                        color: Theme.warning
                        font.pixelSize: Theme.small
                    }
                    // Not laid out by the column: a tap anywhere on the card selects it.
                    TapHandler {
                        onTapped: { review.controller.reviewSelectDecision(index); review.done() }
                    }
                }
            }
        }
    }
}
