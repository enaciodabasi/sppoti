import QtQuick

Item {
    id: root
    objectName: "searchView"
    signal albumOpened(var albumData)
    signal artistOpened(var artistData)
    function focusSearch() { searchInput.forceActiveFocus(); }
    onVisibleChanged: if (!visible) searchInput.focus = false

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
                searchInput.focus = false;
            }
            Keys.onEscapePressed: searchInput.focus = false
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

    Flickable {
        id: searchScroll
        anchors.top: searchBox.bottom; anchors.topMargin: 12; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
        clip: true
        contentWidth: width
        contentHeight: contentCol.implicitHeight + 24

        Column {
            id: contentCol
            width: searchScroll.width
            spacing: 18

            // Artists shelf
            Column {
                width: parent.width; spacing: 8
                visible: typeof library !== "undefined" && library && library.searchArtists.length > 0
                Text { leftPadding: 16; text: "Artists"; color: theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold }
                ListView {
                    id: artistShelf
                    width: parent.width; height: 148; orientation: ListView.Horizontal; spacing: 12
                    leftMargin: 16; rightMargin: 16; clip: true
                    model: typeof library !== "undefined" && library ? library.searchArtists : []
                    delegate: Rectangle {
                        width: 124; height: 144; radius: 8
                        color: artMa.containsMouse ? theme.surfaceHover : theme.surface
                        Column {
                            anchors.fill: parent; anchors.margins: 10; spacing: 8
                            Rectangle {
                                width: 92; height: 92; radius: 46; color: theme.surfaceElevated; clip: true
                                anchors.horizontalCenter: parent.horizontalCenter
                                Image {
                                    anchors.fill: parent; asynchronous: true; cache: false; fillMode: Image.PreserveAspectCrop
                                    sourceSize: Qt.size(184, 184)
                                    source: modelData.imageUrl ? ("image://art/" + modelData.imageUrl) : ""
                                }
                            }
                            Text {
                                width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                                text: modelData.name || ""; color: theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold
                            }
                        }
                        MouseArea {
                            id: artMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                searchInput.focus = false;
                                if (typeof library !== "undefined" && library) library.openArtist(modelData);
                                root.artistOpened(modelData);
                            }
                        }
                    }
                }
            }

            // Albums shelf
            Column {
                width: parent.width; spacing: 8
                visible: typeof library !== "undefined" && library && library.searchAlbums.length > 0
                Text { leftPadding: 16; text: "Albums"; color: theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold }
                ListView {
                    id: albumShelf
                    width: parent.width; height: 176; orientation: ListView.Horizontal; spacing: 12
                    leftMargin: 16; rightMargin: 16; clip: true
                    model: typeof library !== "undefined" && library ? library.searchAlbums : []
                    delegate: Rectangle {
                        width: 136; height: 172; radius: 8
                        color: albMa.containsMouse ? theme.surfaceHover : theme.surface
                        Column {
                            anchors.fill: parent; anchors.margins: 10; spacing: 6
                            Rectangle {
                                width: 116; height: 116; radius: 6; color: theme.surfaceElevated; clip: true
                                Image {
                                    anchors.fill: parent; asynchronous: true; cache: false; fillMode: Image.PreserveAspectCrop
                                    sourceSize: Qt.size(232, 232)
                                    source: modelData.artUrl ? ("image://art/" + modelData.artUrl) : ""
                                }
                            }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.name || ""; color: theme.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: (modelData.releaseDate ? modelData.releaseDate.slice(0, 4) + " • " : "") + (modelData.artist || "")
                                color: theme.textSecondary; font.pixelSize: 11
                            }
                        }
                        MouseArea {
                            id: albMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                searchInput.focus = false;
                                if (typeof library !== "undefined" && library) library.openAlbum(modelData);
                                root.albumOpened(modelData);
                            }
                        }
                    }
                }
            }

            // Tracks section
            Column {
                width: parent.width; spacing: 6
                visible: resultsList.count > 0
                Text { leftPadding: 16; text: "Songs"; color: theme.textPrimary; font.pixelSize: 16; font.weight: Font.Bold }
                Repeater {
                    id: resultsList
                    model: typeof library !== "undefined" && library ? library.searchResultsModel : null
                    delegate: Rectangle {
                        width: contentCol.width; height: 48; radius: theme.radius
                        color: mouseArea.containsMouse ? theme.surfaceHover : "transparent"
                        Row {
                            anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 12
                            Rectangle {
                                width: 34; height: 34; radius: 4; color: theme.surfaceElevated; clip: true; anchors.verticalCenter: parent.verticalCenter
                                Image {
                                    anchors.fill: parent; asynchronous: true; cache: false; fillMode: Image.PreserveAspectCrop
                                    sourceSize: Qt.size(68, 68)
                                    source: model.artUrl ? ("image://art/" + model.artUrl) : ""
                                }
                            }
                            Column {
                                width: parent.width - 144; anchors.verticalCenter: parent.verticalCenter; spacing: 2
                                Text { width: parent.width; elide: Text.ElideRight; text: model.title || ""; color: model.isPlaying ? theme.accent : theme.textPrimary; font.pixelSize: 13; font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: (model.artist || "") + " • " + (model.album || ""); color: theme.textSecondary; font.pixelSize: 11 }
                            }
                            Rectangle {
                                width: 24; height: 24; radius: 12; anchors.verticalCenter: parent.verticalCenter
                                color: sAddQMa.containsMouse ? theme.surfaceElevated : "transparent"
                                opacity: (mouseArea.containsMouse || sAddQMa.containsMouse) ? 1.0 : 0.0
                                Text { anchors.centerIn: parent; text: "+"; color: sAddQMa.containsMouse ? theme.accent : theme.textSecondary; font.pixelSize: 15; font.weight: Font.Bold }
                                MouseArea {
                                    id: sAddQMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: if (typeof library !== "undefined" && library) library.enqueueTrackByUri(model.uri)
                                }
                            }
                            Text { width: 50; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: root.formatTime(model.durationMs); color: theme.textSecondary; font.pixelSize: 12 }
                        }
                        MouseArea {
                            id: mouseArea
                            anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; anchors.rightMargin: 86
                            hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onDoubleClicked: if (typeof player !== "undefined" && player) player.playTrack(model.uri)
                        }
                    }
                }
            }
        }
    }
}
