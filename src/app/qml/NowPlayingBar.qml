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

        // Left: Track info
        Item {
            width: parent.width * 0.28; height: parent.height
            Row {
                anchors.verticalCenter: parent.verticalCenter; spacing: 12; width: parent.width
                Rectangle {
                    width: 50; height: 50; radius: 6; color: theme.surfaceElevated; clip: true
                    Image {
                        anchors.fill: parent; asynchronous: true; fillMode: Image.PreserveAspectCrop
                        sourceSize: Qt.size(100, 100)
                        source: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.artUrl) ? ("image://art/" + player.currentTrack.artUrl) : ""
                    }
                }
                Column {
                    width: parent.width - 62; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.title) ? player.currentTrack.title : "No track playing"
                        color: theme.textPrimary; font.pixelSize: 13; font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.artist) ? player.currentTrack.artist : ""
                        color: theme.textSecondary; font.pixelSize: 11
                    }
                }
            }
        }

        // Center: Transport controls + progress slider
        Item {
            width: parent.width * 0.44; height: parent.height
            Column {
                anchors.centerIn: parent; spacing: 6; width: parent.width

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter; spacing: 14

                    // Shuffle button
                    Item {
                        width: 32; height: 32; anchors.verticalCenter: parent.verticalCenter
                        property bool active: typeof player !== "undefined" && player && player.shuffle
                        Rectangle {
                            anchors.fill: parent; radius: 16
                            color: shufMa.containsMouse ? theme.surfaceHover : "transparent"
                        }
                        Canvas {
                            id: shufCanvas; width: 16; height: 16; anchors.centerIn: parent
                            property color strokeColor: parent.active ? theme.accent : (shufMa.containsMouse ? theme.textPrimary : theme.textSecondary)
                            onStrokeColorChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                                ctx.strokeStyle = strokeColor; ctx.lineWidth = 1.6; ctx.lineCap = "round"; ctx.lineJoin = "round";
                                ctx.beginPath(); ctx.moveTo(2, 4); ctx.lineTo(5, 4); ctx.lineTo(11, 12); ctx.lineTo(14, 12); ctx.stroke();
                                ctx.beginPath(); ctx.moveTo(2, 12); ctx.lineTo(5, 12); ctx.lineTo(11, 4); ctx.lineTo(14, 4); ctx.stroke();
                                ctx.beginPath(); ctx.moveTo(12, 2.2); ctx.lineTo(14.2, 4); ctx.lineTo(12, 5.8); ctx.stroke();
                                ctx.beginPath(); ctx.moveTo(12, 10.2); ctx.lineTo(14.2, 12); ctx.lineTo(12, 13.8); ctx.stroke();
                            }
                        }
                        Rectangle {
                            width: 4; height: 4; radius: 2; color: theme.accent
                            anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 1
                            visible: parent.active
                        }
                        MouseArea {
                            id: shufMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof player !== "undefined" && player) player.setShuffle(!player.shuffle)
                        }
                    }

                    // Previous button
                    Item {
                        width: 32; height: 32; anchors.verticalCenter: parent.verticalCenter
                        Rectangle { anchors.fill: parent; radius: 16; color: prevMa.containsMouse ? theme.surfaceHover : "transparent" }
                        Canvas {
                            width: 16; height: 16; anchors.centerIn: parent
                            property color fillColor: prevMa.containsMouse ? theme.textPrimary : theme.textSecondary
                            onFillColorChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                                ctx.fillStyle = fillColor;
                                ctx.fillRect(2.5, 3, 2, 10);
                                ctx.beginPath(); ctx.moveTo(13, 3); ctx.lineTo(5.5, 8); ctx.lineTo(13, 13); ctx.closePath(); ctx.fill();
                            }
                        }
                        MouseArea {
                            id: prevMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof player !== "undefined" && player) player.previousTrack()
                        }
                    }

                    // Play / Pause primary pill button
                    Rectangle {
                        id: playBtn
                        width: 34; height: 34; radius: 17; color: theme.textPrimary
                        anchors.verticalCenter: parent.verticalCenter
                        scale: playMa.pressed ? 0.94 : (playMa.containsMouse ? 1.06 : 1.0)
                        Behavior on scale { NumberAnimation { duration: 100 } }
                        Canvas {
                            width: 16; height: 16; anchors.centerIn: parent
                            property bool isPlaying: typeof player !== "undefined" && player && player.playing
                            onIsPlayingChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                                ctx.fillStyle = "#000000";
                                if (isPlaying) {
                                    ctx.fillRect(3.5, 2.5, 3.2, 11);
                                    ctx.fillRect(9.3, 2.5, 3.2, 11);
                                } else {
                                    ctx.beginPath(); ctx.moveTo(4.5, 2.5); ctx.lineTo(13.5, 8); ctx.lineTo(4.5, 13.5); ctx.closePath(); ctx.fill();
                                }
                            }
                        }
                        MouseArea {
                            id: playMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof player !== "undefined" && player) player.togglePlayPause()
                        }
                    }

                    // Next button
                    Item {
                        width: 32; height: 32; anchors.verticalCenter: parent.verticalCenter
                        Rectangle { anchors.fill: parent; radius: 16; color: nextMa.containsMouse ? theme.surfaceHover : "transparent" }
                        Canvas {
                            width: 16; height: 16; anchors.centerIn: parent
                            property color fillColor: nextMa.containsMouse ? theme.textPrimary : theme.textSecondary
                            onFillColorChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                                ctx.fillStyle = fillColor;
                                ctx.fillRect(11.5, 3, 2, 10);
                                ctx.beginPath(); ctx.moveTo(3, 3); ctx.lineTo(10.5, 8); ctx.lineTo(3, 13); ctx.closePath(); ctx.fill();
                            }
                        }
                        MouseArea {
                            id: nextMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof player !== "undefined" && player) player.nextTrack()
                        }
                    }

                    // Repeat button
                    Item {
                        width: 32; height: 32; anchors.verticalCenter: parent.verticalCenter
                        property int mode: (typeof player !== "undefined" && player) ? player.repeatMode : 0
                        property bool active: mode > 0
                        Rectangle { anchors.fill: parent; radius: 16; color: repMa.containsMouse ? theme.surfaceHover : "transparent" }
                        Canvas {
                            width: 16; height: 16; anchors.centerIn: parent
                            property color strokeColor: parent.active ? theme.accent : (repMa.containsMouse ? theme.textPrimary : theme.textSecondary)
                            onStrokeColorChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                                ctx.strokeStyle = strokeColor; ctx.lineWidth = 1.6; ctx.lineCap = "round"; ctx.lineJoin = "round";
                                ctx.beginPath(); ctx.moveTo(3, 7); ctx.lineTo(3, 5); ctx.quadraticCurveTo(3, 3.5, 4.5, 3.5); ctx.lineTo(12.5, 3.5); ctx.stroke();
                                ctx.beginPath(); ctx.moveTo(10.5, 1.8); ctx.lineTo(12.8, 3.5); ctx.lineTo(10.5, 5.2); ctx.stroke();
                                ctx.beginPath(); ctx.moveTo(13, 9); ctx.lineTo(13, 11); ctx.quadraticCurveTo(13, 12.5, 11.5, 12.5); ctx.lineTo(3.5, 12.5); ctx.stroke();
                                ctx.beginPath(); ctx.moveTo(5.5, 10.8); ctx.lineTo(3.2, 12.5); ctx.lineTo(5.5, 14.2); ctx.stroke();
                            }
                        }
                        Rectangle {
                            width: 4; height: 4; radius: 2; color: theme.accent
                            anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 1
                            visible: parent.active
                        }
                        MouseArea {
                            id: repMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof player !== "undefined" && player) player.cycleRepeat()
                        }
                    }
                }

                // Interactive seek bar
                Row {
                    id: progressRow; anchors.horizontalCenter: parent.horizontalCenter; width: parent.width - 24; spacing: 8
                    property bool dragging: false
                    property real dragRatio: 0
                    property int durMs: (typeof player !== "undefined" && player && player.currentTrack && player.currentTrack.durationMs) ? player.currentTrack.durationMs : 0
                    property int posMs: dragging ? Math.floor(dragRatio * durMs) : ((typeof player !== "undefined" && player) ? player.positionMs : 0)
                    property real ratio: durMs > 0 ? Math.max(0, Math.min(1, posMs / durMs)) : 0

                    Text { width: 34; horizontalAlignment: Text.AlignRight; text: root.formatTime(progressRow.posMs); color: theme.textSecondary; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
                    Item {
                        id: seekTrackArea
                        width: parent.width - 84; height: 16; anchors.verticalCenter: parent.verticalCenter
                        property bool active: seekMa.containsMouse || progressRow.dragging
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: theme.surfaceElevated
                            Rectangle {
                                width: parent.width * progressRow.ratio; height: parent.height; radius: 2
                                color: seekTrackArea.active ? theme.accent : theme.textPrimary
                            }
                        }
                        Rectangle {
                            width: 12; height: 12; radius: 6; color: theme.textPrimary
                            anchors.verticalCenter: parent.verticalCenter
                            x: Math.max(0, Math.min(parent.width - width, parent.width * progressRow.ratio - width / 2))
                            opacity: seekTrackArea.active && progressRow.durMs > 0 ? 1.0 : 0.0
                            Behavior on opacity { NumberAnimation { duration: 100 } }
                        }
                        MouseArea {
                            id: seekMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            function ratioAt(mx) { return Math.max(0, Math.min(1, mx / Math.max(1, width))); }
                            onPressed: function(mouse) {
                                if (progressRow.durMs <= 0) return;
                                progressRow.dragging = true;
                                progressRow.dragRatio = ratioAt(mouse.x);
                            }
                            onPositionChanged: function(mouse) {
                                if (progressRow.dragging) progressRow.dragRatio = ratioAt(mouse.x);
                            }
                            onReleased: function(mouse) {
                                if (!progressRow.dragging) return;
                                var r = ratioAt(mouse.x);
                                progressRow.dragging = false;
                                if (typeof player !== "undefined" && player && progressRow.durMs > 0) {
                                    player.seekMs(Math.floor(r * progressRow.durMs));
                                }
                            }
                        }
                    }
                    Text { width: 34; text: root.formatTime(progressRow.durMs); color: theme.textSecondary; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
                }
            }
        }

        // Right: Queue + Mute + interactive Volume slider
        Item {
            width: parent.width * 0.28; height: parent.height
            Row {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 8

                // Queue button
                Item {
                    width: 30; height: 30; anchors.verticalCenter: parent.verticalCenter
                    Rectangle { anchors.fill: parent; radius: 15; color: qMa.containsMouse ? theme.surfaceHover : "transparent" }
                    Canvas {
                        width: 16; height: 16; anchors.centerIn: parent
                        property color strokeColor: qMa.containsMouse ? theme.textPrimary : theme.textSecondary
                        onStrokeColorChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                            ctx.strokeStyle = strokeColor; ctx.lineWidth = 1.6; ctx.lineCap = "round";
                            ctx.beginPath(); ctx.moveTo(2.5, 4); ctx.lineTo(13.5, 4); ctx.stroke();
                            ctx.beginPath(); ctx.moveTo(2.5, 8); ctx.lineTo(13.5, 8); ctx.stroke();
                            ctx.beginPath(); ctx.moveTo(2.5, 12); ctx.lineTo(9.5, 12); ctx.stroke();
                        }
                    }
                    MouseArea {
                        id: qMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: root.toggleQueueRequested()
                    }
                }

                // Mute / Speaker button
                Item {
                    width: 30; height: 30; anchors.verticalCenter: parent.verticalCenter
                    property bool isMuted: (typeof player !== "undefined" && player) ? (player.muted || player.volume <= 0.001) : false
                    Rectangle { anchors.fill: parent; radius: 15; color: muteMa.containsMouse ? theme.surfaceHover : "transparent" }
                    Canvas {
                        width: 16; height: 16; anchors.centerIn: parent
                        property bool muted: parent.isMuted
                        property color iconColor: muteMa.containsMouse ? theme.textPrimary : theme.textSecondary
                        onMutedChanged: requestPaint()
                        onIconColorChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                            ctx.fillStyle = iconColor; ctx.strokeStyle = iconColor; ctx.lineWidth = 1.5; ctx.lineCap = "round";
                            ctx.beginPath(); ctx.moveTo(2, 6); ctx.lineTo(5, 6); ctx.lineTo(8.5, 3); ctx.lineTo(8.5, 13); ctx.lineTo(5, 10); ctx.lineTo(2, 10); ctx.closePath(); ctx.fill();
                            if (muted) {
                                ctx.beginPath(); ctx.moveTo(11, 5.5); ctx.lineTo(14.5, 10.5); ctx.stroke();
                                ctx.beginPath(); ctx.moveTo(14.5, 5.5); ctx.lineTo(11, 10.5); ctx.stroke();
                            } else {
                                ctx.beginPath(); ctx.arc(9.5, 8, 2.8, -0.75, 0.75); ctx.stroke();
                                ctx.beginPath(); ctx.arc(9.5, 8, 5.0, -0.8, 0.8); ctx.stroke();
                            }
                        }
                    }
                    MouseArea {
                        id: muteMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof player !== "undefined" && player) player.setMuted(!player.muted)
                    }
                }

                // Interactive volume slider
                Item {
                    id: volArea
                    width: 96; height: 16; anchors.verticalCenter: parent.verticalCenter
                    property real level: (typeof player !== "undefined" && player) ? (player.muted ? 0 : Math.max(0, Math.min(1, player.volume))) : 0
                    property bool active: volMa.containsMouse || volMa.pressed

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: theme.surfaceElevated
                        Rectangle {
                            width: parent.width * volArea.level; height: parent.height; radius: 2
                            color: volArea.active ? theme.accent : theme.textPrimary
                        }
                    }
                    Rectangle {
                        width: 12; height: 12; radius: 6; color: theme.textPrimary
                        anchors.verticalCenter: parent.verticalCenter
                        x: Math.max(0, Math.min(parent.width - width, parent.width * volArea.level - width / 2))
                        opacity: volArea.active ? 1.0 : 0.0
                        Behavior on opacity { NumberAnimation { duration: 100 } }
                    }
                    MouseArea {
                        id: volMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        function applyVolume(mx) {
                            if (typeof player === "undefined" || !player) return;
                            var v = Math.max(0, Math.min(1, mx / Math.max(1, width)));
                            if (player.muted && v > 0) player.setMuted(false);
                            player.setVolume(v);
                        }
                        onPressed: function(mouse) { applyVolume(mouse.x); }
                        onPositionChanged: function(mouse) { if (pressed) applyVolume(mouse.x); }
                    }
                }
            }
        }
    }
}
