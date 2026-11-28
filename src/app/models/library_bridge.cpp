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
      search_results_model_(new TrackListModel(this)) {
    if (app_service_) {
        applySnapshot(app_service_->snapshot());
        QPointer<LibraryBridge> self(this);
        sub_id_ = app_service_->subscribe([self](const sppoti::core::StateSnapshot& snap) {
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, snap]() {
                    if (self) self->applySnapshot(snap);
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

    QVariantList list;
    list.reserve(static_cast<int>(snap.playlists.size()));
    for (const auto& p : snap.playlists) {
        list.append(QVariantMap{{"id", QString::fromStdString(p.id)},
                                {"name", QString::fromStdString(p.name)},
                                {"owner", QString::fromStdString(p.owner)},
                                {"artUrl", QString::fromStdString(p.art_url)},
                                {"trackCount", static_cast<qulonglong>(p.track_count)}});
    }
    if (playlists_ != list) {
        playlists_ = std::move(list);
        emit playlistsChanged();
    }
}

}  // namespace sppoti::app
