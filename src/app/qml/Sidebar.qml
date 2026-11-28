import QtQuick

Rectangle {
    id: root
    objectName: "sidebar"
    property string currentView: "tracks"
    property string activePlaylistId: ""
    signal viewRequested(string view)
    signal playlistSelected(string playlistId)

    Theme { id: theme }

    width: theme.sidebarWidth; color: theme.background
    Rectangle { anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; width: 1; color: theme.border }

    Column {
        anchors.fill: parent; anchors.margins: 10; spacing: 6

        Row {
            spacing: 8; height: 34; leftPadding: 4
            Rectangle {
                width: 22; height: 22; radius: 11; color: theme.accent; anchors.verticalCenter: parent.verticalCenter
                Canvas {
                    anchors.fill: parent
                    onPaint: {
                        var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                        ctx.strokeStyle = "#000000"; ctx.lineWidth = 1.8; ctx.lineCap = "round";
                        ctx.beginPath(); ctx.arc(11, 15, 7.5, -2.15, -0.95); ctx.stroke();
                        ctx.beginPath(); ctx.arc(11, 15.5, 5.2, -2.15, -0.95); ctx.stroke();
                        ctx.beginPath(); ctx.arc(11, 16, 3.0, -2.15, -0.95); ctx.stroke();
                    }
                }
            }
            Text { text: "Sppoti"; color: theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
        }

        // Home nav item
        Rectangle {
            width: parent.width; height: 34; radius: theme.radius
            property bool active: root.currentView === "tracks" && root.activePlaylistId === ""
            color: active ? theme.surfaceElevated : (homeMa.containsMouse ? theme.surfaceHover : "transparent")
            Row {
                anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10; spacing: 10
                Canvas {
                    width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter
                    property color iconColor: parent.parent.active || homeMa.containsMouse ? theme.textPrimary : theme.textSecondary
                    onIconColorChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                        ctx.strokeStyle = iconColor; ctx.lineWidth = 1.6; ctx.lineJoin = "round";
                        ctx.beginPath(); ctx.moveTo(2.5, 7.5); ctx.lineTo(8, 2.5); ctx.lineTo(13.5, 7.5);
                        ctx.lineTo(13.5, 13.5); ctx.lineTo(9.8, 13.5); ctx.lineTo(9.8, 9.5); ctx.lineTo(6.2, 9.5); ctx.lineTo(6.2, 13.5); ctx.lineTo(2.5, 13.5); ctx.closePath(); ctx.stroke();
                    }
                }
                Text { text: "Home"; color: parent.parent.active || homeMa.containsMouse ? theme.textPrimary : theme.textSecondary; font.pixelSize: 13; font.weight: parent.parent.active ? Font.DemiBold : Font.Normal }
            }
            MouseArea {
                id: homeMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    root.activePlaylistId = "";
                    if (typeof library !== "undefined" && library) library.openHome();
                    root.currentView = "tracks"; root.viewRequested("tracks");
                }
            }
        }

        // Search nav item
        Rectangle {
            width: parent.width; height: 34; radius: theme.radius
            property bool active: root.currentView === "search"
            color: active ? theme.surfaceElevated : (searchNavMa.containsMouse ? theme.surfaceHover : "transparent")
            Row {
                anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10; spacing: 10
                Canvas {
                    width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter
                    property color iconColor: parent.parent.active || searchNavMa.containsMouse ? theme.textPrimary : theme.textSecondary
                    onIconColorChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                        ctx.strokeStyle = iconColor; ctx.lineWidth = 1.6; ctx.lineCap = "round";
                        ctx.beginPath(); ctx.arc(7, 7, 4.5, 0, Math.PI * 2); ctx.stroke();
                        ctx.beginPath(); ctx.moveTo(10.5, 10.5); ctx.lineTo(14, 14); ctx.stroke();
                    }
                }
                Text { text: "Search"; color: parent.parent.active || searchNavMa.containsMouse ? theme.textPrimary : theme.textSecondary; font.pixelSize: 13; font.weight: parent.parent.active ? Font.DemiBold : Font.Normal }
            }
            MouseArea {
                id: searchNavMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { root.currentView = "search"; root.viewRequested("search"); }
            }
        }

        Rectangle { width: parent.width; height: 1; color: theme.border }
        Text { leftPadding: 6; topPadding: 2; text: "PLAYLISTS"; color: theme.textMuted; font.pixelSize: 10; font.weight: Font.Bold }

        ListView {
            id: playlistList
            width: parent.width; height: Math.max(80, parent.height - 160); clip: true; spacing: 2
            model: typeof library !== "undefined" && library ? library.playlists : []
            delegate: Rectangle {
                property bool selected: root.currentView === "tracks" && root.activePlaylistId === (modelData.id || "")
                width: playlistList.width; height: 30; radius: theme.radius
                color: selected ? theme.surfaceElevated : (plm.containsMouse ? theme.surfaceHover : "transparent")
                Text {
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 8; verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight; text: modelData.name || ""
                    color: parent.selected ? theme.textPrimary : (plm.containsMouse ? theme.textPrimary : theme.textSecondary)
                    font.pixelSize: 12; font.weight: parent.selected ? Font.DemiBold : Font.Normal
                }
                MouseArea {
                    id: plm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.activePlaylistId = modelData.id || "";
                        if (typeof library !== "undefined" && library) library.selectPlaylist(modelData.id);
                        root.currentView = "tracks";
                        root.playlistSelected(modelData.id || "");
                    }
                }
            }
        }
    }
}
