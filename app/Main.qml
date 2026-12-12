import QtQuick
import PokerAdvisor

Window {
    width: 1360
    height: 1000
    visible: true
    title: qsTr("Poker Advisor")
    color: Theme.page

    MainScreen {
        objectName: "mainScreen"
        anchors.fill: parent
        databasePath: Qt.application.arguments.indexOf("--database") >= 0
                      ? Qt.application.arguments[Qt.application.arguments.indexOf("--database") + 1] : ""
    }
}
