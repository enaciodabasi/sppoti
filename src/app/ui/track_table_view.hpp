#pragma once

#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QVariantAnimation>
#include <QVariantMap>
#include <QWidget>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"

namespace sppoti::app {

class LoadingBar : public QWidget {
    Q_OBJECT

public:
    explicit LoadingBar(QWidget* parent = nullptr);
    void setRunning(bool running);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QVariantAnimation* anim_{nullptr};
    qreal progress_{0.0};
};

class TrackTableView : public QWidget {
    Q_OBJECT

public:
    explicit TrackTableView(LibraryBridge* library, PlayerBridge* player,
                            ArtImageLoader* art_loader, QWidget* parent = nullptr);

    QListView* trackListView() const noexcept { return track_list_; }
    void openFilter();
    void clearFilter();
    void setActivePlaylistId(const QString& playlistId) { active_playlist_id_ = playlistId; }

signals:
    void albumOpened(const QVariantMap& albumData);
    void artistOpened(const QVariantMap& artistData);
    void searchQueryRequested(const QString& query);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void syncActiveView();
    void updateBannerArt();
    void rebuildAlbumViews();
    void setAlbumFilter(int filter);
    void setShowAllAlbums(bool show);
    void updatePlayButtonVisibility();

    LibraryBridge* library_{nullptr};
    PlayerBridge* player_{nullptr};
    ArtImageLoader* art_loader_{nullptr};

    bool show_all_albums_{false};
    int album_filter_{0};  // 0=All, 1=Albums, 2=Singles
    QString current_banner_art_{};
    QString active_playlist_id_{};
    QString last_active_view_key_{};

    QWidget* filter_bar_{nullptr};
    QLineEdit* filter_input_{nullptr};
    QSortFilterProxyModel* filter_proxy_{nullptr};

    QWidget* detail_banner_{nullptr};
    QLabel* banner_art_{nullptr};
    QLabel* banner_kind_{nullptr};
    QLabel* banner_title_{nullptr};
    QLabel* banner_subtitle_{nullptr};
    QPushButton* banner_play_btn_{nullptr};
    QPushButton* banner_refresh_btn_{nullptr};
    LoadingBar* loading_bar_{nullptr};

    QWidget* albums_shelf_{nullptr};
    QLabel* albums_shelf_title_{nullptr};
    QListWidget* albums_shelf_list_{nullptr};

    QWidget* all_albums_page_{nullptr};
    QLabel* all_albums_count_{nullptr};
    QPushButton* filter_all_btn_{nullptr};
    QPushButton* filter_albums_btn_{nullptr};
    QPushButton* filter_singles_btn_{nullptr};
    QPushButton* load_more_albums_btn_{nullptr};
    QListWidget* all_albums_grid_{nullptr};

    QWidget* track_header_{nullptr};
    QListView* track_list_{nullptr};
};

}  // namespace sppoti::app
