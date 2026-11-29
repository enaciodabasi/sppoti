#pragma once

#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QVariantMap>
#include <QWidget>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"

namespace sppoti::app {

class HomeView : public QWidget {
    Q_OBJECT

public:
    explicit HomeView(LibraryBridge* library, PlayerBridge* player, ArtImageLoader* art_loader,
                      QWidget* parent = nullptr);

    void showTab(int index);  // 0: Jump Back In, 1: Saved Albums, 2: Followed Artists

signals:
    void likedSongsRequested();
    void playlistOpened(const QString& playlistId);
    void albumOpened(const QVariantMap& albumData);
    void artistOpened(const QVariantMap& artistData);

private:
    void rebuildPlaylistsShelf();
    void rebuildSavedLibrary();
    void updateRecentSection();
    void updateTabStyles();

    LibraryBridge* library_{nullptr};
    PlayerBridge* player_{nullptr};
    ArtImageLoader* art_loader_{nullptr};

    QPushButton* tab_home_btn_{nullptr};
    QPushButton* tab_albums_btn_{nullptr};
    QPushButton* tab_artists_btn_{nullptr};
    QStackedWidget* tab_stack_{nullptr};

    // Tab 0: Jump Back In
    QListWidget* playlists_shelf_{nullptr};
    QWidget* recent_section_{nullptr};
    QListView* recent_list_{nullptr};
    QLabel* recent_empty_{nullptr};

    // Tab 1: Saved Albums
    QListWidget* saved_albums_grid_{nullptr};

    // Tab 2: Followed Artists
    QListWidget* followed_artists_grid_{nullptr};
};

}  // namespace sppoti::app
