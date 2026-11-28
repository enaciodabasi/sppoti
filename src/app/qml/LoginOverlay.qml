import QtQuick

Rectangle {
    id: root
    objectName: "loginOverlay"
    property string guidanceText: "Authenticate with Spotify to continue. Set SPPOTI_CLIENT_ID in your environment."
    visible: typeof library !== "undefined" && library ? !library.authenticated : true
    color: "#E6121212"
    z: 99

    Theme { id: theme }

    MouseArea {
        anchors.fill: parent
    }

    Column {
        anchors.centerIn: parent
        spacing: 16
        width: Math.min(parent.width - 40, 400)
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Welcome to Sppoti"
            color: theme.textPrimary; font.pixelSize: 26; font.weight: Font.Bold
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter
            text: root.guidanceText; color: theme.textSecondary; font.pixelSize: 13
        }
        Rectangle {
            id: loginBtn
            objectName: "loginButton"
            anchors.horizontalCenter: parent.horizontalCenter
            width: 180; height: 40; radius: 20; color: theme.accent
            Text { anchors.centerIn: parent; text: "Log In with Spotify"; color: "#000000"; font.pixelSize: 13; font.weight: Font.Bold }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: if (typeof library !== "undefined" && library) library.login()
            }
        }
    }
}
