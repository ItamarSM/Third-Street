pragma Singleton
import QtQuick

// Colours and sizes from docs/ui-mockup/Main.dc.html and docs/ui.md ("Visual direction").
QtObject {
    readonly property color page: "#14181c"
    readonly property color panel: "#1d2329"
    readonly property color well: "#14181c"
    readonly property color border: "#33404a"
    readonly property color text: "#e8ecef"
    readonly property color textSoft: "#c3ced6"
    readonly property color textMuted: "#9aa7b1"
    readonly property color textDisabled: "#6b7782"
    readonly property color accent: "#3ecf8e"       // recommended action and hero
    readonly property color accentInk: "#0b1f17"
    readonly property color select: "#5aa9ff"       // inspected opponent, selected timeline step
    readonly property color felt: "#1b5a45"
    readonly property color rail: "#2a3a44"
    readonly property color slot: "#7fb5a0"
    readonly property color cardRed: "#c62828"
    readonly property color suitRed: "#ff8a80"
    readonly property color warning: "#e0b354"      // placeholder data, refused input
    readonly property color danger: "#ff6b6b"       // conflicting timeline step

    readonly property int body: 13
    readonly property int small: 12
    readonly property int headline: 30
    readonly property int radius: 8
}
