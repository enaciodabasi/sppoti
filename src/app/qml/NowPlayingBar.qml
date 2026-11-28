import QtQuick

Rectangle {
    id: root
    objectName: "nowPlayingBar"
    signal toggleQueueRequested()

    Theme { id: theme }

    height: theme.nowPlayingHeight; color: theme.surface

    function formatTime(ms) {
        if (!ms || ms <= 0) return "0:00";
        var s = Math.floor(ms / 1000);
        return Math.floor(s / 60) + ":" + ((s % 60 < 10) ? "0" : "") + (s % 60);
    }

    Rectangle {
        id: accentTint; anchors.fill: parent
        color: (typeof player !== "undefined" && player) ? Qt.rgba(player.accentColor.r, player.accentColor.g, player.accentColor.b, 0.12) : "transparent"
        Behavior on color { ColorAnimation { duration: 350 } }
    }
    Rectangle { anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 1; color: theme.border }

    Row {
        anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16
        Item {
            width: parent.width * 0.28; height: parent.height
            Row {
                anchors.verticalCenter: parent.verticalCenter; spacing: 10; width: parent.width
                Image {
                    width: 48; height: 48; asynchronous: true; fillMode: Image.PreserveAspectCrop
                    source: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.artUrl) ? ("image://art/" + player.currentTrack.artUrl) : ""
                }
                Column {
                    width: parent.width - 58; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.title) ? player.currentTrack.title : "No track playing"; color: theme.textPrimary; font.pixelSize: 13; font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.artist) ? player.currentTrack.artist : ""; color: theme.textSecondary; font.pixelSize: 11 }
                }
            }
        }
        Item {
            width: parent.width * 0.44; height: parent.height
            Column {
                anchors.centerIn: parent; spacing: 4; width: parent.width
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter; spacing: 14
                    Text { text: "🔀"; opacity: (typeof player !== "undefined" && player && player.shuffle) ? 1.0 : 0.4; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter; MouseArea { anchors.fill: parent; onClicked: if (typeof player !== "undefined" && player) player.setShuffle(!player.shuffle) } }
                    Text { text: "⏮"; color: theme.textPrimary; font.pixelSize: 15; anchors.verticalCenter: parent.verticalCenter; MouseArea { anchors.fill: parent; onClicked: if (typeof player !== "undefined" && player) player.previousTrack() } }
                    Rectangle {
                        width: 30; height: 30; radius: 15; color: theme.textPrimary; anchors.verticalCenter: parent.verticalCenter
                        Text { anchors.centerIn: parent; text: (typeof player !== "undefined" && player && player.playing) ? "⏸" : "▶"; color: "#000000"; font.pixelSize: 13 }
                        MouseArea { anchors.fill: parent; onClicked: if (typeof player !== "undefined" && player) player.togglePlayPause() }
                    }
                    Text { text: "⏭"; color: theme.textPrimary; font.pixelSize: 15; anchors.verticalCenter: parent.verticalCenter; MouseArea { anchors.fill: parent; onClicked: if (typeof player !== "undefined" && player) player.nextTrack() } }
                    Text { text: "🔁"; opacity: (typeof player !== "undefined" && player && player.repeatMode > 0) ? 1.0 : 0.4; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter; MouseArea { anchors.fill: parent; onClicked: if (typeof player !== "undefined" && player) player.cycleRepeat() } }
                }
                Row {
                    id: progressRow; anchors.horizontalCenter: parent.horizontalCenter; width: parent.width - 24; spacing: 8
                    property int posMs: (typeof player !== "undefined" && player) ? player.positionMs : 0
                    property int durMs: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.durationMs) ? player.currentTrack.durationMs : 0
                    Text { text: root.formatTime(progressRow.posMs); color: theme.textSecondary; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
                    Rectangle {
                        width: parent.width - 70; height: 4; radius: 2; color: theme.surfaceHover; anchors.verticalCenter: parent.verticalCenter
                        Rectangle {
                            height: parent.height; radius: 2; color: theme.textPrimary
                            width: (progressRow.durMs > 0) ? Math.min(parent.width, parent.width * (progressRow.posMs / progressRow.durMs)) : 0
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof player !== "undefined" && player && progressRow.durMs > 0) player.seekMs(Math.floor((mouse.x / width) * progressRow.durMs))
                        }
                    }
                    Text { text: root.formatTime(progressRow.durMs); color: theme.textSecondary; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
                }
            }
        }
        Item {
            width: parent.width * 0.28; height: parent.height
            Row {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 10
                Text { text: "📋"; color: theme.textSecondary; font.pixelSize: 15; anchors.verticalCenter: parent.verticalCenter; MouseArea { anchors.fill: parent; onClicked: root.toggleQueueRequested() } }
                Text { text: (typeof player !== "undefined" && player && player.muted) ? "🔇" : "🔊"; color: theme.textSecondary; font.pixelSize: 15; anchors.verticalCenter: parent.verticalCenter; MouseArea { anchors.fill: parent; onClicked: if (typeof player !== "undefined" && player) player.setMuted(!player.muted) } }
                Rectangle {
                    width: 70; height: 4; radius: 2; color: theme.surfaceHover; anchors.verticalCenter: parent.verticalCenter
                    Rectangle {
                        height: parent.height; radius: 2; color: theme.textPrimary
                        width: (typeof player !== "undefined" && player) ? (player.muted ? 0 : parent.width * Math.max(0, Math.min(1, player.volume))) : 0
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof player !== "undefined" && player) player.setVolume(Math.max(0, Math.min(1, mouse.x / width)))
                    }
                }
            }
        }
    }
}
