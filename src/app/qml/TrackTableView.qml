import QtQuick

Item {
    id: root
    objectName: "trackTableView"
    property var model: typeof library !== "undefined" && library ? library.activeTracksModel : null
    property bool showAllAlbums: false
    signal albumOpened(var albumData)

    Theme { id: theme }

    Connections {
        target: typeof library !== "undefined" ? library : null
        function onActiveViewChanged() { root.showAllAlbums = false; }
    }

    function formatTime(ms) {
        if (!ms || ms <= 0) return "0:00";
        var s = Math.floor(ms / 1000);
        return Math.floor(s / 60) + ":" + ((s % 60 < 10) ? "0" : "") + (s % 60);
    }

    // Detail view header (Album / Artist / Playlist / Liked Songs)
    Item {
        id: detailBanner
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
        height: (typeof library !== "undefined" && library && library.activeTitle) ? 108 : 0
        visible: height > 0
        Row {
            anchors.fill: parent; anchors.margins: 16; spacing: 16
            Rectangle {
                width: 76; height: 76
                radius: (typeof library !== "undefined" && library && library.activeKind === "artist") ? 38 : 8
                color: theme.surfaceElevated; clip: true
                visible: typeof library !== "undefined" && library && library.activeArtUrl !== ""
                anchors.verticalCenter: parent.verticalCenter
                Image {
                    anchors.fill: parent; asynchronous: true; fillMode: Image.PreserveAspectCrop
                    sourceSize: Qt.size(152, 152)
                    source: (typeof library !== "undefined" && library && library.activeArtUrl) ? ("image://art/" + library.activeArtUrl) : ""
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter; spacing: 4; width: parent.width - 210
                Text {
                    text: (typeof library !== "undefined" && library && library.activeKind) ? library.activeKind.toUpperCase() : ""
                    color: theme.textSecondary; font.pixelSize: 10; font.weight: Font.Bold
                    visible: text !== ""
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: (typeof library !== "undefined" && library) ? library.activeTitle : ""
                    color: theme.textPrimary; font.pixelSize: 22; font.weight: Font.Bold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: (typeof library !== "undefined" && library) ? library.activeSubtitle : ""
                    color: theme.textSecondary; font.pixelSize: 12
                    visible: text !== ""
                }
            }
            Rectangle {
                id: headerPlayBtn
                width: 84; height: 34; radius: 17; color: theme.accent
                anchors.verticalCenter: parent.verticalCenter
                visible: trackList.count > 0 && !root.showAllAlbums
                scale: hPlayMa.pressed ? 0.95 : (hPlayMa.containsMouse ? 1.05 : 1.0)
                Behavior on scale { NumberAnimation { duration: 100 } }
                Row {
                    anchors.centerIn: parent; spacing: 6
                    Canvas {
                        width: 12; height: 12; anchors.verticalCenter: parent.verticalCenter
                        onPaint: {
                            var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                            ctx.fillStyle = "#000000";
                            ctx.beginPath(); ctx.moveTo(2, 1); ctx.lineTo(11, 6); ctx.lineTo(2, 11); ctx.closePath(); ctx.fill();
                        }
                    }
                    Text { text: "Play"; color: "#000000"; font.pixelSize: 13; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
                }
                MouseArea {
                    id: hPlayMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: if (typeof library !== "undefined" && library) library.playActiveView()
                }
            }
        }
        // Subtle animated loading bar while fetching playlist/album/artist
        Rectangle {
            anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
            height: 2; color: theme.surfaceElevated; clip: true
            visible: typeof library !== "undefined" && library && library.loadingView
            Rectangle {
                id: loadingBar
                width: parent.width * 0.35; height: parent.height; radius: 1; color: theme.accent
                SequentialAnimation on x {
                    running: typeof library !== "undefined" && library && library.loadingView
                    loops: Animation.Infinite
                    NumberAnimation { from: -detailBanner.width * 0.35; to: detailBanner.width; duration: 1100; easing.type: Easing.InOutQuad }
                }
            }
        }
    }

    // Artist Albums compact shelf (shown on Artist detail page when !showAllAlbums)
    Column {
        id: artistAlbumsShelf
        anchors.top: detailBanner.bottom; anchors.left: parent.left; anchors.right: parent.right
        spacing: 8
        property bool hasAlbums: typeof library !== "undefined" && library && library.activeAlbums.length > 0
        height: (hasAlbums && !root.showAllAlbums) ? 198 : 0
        visible: hasAlbums && !root.showAllAlbums

        Item {
            width: parent.width; height: 24
            Text {
                anchors.left: parent.left; anchors.leftMargin: 16; anchors.verticalCenter: parent.verticalCenter
                text: "Albums (" + ((typeof library !== "undefined" && library) ? library.activeAlbums.length : 0) + ")"
                color: theme.textPrimary; font.pixelSize: 15; font.weight: Font.Bold
            }
            Rectangle {
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                width: allAlbTxt.implicitWidth + 20; height: 24; radius: 12
                color: allAlbMa.containsMouse ? theme.surfaceHover : theme.surfaceElevated
                Text {
                    id: allAlbTxt; anchors.centerIn: parent; text: "All Albums"
                    color: theme.textPrimary; font.pixelSize: 11; font.weight: Font.DemiBold
                }
                MouseArea {
                    id: allAlbMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: root.showAllAlbums = true
                }
            }
        }

        ListView {
            width: parent.width; height: 166; orientation: ListView.Horizontal; spacing: 12
            leftMargin: 16; rightMargin: 16; clip: true; reuseItems: true
            model: typeof library !== "undefined" && library ? library.activeAlbums : []
            delegate: Rectangle {
                width: 132; height: 162; radius: 8
                color: aaMa.containsMouse ? theme.surfaceHover : theme.surface
                Column {
                    anchors.fill: parent; anchors.margins: 9; spacing: 5
                    Rectangle {
                        width: 114; height: 114; radius: 6; color: theme.surfaceElevated; clip: true
                        Image {
                            anchors.fill: parent; asynchronous: true; cache: false; fillMode: Image.PreserveAspectCrop
                            sourceSize: Qt.size(228, 228)
                            source: modelData.artUrl ? ("image://art/" + modelData.artUrl) : ""
                        }
                    }
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.name || ""; color: theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: modelData.releaseDate ? modelData.releaseDate.slice(0, 4) : ""
                        color: theme.textSecondary; font.pixelSize: 11
                    }
                }
                MouseArea {
                    id: aaMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof library !== "undefined" && library) library.openAlbum(modelData);
                        root.albumOpened(modelData);
                    }
                }
            }
        }
    }

    // Full-page responsive All Albums grid (row by row)
    Item {
        id: allAlbumsPage
        anchors.top: detailBanner.bottom; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
        visible: root.showAllAlbums

        Item {
            id: allAlbumsBar
            anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 34
            Rectangle {
                anchors.left: parent.left; anchors.leftMargin: 16; anchors.verticalCenter: parent.verticalCenter
                width: backTxt.implicitWidth + 20; height: 26; radius: 13
                color: backMa.containsMouse ? theme.surfaceHover : theme.surfaceElevated
                Text {
                    id: backTxt; anchors.centerIn: parent; text: "← Back to Artist"
                    color: theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold
                }
                MouseArea {
                    id: backMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: root.showAllAlbums = false
                }
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                text: ((typeof library !== "undefined" && library) ? library.activeAlbums.length : 0) + " albums"
                color: theme.textSecondary; font.pixelSize: 12
            }
        }

        GridView {
            id: allAlbumsGrid
            anchors.top: allAlbumsBar.bottom; anchors.topMargin: 8; anchors.bottom: parent.bottom
            anchors.left: parent.left; anchors.leftMargin: 16; anchors.right: parent.right; anchors.rightMargin: 8
            clip: true
            cellWidth: 152; cellHeight: 186
            model: typeof library !== "undefined" && library ? library.activeAlbums : []
            delegate: Item {
                width: allAlbumsGrid.cellWidth; height: allAlbumsGrid.cellHeight
                Rectangle {
                    width: 140; height: 174; radius: 8
                    color: gMa.containsMouse ? theme.surfaceHover : theme.surface
                    Column {
                        anchors.fill: parent; anchors.margins: 10; spacing: 6
                        Rectangle {
                            width: 120; height: 120; radius: 6; color: theme.surfaceElevated; clip: true
                            Image {
                                anchors.fill: parent; asynchronous: true; cache: false; fillMode: Image.PreserveAspectCrop
                                sourceSize: Qt.size(240, 240)
                                source: modelData.artUrl ? ("image://art/" + modelData.artUrl) : ""
                            }
                        }
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.name || ""; color: theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: modelData.releaseDate ? modelData.releaseDate.slice(0, 4) : ""
                            color: theme.textSecondary; font.pixelSize: 11
                        }
                    }
                    MouseArea {
                        id: gMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.showAllAlbums = false;
                            if (typeof library !== "undefined" && library) library.openAlbum(modelData);
                            root.albumOpened(modelData);
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        id: header
        anchors.top: artistAlbumsShelf.bottom; anchors.left: parent.left; anchors.right: parent.right
        height: 32; color: "transparent"
        visible: !root.showAllAlbums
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
        visible: !root.showAllAlbums
        delegate: Rectangle {
            width: trackList.width; height: theme.trackRowHeight; radius: theme.radius
            color: rowMouse.containsMouse ? theme.surfaceHover : "transparent"
            Row {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 12
                Text {
                    width: 32; text: model.isPlaying ? "▶" : (index + 1)
                    color: model.isPlaying ? theme.accent : theme.textSecondary; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter
                }
                Rectangle {
                    width: 38; height: 38; radius: 4; color: theme.surfaceElevated; clip: true; anchors.verticalCenter: parent.verticalCenter
                    Image {
                        anchors.fill: parent; asynchronous: true; cache: false; fillMode: Image.PreserveAspectCrop
                        sourceSize: Qt.size(76, 76)
                        source: model.artUrl ? ("image://art/" + model.artUrl) : ""
                    }
                }
                Column {
                    width: parent.width * 0.45 - 50; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: model.title || ""; color: model.isPlaying ? theme.accent : theme.textPrimary; font.pixelSize: 13; font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: model.artist || ""; color: theme.textSecondary; font.pixelSize: 11 }
                }
                Text { width: parent.width * 0.32 - 34; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: model.album || ""; color: theme.textSecondary; font.pixelSize: 12 }
                Rectangle {
                    width: 24; height: 24; radius: 12; anchors.verticalCenter: parent.verticalCenter
                    color: addQMa.containsMouse ? theme.surfaceElevated : "transparent"
                    opacity: (rowMouse.containsMouse || addQMa.containsMouse) ? 1.0 : 0.0
                    Text { anchors.centerIn: parent; text: "+"; color: addQMa.containsMouse ? theme.accent : theme.textSecondary; font.pixelSize: 15; font.weight: Font.Bold }
                    MouseArea {
                        id: addQMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof library !== "undefined" && library) library.enqueueTrackByUri(model.uri)
                    }
                }
                Text { width: 50; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: root.formatTime(model.durationMs); color: theme.textSecondary; font.pixelSize: 12 }
            }
            MouseArea {
                id: rowMouse
                anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; anchors.rightMargin: 86
                hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onDoubleClicked: if (typeof player !== "undefined" && player) player.playTrack(model.uri)
            }
        }
    }
}
