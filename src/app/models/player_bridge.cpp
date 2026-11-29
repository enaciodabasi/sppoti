#include "app/models/player_bridge.hpp"

#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>
#include <cmath>

namespace sppoti::app {

PlayerBridge::PlayerBridge(std::shared_ptr<sppoti::core::AppService> app_service, QObject* parent)
    : QObject(parent), app_service_(std::move(app_service)) {
    position_timer_.setInterval(1000);
    connect(&position_timer_, &QTimer::timeout, this, [this]() {
        if (!playing_) return;
        int next_pos = base_position_ms_ + static_cast<int>(elapsed_timer_.elapsed());
        if (duration_ms_ > 0 && next_pos > duration_ms_) next_pos = duration_ms_;
        if (position_ms_ != next_pos) {
            position_ms_ = next_pos;
            emit positionMsChanged();
        }
    });

    if (app_service_) {
        applySnapshot(*app_service_->snapshot_shared());
        QPointer<PlayerBridge> self(this);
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

PlayerBridge::~PlayerBridge() {
    if (app_service_ && sub_id_ != 0) {
        app_service_->unsubscribe(sub_id_);
        sub_id_ = 0;
    }
}

void PlayerBridge::applySnapshot(const sppoti::core::StateSnapshot& snap) {
    const bool is_play = (snap.playback.status == sppoti::core::PlaybackStatus::Playing);
    const bool play_changed = (playing_ != is_play);
    if (play_changed) {
        playing_ = is_play;
        emit playingChanged();
    }

    const bool is_buf = (snap.playback.status == sppoti::core::PlaybackStatus::Buffering);
    if (buffering_ != is_buf) {
        buffering_ = is_buf;
        emit bufferingChanged();
    }

    const int new_dur = snap.playback.current_track
                            ? static_cast<int>(snap.playback.current_track->duration_ms)
                            : 0;
    duration_ms_ = new_dur;

    const std::string new_uri = snap.playback.current_track ? snap.playback.current_track->uri : "";
    const std::string prev_uri = current_track_.value("uri").toString().toStdString();
    const bool track_changed = (new_uri != prev_uri);
    const int snap_pos = static_cast<int>(snap.playback.position_ms);

    // Resync position anchor on track change, seek, or non-zero snapshot update.
    if (track_changed || snap_pos != base_position_ms_ || !is_play) {
        if (track_changed || snap_pos != base_position_ms_ ||
            snap.playback.status == sppoti::core::PlaybackStatus::Stopped) {
            base_position_ms_ = snap_pos;
            if (position_ms_ != snap_pos) {
                position_ms_ = snap_pos;
                emit positionMsChanged();
            }
        } else if (!is_play && play_changed) {
            base_position_ms_ = position_ms_;
        }
        elapsed_timer_.restart();
    } else if (play_changed && is_play) {
        base_position_ms_ = position_ms_;
        elapsed_timer_.restart();
    }

    if (is_play) {
        if (!position_timer_.isActive()) position_timer_.start();
    } else {
        if (position_timer_.isActive()) position_timer_.stop();
    }

    if (std::abs(volume_ - snap.playback.volume) > 0.001f) {
        volume_ = snap.playback.volume;
        emit volumeChanged();
    }
    if (muted_ != snap.playback.muted) {
        muted_ = snap.playback.muted;
        emit mutedChanged();
    }
    if (shuffle_ != snap.queue.shuffle) {
        shuffle_ = snap.queue.shuffle;
        emit shuffleChanged();
    }

    const int rep = static_cast<int>(snap.queue.repeat);
    if (repeat_mode_ != rep) {
        repeat_mode_ = rep;
        emit repeatModeChanged();
    }

    const QString err = snap.error ? QString::fromStdString(snap.error->message) : QString{};
    if (error_banner_ != err) {
        error_banner_ = err;
        emit errorBannerChanged();
    }

    if (loading_lyrics_ != snap.loading_lyrics || current_lyrics_ != snap.current_lyrics) {
        loading_lyrics_ = snap.loading_lyrics;
        current_lyrics_ = snap.current_lyrics;
        emit lyricsChanged();
    }

    const bool has_tr = snap.playback.current_track.has_value();
    const std::string new_art = has_tr ? snap.playback.current_track->art_url : "";
    if (has_tr) {
        const auto& t = *snap.playback.current_track;
        QVariantMap m{{"id", QString::fromStdString(t.id)},
                      {"uri", QString::fromStdString(t.uri)},
                      {"title", QString::fromStdString(t.title)},
                      {"artist", QString::fromStdString(t.artist)},
                      {"album", QString::fromStdString(t.album)},
                      {"artUrl", QString::fromStdString(t.art_url)},
                      {"albumId", QString::fromStdString(t.album_id)},
                      {"artistId", QString::fromStdString(t.artist_id)},
                      {"durationMs", static_cast<qulonglong>(t.duration_ms)}};
        if (current_track_ != m) {
            current_track_ = std::move(m);
            emit currentTrackChanged();
        }
    } else if (!current_track_.isEmpty()) {
        current_track_.clear();
        emit currentTrackChanged();
    }

    if (new_art != current_art_url_) {
        current_art_url_ = new_art;
        if (!current_art_url_.empty() && app_service_ && app_service_->image_cache()) {
            QPointer<PlayerBridge> weak(this);
            QThreadPool::globalInstance()->start(
                [weak, url = current_art_url_, cache = app_service_->image_cache()]() {
                    auto res = cache->get_async(url).get();
                    if (res.has_value()) {
                        QColor col(res->accent_color.r, res->accent_color.g, res->accent_color.b);
                        QMetaObject::invokeMethod(
                            QCoreApplication::instance(),
                            [weak, url, col]() {
                                if (weak && weak->current_art_url_ == url) {
                                    weak->setAccentColor(col);
                                }
                            },
                            Qt::QueuedConnection);
                    }
                });
        }
    }
}

void PlayerBridge::playTrack(const QString& trackUri, const QVariantList& contextTracks,
                             int startIndex) {
    if (!app_service_) return;
    std::vector<sppoti::core::Track> tracks;
    tracks.reserve(static_cast<size_t>(contextTracks.size()));
    for (const auto& item : contextTracks) {
        const auto map = item.toMap();
        tracks.push_back({.id = map.value("id").toString().toStdString(),
                          .uri = map.value("uri").toString().toStdString(),
                          .title = map.value("title").toString().toStdString(),
                          .artist = map.value("artist").toString().toStdString(),
                          .album = map.value("album").toString().toStdString(),
                          .art_url = map.value("artUrl").toString().toStdString(),
                          .duration_ms = map.value("durationMs").toUInt()});
    }
    app_service_->playTrack(trackUri.toStdString(), std::move(tracks),
                            startIndex >= 0 ? startIndex : 0);
}

void PlayerBridge::setAccentColor(const QColor& color) {
    if (accent_color_ != color) {
        accent_color_ = color;
        emit accentColorChanged();
    }
}

void PlayerBridge::setHighPrecisionPosition(bool enabled) {
    const int next_ms = enabled ? 200 : 1000;
    if (position_timer_.interval() != next_ms) {
        position_timer_.setInterval(next_ms);
    }
}

}  // namespace sppoti::app
