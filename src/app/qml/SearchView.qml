import QtQuick

Item {
    id: root
    objectName: "searchView"
    function focusSearch() { searchInput.forceActiveFocus(); }

    Theme { id: theme }

    function formatTime(ms) {
        if (!ms || ms <= 0) return "0:00";
        var s = Math.floor(ms / 1000);
        return Math.floor(s / 60) + ":" + ((s % 60 < 10) ? "0" : "") + (s % 60);
    }

    Rectangle {
        id: searchBox
        anchors.top: parent.top; anchors.left: parent.left; anchors.margins: 16
        width: Math.min(parent.width - 32, 360); height: 38; radius: 19; color: theme.surfaceElevated
        border.width: searchInput.activeFocus ? 1 : 0; border.color: theme.textSecondary
        Canvas {
            width: 15; height: 15; anchors.left: parent.left; anchors.leftMargin: 13; anchors.verticalCenter: parent.verticalCenter
            onPaint: {
                var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                ctx.strokeStyle = theme.textSecondary; ctx.lineWidth = 1.6; ctx.lineCap = "round";
                ctx.beginPath(); ctx.arc(6.5, 6.5, 4.2, 0, Math.PI * 2); ctx.stroke();
                ctx.beginPath(); ctx.moveTo(9.8, 9.8); ctx.lineTo(13.2, 13.2); ctx.stroke();
            }
        }
        TextInput {
            id: searchInput
            anchors.left: parent.left; anchors.leftMargin: 36; anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter; color: theme.textPrimary; font.pixelSize: 13; clip: true
            onTextChanged: searchDebounce.restart()
            onAccepted: {
                searchDebounce.stop();
                var q = text.trim();
                if (typeof library !== "undefined" && library && q.length > 0) library.search(q);
            }
            Text {
                anchors.fill: parent; text: "What do you want to play? (Ctrl+K)"; color: theme.textMuted; font.pixelSize: 13
                visible: !searchInput.text && !searchInput.activeFocus
            }
        }
    }

    Timer {
        id: searchDebounce
        interval: 350
        repeat: false
        onTriggered: {
            if (typeof library === "undefined" || !library) return;
            var q = searchInput.text.trim();
            if (q.length === 0) {
                library.search("");
            } else if (q.length >= 2) {
                library.search(q);
            }
        }
    }

    ListView {
        id: resultsList
        anchors.top: searchBox.bottom; anchors.topMargin: 12; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
        clip: true; reuseItems: true; model: typeof library !== "undefined" && library ? library.searchResultsModel : null
        delegate: Rectangle {
            width: resultsList.width; height: 48; radius: theme.radius
            color: mouseArea.containsMouse ? theme.surfaceHover : "transparent"
            Row {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 12
                Image {
                    width: 34; height: 34; anchors.verticalCenter: parent.verticalCenter
                    asynchronous: true; fillMode: Image.PreserveAspectCrop
                    source: model.artUrl ? ("image://art/" + model.artUrl) : ""
                }
                Column {
                    width: parent.width - 110; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: model.title || ""; color: model.isPlaying ? theme.accent : theme.textPrimary; font.pixelSize: 13; font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: (model.artist || "") + " • " + (model.album || ""); color: theme.textSecondary; font.pixelSize: 11 }
                }
                Text { width: 50; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: root.formatTime(model.durationMs); color: theme.textSecondary; font.pixelSize: 12 }
            }
            MouseArea {
                id: mouseArea
                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onDoubleClicked: if (typeof player !== "undefined" && player) player.playTrack(model.uri)
            }
        }
    }
}
