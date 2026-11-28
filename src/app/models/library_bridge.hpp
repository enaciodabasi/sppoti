#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <memory>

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
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY playlistsChanged)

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
    QVariantList playlists() const { return playlists_; }

    Q_INVOKABLE void login() {
        if (app_service_) app_service_->startLogin();
    }
    Q_INVOKABLE void logout() {
        if (app_service_) app_service_->logout();
    }
    Q_INVOKABLE void refreshLibrary() {
        if (app_service_) app_service_->refreshLibrary();
    }
    Q_INVOKABLE void selectPlaylist(const QString& id) {
        if (app_service_) app_service_->openPlaylist(id.toStdString());
    }
    Q_INVOKABLE void search(const QString& q) {
        if (app_service_) app_service_->search(q.toStdString());
    }

signals:
    void authenticatedChanged();
    void syncingChanged();
    void userDisplayNameChanged();
    void playlistsChanged();

private:
    void applySnapshot(const sppoti::core::StateSnapshot& snapshot);

    std::shared_ptr<sppoti::core::AppService> app_service_;
    uint64_t sub_id_{0};
    bool authenticated_{false}, syncing_{false};
    QString user_display_name_{};
    QVariantList playlists_{};
    TrackListModel* active_tracks_model_{nullptr};
    QueueListModel* queue_model_{nullptr};
    TrackListModel* search_results_model_{nullptr};
};

}  // namespace sppoti::app
