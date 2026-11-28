import QtQuick

Rectangle {
    id: root
    objectName: "sidebar"
    property string currentView: "tracks"
    signal viewRequested(string view)

    Theme { id: theme }

    width: theme.sidebarWidth; color: theme.background
    Rectangle { anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 1; color: theme.border }

    Column {
        anchors.fill: parent; anchors.margins: 10; spacing: 8
        Row {
            spacing: 6; height: 32
            Text { text: "🟢"; font.pixelSize: 16; anchors.verticalCenter: parent.verticalCenter }
            Text { text: "Sppoti"; color: theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
        }
        Rectangle {
            width: parent.width; height: 32; radius: theme.radius; color: root.currentView === "tracks" ? theme.surfaceHover : "transparent"
            Text { anchors.left: parent.left; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: "🏠  Home"; color: root.currentView === "tracks" ? theme.textPrimary : theme.textSecondary; font.pixelSize: 13 }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.currentView = "tracks"; root.viewRequested("tracks"); } }
        }
        Rectangle {
            width: parent.width; height: 32; radius: theme.radius; color: root.currentView === "search" ? theme.surfaceHover : "transparent"
            Text { anchors.left: parent.left; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: "🔍  Search"; color: root.currentView === "search" ? theme.textPrimary : theme.textSecondary; font.pixelSize: 13 }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.currentView = "search"; root.viewRequested("search"); } }
        }
        Rectangle { width: parent.width; height: 1; color: theme.border }
        Text { text: "PLAYLISTS"; color: theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold }
        ListView {
            id: playlistList
            width: parent.width; height: Math.max(80, parent.height - 160); clip: true
            model: typeof library !== "undefined" && library ? library.playlists : []
            delegate: Rectangle {
                width: playlistList.width; height: 28; radius: theme.radius; color: plm.containsMouse ? theme.surfaceHover : "transparent"
                Text { anchors.fill: parent; anchors.leftMargin: 6; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.name || ""; color: theme.textSecondary; font.pixelSize: 12 }
                MouseArea {
                    id: plm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof library !== "undefined" && library) library.selectPlaylist(modelData.id);
                        root.currentView = "tracks"; root.viewRequested("tracks");
                    }
                }
            }
        }
    }
}
