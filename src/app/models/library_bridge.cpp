#include "app/models/library_bridge.hpp"

#include <QCoreApplication>
#include <QPointer>
#include <QVariantMap>

namespace sppoti::app {

LibraryBridge::LibraryBridge(std::shared_ptr<sppoti::core::AppService> app_service, QObject* parent)
    : QObject(parent),
      app_service_(std::move(app_service)),
      active_tracks_model_(new TrackListModel(this)),
      queue_model_(new QueueListModel(this)),
      search_results_model_(new TrackListModel(this)),
      recent_tracks_model_(new TrackListModel(this)) {
    if (app_service_) {
        applySnapshot(*app_service_->snapshot_shared());
        QPointer<LibraryBridge> self(this);
        sub_id_ = app_service_->subscribe_shared(
            [self](std::shared_ptr<const sppoti::core::StateSnapshot> snap) {
                QMetaObject::invokeMethod(
                    QCoreApplication::instance(),
                    [self, snap = std::move(snap)]() {
                        if (self && snap) self->applySnapshot(*snap);
                    },
                    Qt::QueuedConnection);
            });
    }
}

LibraryBridge::~LibraryBridge() {
    if (app_service_ && sub_id_ != 0) {
        app_service_->unsubscribe(sub_id_);
        sub_id_ = 0;
    }
}

void LibraryBridge::applySnapshot(const sppoti::core::StateSnapshot& snap) {
    if (authenticated_ != snap.authenticated) {
        authenticated_ = snap.authenticated;
        emit authenticatedChanged();
    }
    if (syncing_ != snap.syncing) {
        syncing_ = snap.syncing;
        emit syncingChanged();
    }
    const QString name = QString::fromStdString(snap.user_display_name);
    if (user_display_name_ != name) {
        user_display_name_ = name;
        emit userDisplayNameChanged();
    }

    const std::string cur_uri = snap.playback.current_track ? snap.playback.current_track->uri : "";
    active_tracks_model_->setTracks(snap.active_tracks, cur_uri);
    queue_model_->setQueue(snap.queue);
    search_results_model_->setTracks(snap.search_results.tracks, cur_uri);
    recent_tracks_model_->setTracks(snap.recent_tracks, cur_uri);

    std::unordered_set<std::string> next_liked(snap.liked_track_ids.begin(),
                                               snap.liked_track_ids.end());
    if (liked_ids_ != next_liked) {
        liked_ids_ = std::move(next_liked);
        active_tracks_model_->setLikedIds(liked_ids_);
        search_results_model_->setLikedIds(liked_ids_);
        recent_tracks_model_->setLikedIds(liked_ids_);
        emit likedTracksChanged();
    }

    if (last_saved_albums_ != snap.saved_albums ||
        last_followed_artists_ != snap.followed_artists) {
        last_saved_albums_ = snap.saved_albums;
        last_followed_artists_ = snap.followed_artists;

        QVariantList alb;
        alb.reserve(static_cast<int>(snap.saved_albums.size()));
        for (const auto& a : snap.saved_albums) {
            alb.append(QVariantMap{{"id", QString::fromStdString(a.id)},
                                   {"uri", QString::fromStdString(a.uri)},
                                   {"name", QString::fromStdString(a.name)},
                                   {"artist", QString::fromStdString(a.artist)},
                                   {"artUrl", QString::fromStdString(a.art_url)},
                                   {"releaseDate", QString::fromStdString(a.release_date)},
                                   {"totalTracks", static_cast<qulonglong>(a.total_tracks)}});
        }
        saved_albums_ = std::move(alb);

        QVariantList art;
        art.reserve(static_cast<int>(snap.followed_artists.size()));
        for (const auto& ar : snap.followed_artists) {
            art.append(QVariantMap{{"id", QString::fromStdString(ar.id)},
                                   {"uri", QString::fromStdString(ar.uri)},
                                   {"name", QString::fromStdString(ar.name)},
                                   {"imageUrl", QString::fromStdString(ar.image_url)}});
        }
        followed_artists_ = std::move(art);
        emit savedLibraryChanged();
    }

    if (last_playlists_ != snap.playlists) {
        last_playlists_ = snap.playlists;
        QVariantList list;
        list.reserve(static_cast<int>(snap.playlists.size()));
        for (const auto& p : snap.playlists) {
            list.append(QVariantMap{{"id", QString::fromStdString(p.id)},
                                    {"name", QString::fromStdString(p.name)},
                                    {"owner", QString::fromStdString(p.owner)},
                                    {"artUrl", QString::fromStdString(p.art_url)},
                                    {"trackCount", static_cast<qulonglong>(p.track_count)}});
        }
        playlists_ = std::move(list);
        emit playlistsChanged();
    }

    if (last_search_albums_ != snap.search_results.albums ||
        last_search_artists_ != snap.search_results.artists) {
        last_search_albums_ = snap.search_results.albums;
        last_search_artists_ = snap.search_results.artists;

        QVariantList albums_list;
        albums_list.reserve(static_cast<int>(snap.search_results.albums.size()));
        for (const auto& a : snap.search_results.albums) {
            albums_list.append(QVariantMap{{"id", QString::fromStdString(a.id)},
                                           {"uri", QString::fromStdString(a.uri)},
                                           {"name", QString::fromStdString(a.name)},
                                           {"artist", QString::fromStdString(a.artist)},
                                           {"artUrl", QString::fromStdString(a.art_url)},
                                           {"releaseDate", QString::fromStdString(a.release_date)},
                                           {"totalTracks", static_cast<qulonglong>(a.total_tracks)},
                                           {"albumType", QString::fromStdString(a.album_type)}});
        }

        QVariantList artists_list;
        artists_list.reserve(static_cast<int>(snap.search_results.artists.size()));
        for (const auto& ar : snap.search_results.artists) {
            artists_list.append(QVariantMap{{"id", QString::fromStdString(ar.id)},
                                            {"uri", QString::fromStdString(ar.uri)},
                                            {"name", QString::fromStdString(ar.name)},
                                            {"imageUrl", QString::fromStdString(ar.image_url)}});
        }

        search_albums_ = std::move(albums_list);
        search_artists_ = std::move(artists_list);
        emit searchResultsChanged();
    }

    if (last_recent_albums_ != snap.recent_albums || last_recent_artists_ != snap.recent_artists) {
        last_recent_albums_ = snap.recent_albums;
        last_recent_artists_ = snap.recent_artists;

        QVariantList albums_list;
        albums_list.reserve(static_cast<int>(snap.recent_albums.size()));
        for (const auto& a : snap.recent_albums) {
            albums_list.append(QVariantMap{{"id", QString::fromStdString(a.id)},
                                           {"uri", QString::fromStdString(a.uri)},
                                           {"name", QString::fromStdString(a.name)},
                                           {"artist", QString::fromStdString(a.artist)},
                                           {"artUrl", QString::fromStdString(a.art_url)},
                                           {"releaseDate", QString::fromStdString(a.release_date)},
                                           {"totalTracks", static_cast<qulonglong>(a.total_tracks)},
                                           {"albumType", QString::fromStdString(a.album_type)}});
        }

        QVariantList artists_list;
        artists_list.reserve(static_cast<int>(snap.recent_artists.size()));
        for (const auto& ar : snap.recent_artists) {
            artists_list.append(QVariantMap{{"id", QString::fromStdString(ar.id)},
                                            {"uri", QString::fromStdString(ar.uri)},
                                            {"name", QString::fromStdString(ar.name)},
                                            {"imageUrl", QString::fromStdString(ar.image_url)}});
        }

        recent_albums_ = std::move(albums_list);
        recent_artists_ = std::move(artists_list);
        emit recentCachedChanged();
    }

    bool active_view_changed = false;
    if (last_active_albums_ != snap.active_albums) {
        last_active_albums_ = snap.active_albums;
        QVariantList active_albums_list;
        active_albums_list.reserve(static_cast<int>(snap.active_albums.size()));
        for (const auto& a : snap.active_albums) {
            active_albums_list.append(
                QVariantMap{{"id", QString::fromStdString(a.id)},
                            {"uri", QString::fromStdString(a.uri)},
                            {"name", QString::fromStdString(a.name)},
                            {"artist", QString::fromStdString(a.artist)},
                            {"artUrl", QString::fromStdString(a.art_url)},
                            {"releaseDate", QString::fromStdString(a.release_date)},
                            {"totalTracks", static_cast<qulonglong>(a.total_tracks)},
                            {"albumType", QString::fromStdString(a.album_type)}});
        }
        active_albums_ = std::move(active_albums_list);
        active_view_changed = true;
    }

    const QString title = QString::fromStdString(snap.active_title);
    const QString subtitle = QString::fromStdString(snap.active_subtitle);
    const QString art = QString::fromStdString(snap.active_art_url);
    const QString kind = QString::fromStdString(snap.active_kind);
    if (active_title_ != title || active_subtitle_ != subtitle || active_art_url_ != art ||
        active_kind_ != kind || loading_view_ != snap.loading_view ||
        active_albums_has_more_ != snap.active_albums_has_more) {
        active_title_ = title;
        active_subtitle_ = subtitle;
        active_art_url_ = art;
        active_kind_ = kind;
        loading_view_ = snap.loading_view;
        active_albums_has_more_ = snap.active_albums_has_more;
        active_view_changed = true;
    }
    if (active_view_changed) {
        emit activeViewChanged();
    }
}

void LibraryBridge::openAlbum(const QVariantMap& album) {
    if (!app_service_) return;
    sppoti::core::Album a;
    a.id = album.value("id").toString().toStdString();
    a.uri = album.value("uri").toString().toStdString();
    a.name = album.value("name").toString().toStdString();
    a.artist = album.value("artist").toString().toStdString();
    a.art_url = album.value("artUrl").toString().toStdString();
    a.release_date = album.value("releaseDate").toString().toStdString();
    a.total_tracks = album.value("totalTracks").toUInt();
    a.album_type = album.value("albumType").toString().toStdString();
    app_service_->openAlbum(std::move(a));
}

void LibraryBridge::openArtist(const QVariantMap& artist) {
    if (!app_service_) return;
    sppoti::core::Artist ar;
    ar.id = artist.value("id").toString().toStdString();
    ar.uri = artist.value("uri").toString().toStdString();
    ar.name = artist.value("name").toString().toStdString();
    ar.image_url = artist.value("imageUrl").toString().toStdString();
    app_service_->openArtist(std::move(ar));
}

}  // namespace sppoti::app
