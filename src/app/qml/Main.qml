import QtQuick

Window {
    id: window
    objectName: "mainWindow"
    width: 1200; height: 800; visible: true; title: "Sppoti"; color: theme.background

    Theme { id: theme }

    function isTextInputActive() {
        var a = window.activeFocusItem;
        return a && a.hasOwnProperty("text");
    }

    Shortcut { sequence: "Space"; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.togglePlayPause(); } }
    Shortcut { sequence: "Ctrl+K"; onActivated: { sidebar.currentView = "search"; searchView.focusSearch(); } }
    Shortcut { sequence: "Left"; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.seekMs(Math.max(0, player.positionMs - 5000)); } }
    Shortcut { sequence: "Right"; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.seekMs(player.positionMs + 5000); } }
    Shortcut { sequence: "Ctrl+Right"; onActivated: if (typeof player !== "undefined" && player) player.nextTrack(); }
    Shortcut { sequence: "Ctrl+Left"; onActivated: if (typeof player !== "undefined" && player) player.previousTrack(); }
    Shortcut { sequence: "M"; onActivated: { if (isTextInputActive()) return; if (typeof player !== "undefined" && player) player.setMuted(!player.muted); } }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit(); }

    Sidebar {
        id: sidebar; objectName: "sidebar"
        anchors.top: parent.top; anchors.bottom: nowPlayingBar.top; anchors.left: parent.left
        onViewRequested: function(view) { if (view === "search") searchView.focusSearch(); }
    }

    Item {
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
        TrackTableView { id: trackTableView; objectName: "trackTableView"; anchors.fill: parent; visible: sidebar.currentView === "tracks" }
        SearchView { id: searchView; objectName: "searchView"; anchors.fill: parent; visible: sidebar.currentView === "search" }
    }

    QueueDrawer { id: queueDrawer; objectName: "queueDrawer"; anchors.top: parent.top; anchors.bottom: nowPlayingBar.top; anchors.right: parent.right }
    NowPlayingBar { id: nowPlayingBar; objectName: "nowPlayingBar"; anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; onToggleQueueRequested: queueDrawer.isOpen = !queueDrawer.isOpen }
    ErrorBanner { id: errorBanner; objectName: "errorBanner"; z: 100; anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right }
    LoginOverlay { id: loginOverlay; objectName: "loginOverlay"; anchors.fill: parent }
}
