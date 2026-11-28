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
        width: Math.min(parent.width - 32, 340); height: 38; radius: 19; color: theme.surfaceElevated
        Text { anchors.left: parent.left; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: "🔍"; font.pixelSize: 13 }
        TextInput {
            id: searchInput
            anchors.left: parent.left; anchors.leftMargin: 34; anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter; color: theme.textPrimary; font.pixelSize: 13; clip: true
            onTextChanged: if (typeof library !== "undefined" && library) library.search(text)
            Text {
                anchors.fill: parent; text: "What do you want to play? (Ctrl+K)"; color: theme.textMuted; font.pixelSize: 13
                visible: !searchInput.text && !searchInput.activeFocus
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
