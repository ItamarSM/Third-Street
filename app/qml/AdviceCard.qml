import QtQuick

// The advice: action and size, the mix, equity against the ranges and equity needed to call,
// confidence, the reason, and a label whenever placeholder data fed it. While new advice
// computes, the previous one stays visible, dimmed and marked stale.
Panel {
    id: card
    property var advice
    readonly property bool shown: advice.state === "ready" || (advice.state === "computing" && advice.stale)
    borderWidth: 2
    borderColor: advice.state === "ready" ? Theme.accent : Theme.border
    spacing: 10
    Accessible.role: Accessible.Grouping
    Accessible.name: "Advice"

    component Bar: Rectangle {
        property real share: 0
        property color fill: Theme.accent
        width: parent.width
        height: 8
        radius: 4
        color: Theme.well
        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, parent.share))
            height: 8
            radius: 4
            color: parent.fill
        }
    }

    Item {
        width: parent.width
        height: 18
        UiText {
            text: "ADVICE"
            color: Theme.textMuted
            font.pixelSize: Theme.small
            font.weight: Font.DemiBold
            font.letterSpacing: 0.5
        }
        UiText {
            objectName: "adviceStatus"
            anchors.right: parent.right
            text: card.advice.stale ? "Stale: recomputing…" : card.advice.state === "ready" ? card.advice.confidence : ""
            color: card.advice.stale ? Theme.warning : Theme.accent
            font.pixelSize: Theme.small
            font.weight: Font.DemiBold
        }
    }

    UiText {
        objectName: "adviceMessage"
        visible: !card.shown
        width: parent.width
        text: card.advice.message
        color: Theme.textSoft
        font.pixelSize: 15
    }

    Column {
        visible: card.shown
        width: parent.width
        spacing: 10
        opacity: card.advice.stale ? 0.45 : 1

        UiText {
            objectName: "adviceHeadline"
            text: card.advice.headline
            font.pixelSize: Theme.headline
            font.weight: Font.Bold
            lineHeight: 1.1
        }
        UiText {
            visible: card.advice.mix !== ""
            width: parent.width
            text: card.advice.mix
            color: Theme.textSoft
        }
        Column {
            width: parent.width
            spacing: 6
            visible: card.advice.hasEquity || card.advice.hasRequired
            Item {
                visible: card.advice.hasEquity
                width: parent.width
                height: equityLabel.implicitHeight
                UiText {
                    id: equityLabel
                    text: "Equity against their ranges" + (card.advice.equityDetail ? " (" + card.advice.equityDetail + ")" : "")
                    color: Theme.textSoft
                }
                UiText {
                    objectName: "adviceEquity"
                    anchors.right: parent.right
                    text: card.advice.equityText
                    font.weight: Font.Bold
                }
            }
            Bar {
                visible: card.advice.hasEquity
                share: card.advice.equity
            }
            Item {
                visible: card.advice.hasRequired
                width: parent.width
                height: requiredLabel.implicitHeight
                UiText {
                    id: requiredLabel
                    text: card.advice.requiredLabel
                    color: Theme.textSoft
                }
                UiText {
                    anchors.right: parent.right
                    text: card.advice.requiredText
                    font.weight: Font.Bold
                }
            }
            Bar {
                visible: card.advice.hasRequired
                share: card.advice.required
                fill: Theme.select
            }
        }
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.border
        }
        UiText {
            objectName: "adviceReason"
            width: parent.width
            text: card.advice.reason
            color: Theme.textSoft
        }
        UiText {
            visible: card.advice.tendency !== ""
            width: parent.width
            text: card.advice.tendency
            color: Theme.textSoft
        }
        UiText {
            visible: card.advice.confidenceNotes.length > 0
            width: parent.width
            text: "Confidence is lower because: " + card.advice.confidenceNotes.join("; ") + "."
            color: Theme.textMuted
            font.pixelSize: Theme.small
        }
        Rectangle {
            objectName: "placeholderNote"
            visible: card.advice.placeholderNote !== ""
            width: placeholderText.implicitWidth + 16
            height: placeholderText.implicitHeight + 8
            radius: 4
            color: "transparent"
            border.color: Theme.warning
            UiText {
                id: placeholderText
                anchors.centerIn: parent
                text: card.advice.placeholderNote
                color: Theme.warning
                font.pixelSize: Theme.small
                wrapMode: Text.NoWrap
            }
        }
    }
}
