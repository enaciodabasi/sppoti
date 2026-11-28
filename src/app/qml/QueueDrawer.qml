import QtQuick

Rectangle {
    id: root
    objectName: "queueDrawer"
    property bool isOpen: true

    Theme { id: theme }

    width: isOpen ? theme.queueWidth : 0
    visible: width > 0
    color: theme.surface
    clip: true
    Behavior on width { NumberAnimation { duration: 180; easing.type: Easing.OutQuad } }

    Rectangle { anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 1; color: theme.border }
    Item {
        id: header
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 44
        Text { anchors.left: parent.left; anchors.leftMargin: 14; anchors.verticalCenter: parent.verticalCenter; text: "Queue"; color: theme.textPrimary; font.pixelSize: 15; font.weight: Font.Bold }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
            text: "✕"; color: theme.textSecondary; font.pixelSize: 13
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.isOpen = false }
        }
    }

    ListView {
        id: queueList
        anchors.top: header.bottom; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
        clip: true; reuseItems: true; model: typeof library !== "undefined" && library ? library.queueModel : null
        delegate: Rectangle {
            width: queueList.width; height: 44; color: qMouse.containsMouse ? theme.surfaceHover : "transparent"
            Row {
                anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; spacing: 10
                Image { width: 30; height: 30; anchors.verticalCenter: parent.verticalCenter; asynchronous: true; sourceSize: Qt.size(64, 64); source: model.artUrl ? ("image://art/" + model.artUrl) : "" }
                Column {
                    width: parent.width - 48; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: model.title || ""; color: model.isPlaying ? theme.accent : theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: model.artist || ""; color: theme.textSecondary; font.pixelSize: 11 }
                }
            }
            MouseArea { id: qMouse; anchors.fill: parent; hoverEnabled: true }
        }
    }
}
