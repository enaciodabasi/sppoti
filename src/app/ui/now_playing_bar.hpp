#pragma once

#include <QColor>
#include <QLabel>
#include <QPushButton>
#include <QVariantAnimation>
#include <QWidget>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/ui/scrub_slider.hpp"

namespace sppoti::app {

class NowPlayingBar : public QWidget {
    Q_OBJECT

public:
    explicit NowPlayingBar(PlayerBridge* player, LibraryBridge* library, ArtImageLoader* art_loader,
                           QWidget* parent = nullptr);

    QColor animatedAccentColor() const noexcept { return animated_accent_; }
    void setLyricsActive(bool active);

signals:
    void toggleQueueRequested();
    void toggleLyricsRequested();
    void artistClicked(const QVariantMap& artistData);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void updateTrackInfo();
    void updateLikeButton();
    void updatePlaybackControls();
    void updateProgress();
    void updateVolume();
    void animateAccentTo(const QColor& target);

    PlayerBridge* player_{nullptr};
    LibraryBridge* library_{nullptr};
    ArtImageLoader* art_loader_{nullptr};
    QString current_art_url_{};
    QString current_track_id_{};

    QColor animated_accent_{30, 215, 96};
    QVariantAnimation* accent_anim_{nullptr};

    QLabel* art_label_{nullptr};
    QLabel* title_label_{nullptr};
    QPushButton* artist_btn_{nullptr};
    QPushButton* like_btn_{nullptr};
    QString current_artist_id_{};
    QString current_artist_name_{};

    QPushButton* shuffle_btn_{nullptr};
    QPushButton* prev_btn_{nullptr};
    QPushButton* play_btn_{nullptr};
    QPushButton* next_btn_{nullptr};
    QPushButton* repeat_btn_{nullptr};

    QLabel* pos_label_{nullptr};
    ScrubSlider* seek_slider_{nullptr};
    QLabel* dur_label_{nullptr};

    QPushButton* lyrics_btn_{nullptr};
    QPushButton* queue_btn_{nullptr};
    QPushButton* mute_btn_{nullptr};
    ScrubSlider* volume_slider_{nullptr};
    bool lyrics_active_{false};
};

}  // namespace sppoti::app
