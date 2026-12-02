#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include <unordered_set>

#include "app/models/queue_list_model.hpp"
#include "app/models/track_list_model.hpp"
#include "core/app_service.hpp"
#include "core/types.hpp"

namespace sppoti::app {

class LibraryBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool authenticated READ authenticated NOTIFY authenticatedChanged)
    Q_PROPERTY(bool syncing READ syncing NOTIFY syncingChanged)
    Q_PROPERTY(QString userDisplayName READ userDisplayName NOTIFY userDisplayNameChanged)
    Q_PROPERTY(QObject* activeTracksModel READ activeTracksModel CONSTANT)
    Q_PROPERTY(QObject* queueModel READ queueModel CONSTANT)
    Q_PROPERTY(QObject* searchResultsModel READ searchResultsModel CONSTANT)
    Q_PROPERTY(QObject* recentTracksModel READ recentTracksModel CONSTANT)
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY playlistsChanged)
    Q_PROPERTY(QVariantList savedAlbums READ savedAlbums NOTIFY savedLibraryChanged)
    Q_PROPERTY(QVariantList followedArtists READ followedArtists NOTIFY savedLibraryChanged)
    Q_PROPERTY(QVariantList searchAlbums READ searchAlbums NOTIFY searchResultsChanged)
    Q_PROPERTY(QVariantList searchArtists READ searchArtists NOTIFY searchResultsChanged)
    Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY activeViewChanged)
    Q_PROPERTY(QString activeSubtitle READ activeSubtitle NOTIFY activeViewChanged)
    Q_PROPERTY(QString activeArtUrl READ activeArtUrl NOTIFY activeViewChanged)
    Q_PROPERTY(QString activeKind READ activeKind NOTIFY activeViewChanged)
    Q_PROPERTY(QVariantList activeAlbums READ activeAlbums NOTIFY activeViewChanged)
    Q_PROPERTY(bool loadingView READ loadingView NOTIFY activeViewChanged)

public:
    explicit LibraryBridge(std::shared_ptr<sppoti::core::AppService> app_service,
                           QObject* parent = nullptr);
    ~LibraryBridge() override;

    bool authenticated() const noexcept { return authenticated_; }
    bool syncing() const noexcept { return syncing_; }
    QString userDisplayName() const { return user_display_name_; }
    QObject* activeTracksModel() const noexcept { return active_tracks_model_; }
    QObject* queueModel() const noexcept { return queue_model_; }
    QObject* searchResultsModel() const noexcept { return search_results_model_; }
    QObject* recentTracksModel() const noexcept { return recent_tracks_model_; }
    QVariantList playlists() const { return playlists_; }
    QVariantList savedAlbums() const { return saved_albums_; }
    QVariantList followedArtists() const { return followed_artists_; }
    QVariantList searchAlbums() const { return search_albums_; }
    QVariantList searchArtists() const { return search_artists_; }
    QVariantList recentAlbums() const { return recent_albums_; }
    QVariantList recentArtists() const { return recent_artists_; }
    QString activeTitle() const { return active_title_; }
    QString activeSubtitle() const { return active_subtitle_; }
    QString activeArtUrl() const { return active_art_url_; }
    QString activeKind() const { return active_kind_; }
    QVariantList activeAlbums() const { return active_albums_; }
    bool activeAlbumsHasMore() const noexcept { return active_albums_has_more_; }
    bool loadingView() const noexcept { return loading_view_; }

    Q_INVOKABLE void login() {
        if (app_service_) app_service_->startLogin();
    }
    Q_INVOKABLE void logout() {
        if (app_service_) app_service_->logout();
    }
    Q_INVOKABLE void refreshLibrary() {
        if (app_service_) app_service_->refreshLibrary();
    }
    Q_INVOKABLE void openHome() {
        if (app_service_) app_service_->openLikedTracks();
    }
    Q_INVOKABLE void selectPlaylist(const QString& id) {
        if (app_service_) app_service_->openPlaylist(id.toStdString());
    }
    Q_INVOKABLE void openAlbum(const QVariantMap& album);
    Q_INVOKABLE void openArtist(const QVariantMap& artist);
    Q_INVOKABLE void loadAllArtistAlbums() {
        if (app_service_) app_service_->loadAllArtistAlbums();
    }
    Q_INVOKABLE void refreshActiveView() {
        if (app_service_) app_service_->refreshActiveView();
    }
    Q_INVOKABLE void removeRecentArtist(const QString& id) {
        if (app_service_ && !id.isEmpty()) app_service_->removeRecentArtist(id.toStdString());
    }
    Q_INVOKABLE void removeRecentAlbum(const QString& id) {
        if (app_service_ && !id.isEmpty()) app_service_->removeRecentAlbum(id.toStdString());
    }
    Q_INVOKABLE void playActiveView() {
        if (app_service_) app_service_->playActiveView();
    }
    Q_INVOKABLE void enqueueTrackByUri(const QString& uri) {
        if (app_service_) app_service_->enqueueTrackByUri(uri.toStdString());
    }
    Q_INVOKABLE bool isTrackLiked(const QString& trackId) const {
        return !trackId.isEmpty() && liked_ids_.contains(trackId.toStdString());
    }
    Q_INVOKABLE void toggleLikeTrack(const QString& trackId) {
        if (app_service_ && !trackId.isEmpty())
            app_service_->toggleLikeTrack(trackId.toStdString());
    }
    Q_INVOKABLE void createPlaylist(const QString& name) {
        if (app_service_ && !name.trimmed().isEmpty()) {
            app_service_->createPlaylist(name.trimmed().toStdString());
        }
    }
    Q_INVOKABLE void addTrackToPlaylist(const QString& playlistId, const QString& trackUri) {
        if (app_service_ && !playlistId.isEmpty() && !trackUri.isEmpty()) {
            app_service_->addTrackToPlaylist(playlistId.toStdString(), trackUri.toStdString());
        }
    }
    Q_INVOKABLE void removeTrackFromPlaylist(const QString& playlistId, const QString& trackUri) {
        if (app_service_ && !playlistId.isEmpty() && !trackUri.isEmpty()) {
            app_service_->removeTrackFromPlaylist(playlistId.toStdString(), trackUri.toStdString());
        }
    }
    Q_INVOKABLE void loadSavedAlbums() {
        if (app_service_) app_service_->loadSavedAlbums();
    }
    Q_INVOKABLE void loadFollowedArtists() {
        if (app_service_) app_service_->loadFollowedArtists();
    }
    Q_INVOKABLE void search(const QString& q) {
        if (app_service_) app_service_->search(q.toStdString());
    }

signals:
    void authenticatedChanged();
    void syncingChanged();
    void userDisplayNameChanged();
    void playlistsChanged();
    void savedLibraryChanged();
    void searchResultsChanged();
    void recentCachedChanged();
    void activeViewChanged();
    void likedTracksChanged();

private:
    void applySnapshot(const sppoti::core::StateSnapshot& snapshot);

    std::shared_ptr<sppoti::core::AppService> app_service_;
    uint64_t sub_id_{0};
    bool authenticated_{false}, syncing_{false}, loading_view_{false},
        active_albums_has_more_{false};
    QString user_display_name_{};
    QVariantList playlists_{};
    QVariantList saved_albums_{};
    QVariantList followed_artists_{};
    QVariantList search_albums_{};
    QVariantList search_artists_{};
    QVariantList recent_albums_{};
    QVariantList recent_artists_{};
    QString active_title_{}, active_subtitle_{}, active_art_url_{}, active_kind_{};
    QVariantList active_albums_{};
    std::vector<sppoti::core::Playlist> last_playlists_{};
    std::vector<sppoti::core::Album> last_saved_albums_{};
    std::vector<sppoti::core::Artist> last_followed_artists_{};
    std::vector<sppoti::core::Album> last_search_albums_{};
    std::vector<sppoti::core::Artist> last_search_artists_{};
    std::vector<sppoti::core::Album> last_recent_albums_{};
    std::vector<sppoti::core::Artist> last_recent_artists_{};
    std::vector<sppoti::core::Album> last_active_albums_{};
    std::unordered_set<std::string> liked_ids_{};
    TrackListModel* active_tracks_model_{nullptr};
    QueueListModel* queue_model_{nullptr};
    TrackListModel* search_results_model_{nullptr};
    TrackListModel* recent_tracks_model_{nullptr};
};

}  // namespace sppoti::app
