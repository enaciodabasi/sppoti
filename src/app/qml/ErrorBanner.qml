import QtQuick

Rectangle {
    id: root
    objectName: "errorBanner"
    property bool dismissed: false
    property string errorMessage: (typeof player !== "undefined" && player && player.errorBanner) ? player.errorBanner : ""
    visible: errorMessage.length > 0 && !dismissed
    height: visible ? 40 : 0
    color: theme.error
    clip: true

    Theme { id: theme }

    onErrorMessageChanged: if (errorMessage.length > 0) dismissed = false

    Row {
        anchors.centerIn: parent
        spacing: 16
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.errorMessage
            color: theme.textPrimary
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }
        Rectangle {
            id: retryBtn
            objectName: "retryButton"
            width: 64; height: 24; radius: theme.radius; color: theme.textPrimary
            anchors.verticalCenter: parent.verticalCenter
            Text { anchors.centerIn: parent; text: "Retry"; color: theme.background; font.pixelSize: 12; font.weight: Font.Bold }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: if (typeof player !== "undefined" && player) player.retryLastError()
            }
        }
        Rectangle {
            id: dismissBtn
            objectName: "dismissButton"
            width: 24; height: 24; radius: 12; color: "transparent"
            anchors.verticalCenter: parent.verticalCenter
            Text { anchors.centerIn: parent; text: "✕"; color: theme.textPrimary; font.pixelSize: 13 }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: root.dismissed = true
            }
        }
    }
}
