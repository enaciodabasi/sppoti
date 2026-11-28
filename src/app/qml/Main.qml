import QtQuick

Window {
    id: window
    objectName: "mainWindow"
    width: 1200; height: 800; visible: true; title: "Sppoti"; color: theme.background

    Theme { id: theme }

    property var navHistory: [{ type: "home" }]
    property int navIndex: 0
    property bool canGoBack: navIndex > 0
    property bool canGoForward: navIndex < navHistory.length - 1

    function isTextInputActive() {
        var a = window.activeFocusItem;
        if (!a || !a.visible) return false;
        return a.hasOwnProperty("cursorPosition") && a.hasOwnProperty("text");
    }

    function navEquals(a, b) {
        if (!a || !b || a.type !== b.type) return false;
        if (a.type === "playlist") return a.id === b.id;
        if (a.type === "album" || a.type === "artist") return a.data && b.data && a.data.id === b.data.id;
        return true;
    }

    function pushNav(entry) {
        if (navEquals(navHistory[navIndex], entry)) return;
        var next = navHistory.slice(0, navIndex + 1);
        next.push(entry);
        navHistory = next;
        navIndex = navHistory.length - 1;
    }

    function applyNav(entry) {
        if (!entry) return;
        if (entry.type === "home") {
            sidebar.activePlaylistId = "";
            sidebar.currentView = "tracks";
            if (typeof library !== "undefined" && library) library.openHome();
        } else if (entry.type === "search") {
            sidebar.currentView = "search";
        } else if (entry.type === "playlist") {
            sidebar.activePlaylistId = entry.id || "";
            sidebar.currentView = "tracks";
            if (typeof library !== "undefined" && library) library.selectPlaylist(entry.id);
        } else if (entry.type === "album") {
            sidebar.activePlaylistId = "";
            sidebar.currentView = "tracks";
            if (typeof library !== "undefined" && library) library.openAlbum(entry.data);
        } else if (entry.type === "artist") {
            sidebar.activePlaylistId = "";
            sidebar.currentView = "tracks";
            if (typeof library !== "undefined" && library) library.openArtist(entry.data);
        }
    }

    function goBack() {
        if (!canGoBack) return;
        navIndex -= 1;
        applyNav(navHistory[navIndex]);
    }

    function goForward() {
        if (!canGoForward) return;
        navIndex += 1;
        applyNav(navHistory[navIndex]);
    }

    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.togglePlayPause(); } }
    Shortcut { sequence: "Ctrl+K"; context: Qt.ApplicationShortcut; onActivated: { sidebar.currentView = "search"; pushNav({ type: "search" }); searchView.focusSearch(); } }
    Shortcut { sequence: "Left"; context: Qt.ApplicationShortcut; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.seekMs(Math.max(0, player.positionMs - 5000)); } }
    Shortcut { sequence: "Right"; context: Qt.ApplicationShortcut; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.seekMs(player.positionMs + 5000); } }
    Shortcut { sequence: "Ctrl+Right"; context: Qt.ApplicationShortcut; onActivated: if (typeof player !== "undefined" && player) player.nextTrack(); }
    Shortcut { sequence: "Ctrl+Left"; context: Qt.ApplicationShortcut; onActivated: if (typeof player !== "undefined" && player) player.previousTrack(); }
    Shortcut { sequence: "Alt+Left"; context: Qt.ApplicationShortcut; onActivated: window.goBack() }
    Shortcut { sequence: "Alt+Right"; context: Qt.ApplicationShortcut; onActivated: window.goForward() }
    Shortcut { sequence: "M"; context: Qt.ApplicationShortcut; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.setMuted(!player.muted); } }
    Shortcut { sequence: "Ctrl+Q"; context: Qt.ApplicationShortcut; onActivated: Qt.quit(); }

    Sidebar {
        id: sidebar; objectName: "sidebar"
        anchors.top: parent.top; anchors.bottom: nowPlayingBar.top; anchors.left: parent.left
        onViewRequested: function(view) {
            if (view === "search") {
                window.pushNav({ type: "search" });
                searchView.focusSearch();
            } else if (view === "tracks") {
                window.pushNav({ type: "home" });
            }
        }
        onPlaylistSelected: function(plId) {
            window.pushNav({ type: "playlist", id: plId });
        }
    }

    Item {
        id: contentPane
        anchors.top: parent.top; anchors.bottom: nowPlayingBar.top; anchors.left: sidebar.right
        anchors.right: queueDrawer.visible ? queueDrawer.left : parent.right
        Rectangle {
            anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 200
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: (typeof player !== "undefined" && player) ? Qt.rgba(player.accentColor.r, player.accentColor.g, player.accentColor.b, 0.45) : theme.accent
                    Behavior on color { ColorAnimation { duration: 400 } }
                }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        // Top navigation bar (Back / Forward)
        Row {
            id: navBar
            anchors.top: parent.top; anchors.topMargin: 12; anchors.left: parent.left; anchors.leftMargin: 16
            spacing: 8; z: 10

            Rectangle {
                width: 30; height: 30; radius: 15
                color: (window.canGoBack && navBackMa.containsMouse) ? theme.surfaceHover : "#AA181818"
                opacity: window.canGoBack ? 1.0 : 0.4
                Canvas {
                    width: 14; height: 14; anchors.centerIn: parent
                    onPaint: {
                        var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                        ctx.strokeStyle = theme.textPrimary; ctx.lineWidth = 1.8; ctx.lineCap = "round"; ctx.lineJoin = "round";
                        ctx.beginPath(); ctx.moveTo(9.5, 2.5); ctx.lineTo(4.5, 7); ctx.lineTo(9.5, 11.5); ctx.stroke();
                    }
                }
                MouseArea {
                    id: navBackMa; anchors.fill: parent; hoverEnabled: true
                    cursorShape: window.canGoBack ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: window.goBack()
                }
            }

            Rectangle {
                width: 30; height: 30; radius: 15
                color: (window.canGoForward && navFwdMa.containsMouse) ? theme.surfaceHover : "#AA181818"
                opacity: window.canGoForward ? 1.0 : 0.4
                Canvas {
                    width: 14; height: 14; anchors.centerIn: parent
                    onPaint: {
                        var ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                        ctx.strokeStyle = theme.textPrimary; ctx.lineWidth = 1.8; ctx.lineCap = "round"; ctx.lineJoin = "round";
                        ctx.beginPath(); ctx.moveTo(4.5, 2.5); ctx.lineTo(9.5, 7); ctx.lineTo(4.5, 11.5); ctx.stroke();
                    }
                }
                MouseArea {
                    id: navFwdMa; anchors.fill: parent; hoverEnabled: true
                    cursorShape: window.canGoForward ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: window.goForward()
                }
            }
        }

        TrackTableView {
            id: trackTableView; objectName: "trackTableView"
            anchors.top: navBar.bottom; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
            visible: sidebar.currentView === "tracks"
            onAlbumOpened: function(albumData) {
                window.pushNav({ type: "album", data: albumData });
            }
        }
        SearchView {
            id: searchView; objectName: "searchView"
            anchors.top: navBar.bottom; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
            visible: sidebar.currentView === "search"
            onAlbumOpened: function(albumData) {
                sidebar.activePlaylistId = "";
                sidebar.currentView = "tracks";
                window.pushNav({ type: "album", data: albumData });
            }
            onArtistOpened: function(artistData) {
                sidebar.activePlaylistId = "";
                sidebar.currentView = "tracks";
                window.pushNav({ type: "artist", data: artistData });
            }
        }
    }

    QueueDrawer { id: queueDrawer; objectName: "queueDrawer"; anchors.top: parent.top; anchors.bottom: nowPlayingBar.top; anchors.right: parent.right }
    NowPlayingBar { id: nowPlayingBar; objectName: "nowPlayingBar"; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; onToggleQueueRequested: queueDrawer.isOpen = !queueDrawer.isOpen }
    ErrorBanner { id: errorBanner; objectName: "errorBanner"; z: 100; anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right }
    LoginOverlay { id: loginOverlay; objectName: "loginOverlay"; anchors.fill: parent }
}
