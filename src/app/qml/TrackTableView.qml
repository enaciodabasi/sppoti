import QtQuick

Item {
    id: root
    objectName: "trackTableView"
    property var model: typeof library !== "undefined" && library ? library.activeTracksModel : null

    Theme { id: theme }

    function formatTime(ms) {
        if (!ms || ms <= 0) return "0:00";
        var s = Math.floor(ms / 1000);
        return Math.floor(s / 60) + ":" + ((s % 60 < 10) ? "0" : "") + (s % 60);
    }

    Rectangle {
        id: header
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
        height: 32; color: "transparent"
        Row {
            anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 12
            Text { width: 32; text: "#"; color: theme.textSecondary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
            Text { width: parent.width * 0.45; text: "Title"; color: theme.textSecondary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
            Text { width: parent.width * 0.32; text: "Album"; color: theme.textSecondary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
            Text { width: 50; text: "Duration"; color: theme.textSecondary; font.pixelSize: 12; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter }
        }
    }

    ListView {
        id: trackList
        anchors.top: header.bottom; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
        clip: true; reuseItems: true; model: root.model
        delegate: Rectangle {
            width: trackList.width; height: theme.trackRowHeight; radius: theme.radius
            color: rowMouse.containsMouse ? theme.surfaceHover : "transparent"
            Row {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 12
                Text {
                    width: 32; text: model.isPlaying ? "▶" : (index + 1)
                    color: model.isPlaying ? theme.accent : theme.textSecondary; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter
                }
                Image {
                    width: 38; height: 38; anchors.verticalCenter: parent.verticalCenter
                    asynchronous: true; fillMode: Image.PreserveAspectCrop
                    source: model.artUrl ? ("image://art/" + model.artUrl) : ""
                }
                Column {
                    width: parent.width * 0.45 - 50; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: model.title || ""; color: model.isPlaying ? theme.accent : theme.textPrimary; font.pixelSize: 13; font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: model.artist || ""; color: theme.textSecondary; font.pixelSize: 11 }
                }
                Text { width: parent.width * 0.32; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: model.album || ""; color: theme.textSecondary; font.pixelSize: 12 }
                Text { width: 50; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: root.formatTime(model.durationMs); color: theme.textSecondary; font.pixelSize: 12 }
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onDoubleClicked: if (typeof player !== "undefined" && player) player.playTrack(model.uri)
            }
        }
    }
}
