#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

#include "core/app_service.hpp"
#include "core/types.hpp"

namespace sppoti::app {

class PlayerBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool buffering READ buffering NOTIFY bufferingChanged)
    Q_PROPERTY(QVariantMap currentTrack READ currentTrack NOTIFY currentTrackChanged)
    Q_PROPERTY(int positionMs READ positionMs NOTIFY positionMsChanged)
    Q_PROPERTY(float volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY shuffleChanged)
    Q_PROPERTY(int repeatMode READ repeatMode NOTIFY repeatModeChanged)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY accentColorChanged)
    Q_PROPERTY(QString errorBanner READ errorBanner NOTIFY errorBannerChanged)

public:
    explicit PlayerBridge(std::shared_ptr<sppoti::core::AppService> app_service,
                          QObject* parent = nullptr);
    ~PlayerBridge() override;

    bool playing() const noexcept { return playing_; }
    bool buffering() const noexcept { return buffering_; }
    QVariantMap currentTrack() const { return current_track_; }
    int positionMs() const noexcept { return position_ms_; }
    float volume() const noexcept { return volume_; }
    bool muted() const noexcept { return muted_; }
    bool shuffle() const noexcept { return shuffle_; }
    int repeatMode() const noexcept { return repeat_mode_; }
    QColor accentColor() const noexcept { return accent_color_; }
    QString errorBanner() const { return error_banner_; }
    const std::optional<sppoti::core::Lyrics>& currentLyrics() const noexcept {
        return current_lyrics_;
    }
    bool loadingLyrics() const noexcept { return loading_lyrics_; }

    void setHighPrecisionPosition(bool enabled);
    Q_INVOKABLE void fetchLyrics() {
        if (app_service_) app_service_->fetchLyricsForCurrentTrack();
    }

    Q_INVOKABLE void togglePlayPause() {
        if (app_service_) app_service_->togglePlayPause();
    }
    Q_INVOKABLE void seekMs(int pos) {
        if (app_service_) app_service_->seekMs(pos > 0 ? pos : 0);
    }
    Q_INVOKABLE void nextTrack() {
        if (app_service_) app_service_->nextTrack();
    }
    Q_INVOKABLE void previousTrack() {
        if (app_service_) app_service_->previousTrack();
    }
    Q_INVOKABLE void setVolume(float v) {
        if (app_service_) app_service_->setVolume(v);
    }
    Q_INVOKABLE void setMuted(bool m) {
        if (app_service_) app_service_->setMuted(m);
    }
    Q_INVOKABLE void setShuffle(bool s) {
        if (app_service_) app_service_->setShuffle(s);
    }
    Q_INVOKABLE void cycleRepeat() {
        if (app_service_) app_service_->cycleRepeat();
    }
    Q_INVOKABLE void retryLastError() {
        if (app_service_) app_service_->retryLastError();
    }
    Q_INVOKABLE void setAccentColor(const QColor& color);
    Q_INVOKABLE void playTrack(const QString& trackUri, const QVariantList& contextTracks = {},
                               int startIndex = 0);
    Q_INVOKABLE void playQueueIndex(int index) {
        if (app_service_ && index >= 0) app_service_->playQueueIndex(static_cast<size_t>(index));
    }
    Q_INVOKABLE void removeQueueItem(int index) {
        if (app_service_ && index >= 0) app_service_->removeQueueItem(static_cast<size_t>(index));
    }
    Q_INVOKABLE void moveQueueItem(int from, int to) {
        if (app_service_ && from >= 0 && to >= 0) {
            app_service_->moveQueueItem(static_cast<size_t>(from), static_cast<size_t>(to));
        }
    }
    Q_INVOKABLE void clearQueue() {
        if (app_service_) app_service_->clearQueue();
    }

signals:
    void playingChanged();
    void bufferingChanged();
    void currentTrackChanged();
    void positionMsChanged();
    void volumeChanged();
    void mutedChanged();
    void shuffleChanged();
    void repeatModeChanged();
    void accentColorChanged();
    void errorBannerChanged();
    void lyricsChanged();

private:
    void applySnapshot(const sppoti::core::StateSnapshot& snapshot);

    std::shared_ptr<sppoti::core::AppService> app_service_;
    uint64_t sub_id_{0};
    bool playing_{false}, buffering_{false}, muted_{false}, shuffle_{false};
    QVariantMap current_track_{};
    std::string current_art_url_{};
    int position_ms_{0}, base_position_ms_{0}, duration_ms_{0}, repeat_mode_{0};
    float volume_{1.0f};
    QColor accent_color_{30, 215, 96};
    QString error_banner_{};
    std::optional<sppoti::core::Lyrics> current_lyrics_{};
    bool loading_lyrics_{false};
    QTimer position_timer_;
    QElapsedTimer elapsed_timer_;
};

}  // namespace sppoti::app
