#include "app/ui/now_playing_bar.hpp"

#include <QHBoxLayout>
#include <QPainter>
#include <QVBoxLayout>
#include <algorithm>

#include "app/ui/icons.hpp"
#include "app/ui/theme.hpp"

namespace sppoti::app {

namespace {

QPushButton* makeIconButton(int size, QWidget* parent) {
    auto* btn = new QPushButton(parent);
    btn->setFixedSize(size, size);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFlat(true);
    btn->setStyleSheet(QStringLiteral("QPushButton { background: transparent; border: none; "
                                      "border-radius: %1px; }"
                                      "QPushButton:hover { background: #282828; }")
                           .arg(size / 2));
    return btn;
}

}  // namespace

NowPlayingBar::NowPlayingBar(PlayerBridge* player, LibraryBridge* library,
                             ArtImageLoader* art_loader, QWidget* parent)
    : QWidget(parent), player_(player), library_(library), art_loader_(art_loader) {
    setObjectName(QStringLiteral("nowPlayingBar"));
    setFixedHeight(theme::kNowPlayingHeight);

    if (player_) {
        animated_accent_ = player_->accentColor();
    }

    accent_anim_ = new QVariantAnimation(this);
    accent_anim_->setDuration(350);
    connect(accent_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        animated_accent_ = v.value<QColor>();
        update();
    });

    auto* rootLayout = new QHBoxLayout(this);
    rootLayout->setContentsMargins(16, 0, 16, 0);
    rootLayout->setSpacing(12);

    // Left: Track info (28%)
    auto* leftWidget = new QWidget(this);
    auto* leftLayout = new QHBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(12);

    art_label_ = new QLabel(leftWidget);
    art_label_->setFixedSize(50, 50);
    art_label_->setPixmap(icons::roundedPixmap({}, QSize(50, 50), 6, theme::kSurfaceElevated));
    leftLayout->addWidget(art_label_);

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(3);
    textCol->addStretch();

    title_label_ = new QLabel(QStringLiteral("No track playing"), leftWidget);
    title_label_->setStyleSheet(
        QStringLiteral("font-size: 13px; font-weight: 600; color: #FFFFFF;"));
    title_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    textCol->addWidget(title_label_);

    artist_btn_ = new QPushButton(leftWidget);
    artist_btn_->setFlat(true);
    artist_btn_->setCursor(Qt::PointingHandCursor);
    artist_btn_->setStyleSheet(QStringLiteral(
        "QPushButton { text-align: left; padding: 0; border: none; background: transparent; "
        "font-size: 11px; color: #B3B3B3; }"
        "QPushButton:hover { color: #FFFFFF; text-decoration: underline; }"));
    artist_btn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    connect(artist_btn_, &QPushButton::clicked, this, [this]() {
        if (current_artist_name_.isEmpty()) return;
        QVariantMap data{{QStringLiteral("id"), current_artist_id_},
                         {QStringLiteral("uri"),
                          current_artist_id_.isEmpty()
                              ? QString{}
                              : QStringLiteral("spotify:artist:%1").arg(current_artist_id_)},
                         {QStringLiteral("name"), current_artist_name_},
                         {QStringLiteral("imageUrl"), QString{}}};
        emit artistClicked(data);
    });
    textCol->addWidget(artist_btn_);
    textCol->addStretch();
    leftLayout->addLayout(textCol, 1);

    like_btn_ = makeIconButton(28, leftWidget);
    like_btn_->setObjectName(QStringLiteral("likeButton"));
    like_btn_->setText(QStringLiteral("♡"));
    like_btn_->hide();
    connect(like_btn_, &QPushButton::clicked, this, [this]() {
        if (library_ && !current_track_id_.isEmpty()) {
            library_->toggleLikeTrack(current_track_id_);
        }
    });
    leftLayout->addWidget(like_btn_);

    rootLayout->addWidget(leftWidget, 28);

    // Center: Transport + seek bar (44%)
    auto* centerWidget = new QWidget(this);
    auto* centerLayout = new QVBoxLayout(centerWidget);
    centerLayout->setContentsMargins(0, 8, 0, 8);
    centerLayout->setSpacing(6);

    auto* transportRow = new QHBoxLayout();
    transportRow->setSpacing(14);
    transportRow->addStretch();

    shuffle_btn_ = makeIconButton(32, centerWidget);
    prev_btn_ = makeIconButton(32, centerWidget);
    prev_btn_->setIcon(
        icons::makeIcon(icons::Glyph::Previous, QSize(16, 16), theme::kTextSecondary));
    prev_btn_->setIconSize(QSize(16, 16));

    play_btn_ = new QPushButton(centerWidget);
    play_btn_->setFixedSize(34, 34);
    play_btn_->setCursor(Qt::PointingHandCursor);
    play_btn_->setIconSize(QSize(16, 16));
    play_btn_->setStyleSheet(
        QStringLiteral("QPushButton { background: #FFFFFF; border: none; border-radius: 17px; }"
                       "QPushButton:hover { background: #E6E6E6; }"));

    next_btn_ = makeIconButton(32, centerWidget);
    next_btn_->setIcon(icons::makeIcon(icons::Glyph::Next, QSize(16, 16), theme::kTextSecondary));
    next_btn_->setIconSize(QSize(16, 16));

    repeat_btn_ = makeIconButton(32, centerWidget);

    transportRow->addWidget(shuffle_btn_);
    transportRow->addWidget(prev_btn_);
    transportRow->addWidget(play_btn_);
    transportRow->addWidget(next_btn_);
    transportRow->addWidget(repeat_btn_);
    transportRow->addStretch();
    centerLayout->addLayout(transportRow);

    auto* seekRow = new QHBoxLayout();
    seekRow->setContentsMargins(12, 0, 12, 0);
    seekRow->setSpacing(8);

    pos_label_ = new QLabel(QStringLiteral("0:00"), centerWidget);
    pos_label_->setFixedWidth(36);
    pos_label_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    pos_label_->setStyleSheet(QStringLiteral("font-size: 11px; color: #B3B3B3;"));

    seek_slider_ = new ScrubSlider(centerWidget);

    dur_label_ = new QLabel(QStringLiteral("0:00"), centerWidget);
    dur_label_->setFixedWidth(36);
    dur_label_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    dur_label_->setStyleSheet(QStringLiteral("font-size: 11px; color: #B3B3B3;"));

    seekRow->addWidget(pos_label_);
    seekRow->addWidget(seek_slider_, 1);
    seekRow->addWidget(dur_label_);
    centerLayout->addLayout(seekRow);

    rootLayout->addWidget(centerWidget, 44);

    // Right: Queue + Mute + Volume (28%)
    auto* rightWidget = new QWidget(this);
    auto* rightLayout = new QHBoxLayout(rightWidget);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(8);
    rightLayout->addStretch();

    lyrics_btn_ = makeIconButton(30, rightWidget);
    lyrics_btn_->setObjectName(QStringLiteral("lyricsButton"));
    lyrics_btn_->setToolTip(QStringLiteral("Lyrics (L)"));
    lyrics_btn_->setIcon(
        icons::makeIcon(icons::Glyph::Lyrics, QSize(16, 16), theme::kTextSecondary));
    lyrics_btn_->setIconSize(QSize(16, 16));

    queue_btn_ = makeIconButton(30, rightWidget);
    queue_btn_->setIcon(icons::makeIcon(icons::Glyph::Queue, QSize(16, 16), theme::kTextSecondary));
    queue_btn_->setIconSize(QSize(16, 16));

    mute_btn_ = makeIconButton(30, rightWidget);
    mute_btn_->setIconSize(QSize(16, 16));

    volume_slider_ = new ScrubSlider(rightWidget);
    volume_slider_->setFixedWidth(96);

    rightLayout->addWidget(lyrics_btn_);
    rightLayout->addWidget(queue_btn_);
    rightLayout->addWidget(mute_btn_);
    rightLayout->addWidget(volume_slider_);

    rootLayout->addWidget(rightWidget, 28);

    // Control wiring
    connect(shuffle_btn_, &QPushButton::clicked, this, [this]() {
        if (player_) player_->setShuffle(!player_->shuffle());
    });
    connect(prev_btn_, &QPushButton::clicked, this, [this]() {
        if (player_) player_->previousTrack();
    });
    connect(play_btn_, &QPushButton::clicked, this, [this]() {
        if (player_) player_->togglePlayPause();
    });
    connect(next_btn_, &QPushButton::clicked, this, [this]() {
        if (player_) player_->nextTrack();
    });
    connect(repeat_btn_, &QPushButton::clicked, this, [this]() {
        if (player_) player_->cycleRepeat();
    });
    connect(lyrics_btn_, &QPushButton::clicked, this, &NowPlayingBar::toggleLyricsRequested);
    connect(queue_btn_, &QPushButton::clicked, this, &NowPlayingBar::toggleQueueRequested);
    connect(mute_btn_, &QPushButton::clicked, this, [this]() {
        if (player_) player_->setMuted(!player_->muted());
    });

    connect(seek_slider_, &ScrubSlider::scrubMoved, this, [this](double r) {
        if (!player_) return;
        const int dur = player_->currentTrack().value(QStringLiteral("durationMs")).toInt();
        pos_label_->setText(theme::formatDurationMs(static_cast<int>(r * dur)));
    });
    connect(seek_slider_, &ScrubSlider::scrubReleased, this, [this](double r) {
        if (!player_) return;
        const int dur = player_->currentTrack().value(QStringLiteral("durationMs")).toInt();
        if (dur > 0) player_->seekMs(static_cast<int>(r * dur));
    });

    auto applyVol = [this](double r) {
        if (!player_) return;
        const float v = static_cast<float>(std::clamp(r, 0.0, 1.0));
        if (player_->muted() && v > 0.0f) player_->setMuted(false);
        player_->setVolume(v);
    };
    connect(volume_slider_, &ScrubSlider::scrubMoved, this, applyVol);
    connect(volume_slider_, &ScrubSlider::scrubReleased, this, applyVol);

    if (art_loader_) {
        connect(art_loader_, &ArtImageLoader::imageLoaded, this,
                [this](const QString& url, const QSize&, const QPixmap& pm) {
                    if (url == current_art_url_ && !url.isEmpty()) {
                        art_label_->setPixmap(
                            icons::roundedPixmap(pm, QSize(50, 50), 6, theme::kSurfaceElevated));
                    }
                });
    }

    if (player_) {
        connect(player_, &PlayerBridge::currentTrackChanged, this, &NowPlayingBar::updateTrackInfo);
        connect(player_, &PlayerBridge::playingChanged, this,
                &NowPlayingBar::updatePlaybackControls);
        connect(player_, &PlayerBridge::shuffleChanged, this,
                &NowPlayingBar::updatePlaybackControls);
        connect(player_, &PlayerBridge::repeatModeChanged, this,
                &NowPlayingBar::updatePlaybackControls);
        connect(player_, &PlayerBridge::positionMsChanged, this, &NowPlayingBar::updateProgress);
        connect(player_, &PlayerBridge::volumeChanged, this, &NowPlayingBar::updateVolume);
        connect(player_, &PlayerBridge::mutedChanged, this, &NowPlayingBar::updateVolume);
        connect(player_, &PlayerBridge::accentColorChanged, this, [this]() {
            if (player_) animateAccentTo(player_->accentColor());
        });
    }

    if (library_) {
        connect(library_, &LibraryBridge::likedTracksChanged, this,
                &NowPlayingBar::updateLikeButton);
    }

    updateTrackInfo();
    updatePlaybackControls();
    updateProgress();
    updateVolume();
}

void NowPlayingBar::animateAccentTo(const QColor& target) {
    accent_anim_->stop();
    accent_anim_->setStartValue(animated_accent_);
    accent_anim_->setEndValue(target);
    accent_anim_->start();
}

void NowPlayingBar::setLyricsActive(bool active) {
    if (lyrics_active_ == active) return;
    lyrics_active_ = active;
    if (lyrics_btn_) {
        lyrics_btn_->setIcon(icons::makeIcon(icons::Glyph::Lyrics, QSize(16, 16),
                                             active ? theme::kAccent : theme::kTextSecondary));
    }
}

void NowPlayingBar::updateTrackInfo() {
    const QVariantMap tr = player_ ? player_->currentTrack() : QVariantMap{};
    const QString id = tr.value(QStringLiteral("id")).toString();
    const QString title = tr.value(QStringLiteral("title")).toString();
    const QString artist = tr.value(QStringLiteral("artist")).toString();
    const QString artUrl = tr.value(QStringLiteral("artUrl")).toString();

    current_track_id_ = id;
    current_artist_id_ = tr.value(QStringLiteral("artistId")).toString();
    current_artist_name_ = artist;
    title_label_->setText(title.isEmpty() ? QStringLiteral("No track playing") : title);
    artist_btn_->setText(artist);
    artist_btn_->setVisible(!artist.isEmpty());
    updateLikeButton();

    if (artUrl != current_art_url_) {
        current_art_url_ = artUrl;
        if (artUrl.isEmpty() || !art_loader_) {
            art_label_->setPixmap(
                icons::roundedPixmap({}, QSize(50, 50), 6, theme::kSurfaceElevated));
        } else {
            QPixmap cached = art_loader_->cachedPixmap(artUrl, QSize(100, 100));
            if (!cached.isNull()) {
                art_label_->setPixmap(
                    icons::roundedPixmap(cached, QSize(50, 50), 6, theme::kSurfaceElevated));
            } else {
                art_label_->setPixmap(
                    icons::roundedPixmap({}, QSize(50, 50), 6, theme::kSurfaceElevated));
                art_loader_->requestImage(artUrl, QSize(100, 100));
            }
        }
    }
    updateProgress();
}

void NowPlayingBar::updateLikeButton() {
    if (!like_btn_) return;
    if (current_track_id_.isEmpty()) {
        like_btn_->hide();
        return;
    }
    like_btn_->show();
    const bool liked = library_ && library_->isTrackLiked(current_track_id_);
    like_btn_->setText(liked ? QStringLiteral("♥") : QStringLiteral("♡"));
    like_btn_->setToolTip(liked ? QStringLiteral("Remove from Liked Songs")
                                : QStringLiteral("Save to Liked Songs"));
    like_btn_->setStyleSheet(
        QStringLiteral("QPushButton { background: transparent; border: none; "
                       "border-radius: 14px; font-size: 16px; color: %1; }"
                       "QPushButton:hover { background: #282828; color: %2; }")
            .arg(liked ? QStringLiteral("#1DB954") : QStringLiteral("#B3B3B3"),
                 liked ? QStringLiteral("#1ED760") : QStringLiteral("#FFFFFF")));
}

void NowPlayingBar::updatePlaybackControls() {
    const bool playing = player_ && player_->playing();
    const bool shuffle = player_ && player_->shuffle();
    const bool repeat = player_ && (player_->repeatMode() > 0);

    play_btn_->setIcon(icons::makeIcon(playing ? icons::Glyph::Pause : icons::Glyph::Play,
                                       QSize(16, 16), QColor(0, 0, 0)));

    shuffle_btn_->setIcon(icons::makeIcon(icons::Glyph::Shuffle, QSize(16, 16),
                                          shuffle ? theme::kAccent : theme::kTextSecondary));
    shuffle_btn_->setIconSize(QSize(16, 16));

    repeat_btn_->setIcon(icons::makeIcon(icons::Glyph::Repeat, QSize(16, 16),
                                         repeat ? theme::kAccent : theme::kTextSecondary));
    repeat_btn_->setIconSize(QSize(16, 16));
}

void NowPlayingBar::updateProgress() {
    const int dur =
        player_ ? player_->currentTrack().value(QStringLiteral("durationMs")).toInt() : 0;
    const int pos = player_ ? player_->positionMs() : 0;

    dur_label_->setText(theme::formatDurationMs(dur));
    seek_slider_->setInteractive(dur > 0);
    if (!seek_slider_->isDragging()) {
        pos_label_->setText(theme::formatDurationMs(pos));
        seek_slider_->setRatio(dur > 0 ? static_cast<double>(pos) / dur : 0.0);
    }
}

void NowPlayingBar::updateVolume() {
    const bool muted = !player_ || player_->muted() || player_->volume() <= 0.001f;
    const double level =
        (!player_ || player_->muted()) ? 0.0 : std::clamp<double>(player_->volume(), 0.0, 1.0);

    mute_btn_->setIcon(icons::makeIcon(muted ? icons::Glyph::VolumeMuted : icons::Glyph::VolumeOn,
                                       QSize(16, 16), theme::kTextSecondary));
    if (!volume_slider_->isDragging()) {
        volume_slider_->setRatio(level);
    }
}

void NowPlayingBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kSurface);

    QColor tint = animated_accent_;
    tint.setAlphaF(0.12);
    p.fillRect(rect(), tint);

    p.fillRect(QRect(0, 0, width(), 1), theme::kBorder);
}

}  // namespace sppoti::app
