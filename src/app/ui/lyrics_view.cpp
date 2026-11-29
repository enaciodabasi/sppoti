#include "app/ui/lyrics_view.hpp"

#include <QEasingCurve>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>
#include <algorithm>

#include "app/ui/theme.hpp"

namespace sppoti::app {

namespace {

constexpr int kHorizontalPad = 48;
constexpr int kMaxTextWidth = 720;
constexpr int kLineSpacing = 22;
constexpr int kHeaderHeight = 84;

}  // namespace

LyricsView::LyricsView(PlayerBridge* player, QWidget* parent)
    : QAbstractScrollArea(parent), player_(player) {
    setObjectName(QStringLiteral("lyricsView"));
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);
    viewport()->setMouseTracking(true);
    setStyleSheet(QStringLiteral("QAbstractScrollArea { background: transparent; border: none; }"));

    scroll_anim_ = new QPropertyAnimation(verticalScrollBar(), "value", this);
    scroll_anim_->setDuration(220);
    scroll_anim_->setEasingCurve(QEasingCurve::OutCubic);

    if (player_) {
        connect(player_, &PlayerBridge::lyricsChanged, this, &LyricsView::syncLyrics);
        connect(player_, &PlayerBridge::currentTrackChanged, this, [this]() {
            const QVariantMap tr = player_->currentTrack();
            header_title_ = tr.value(QStringLiteral("title")).toString();
            header_artist_ = tr.value(QStringLiteral("artist")).toString();
            if (isVisible()) {
                player_->fetchLyrics();
            }
            viewport()->update();
        });
        connect(player_, &PlayerBridge::positionMsChanged, this, [this]() {
            if (isVisible() && is_synced_) {
                updateActiveLine(true);
            }
        });

        const QVariantMap tr = player_->currentTrack();
        header_title_ = tr.value(QStringLiteral("title")).toString();
        header_artist_ = tr.value(QStringLiteral("artist")).toString();
    }

    syncLyrics();
}

void LyricsView::showEvent(QShowEvent* event) {
    QAbstractScrollArea::showEvent(event);
    if (player_) {
        player_->setHighPrecisionPosition(true);
        player_->fetchLyrics();
    }
    has_manual_scroll_ = false;
    updateActiveLine(true);
}

void LyricsView::hideEvent(QHideEvent* event) {
    if (player_) {
        player_->setHighPrecisionPosition(false);
    }
    scroll_anim_->stop();
    QAbstractScrollArea::hideEvent(event);
}

void LyricsView::syncLyrics() {
    lines_.clear();
    is_synced_ = false;
    active_index_ = -1;
    hover_index_ = -1;
    status_message_.clear();
    is_loading_ = player_ && player_->loadingLyrics();

    if (!player_ || player_->currentTrack().isEmpty()) {
        status_message_ = QStringLiteral("Play a track to view lyrics");
    } else if (is_loading_) {
        status_message_ = QStringLiteral("Loading lyrics...");
    } else if (const auto& lyr = player_->currentLyrics(); lyr.has_value()) {
        if (lyr->instrumental) {
            status_message_ = QStringLiteral("Instrumental");
        } else if (!lyr->synced.empty()) {
            is_synced_ = true;
            lines_.reserve(lyr->synced.size());
            for (const auto& line : lyr->synced) {
                QString txt = QString::fromStdString(line.text);
                if (txt.isEmpty()) txt = QStringLiteral("♪");
                lines_.push_back(LayoutLine{line.time_ms, std::move(txt), 0, 0});
            }
        } else if (!lyr->plain.empty()) {
            const QStringList split = QString::fromStdString(lyr->plain).split(QLatin1Char('\n'));
            lines_.reserve(static_cast<size_t>(split.size()));
            for (const QString& s : split) {
                lines_.push_back(LayoutLine{0, s.trimmed(), 0, 0});
            }
        } else {
            status_message_ = QStringLiteral("No lyrics found for this track");
        }
    } else {
        status_message_ = QStringLiteral("No lyrics loaded");
    }

    relayoutLines();
    verticalScrollBar()->setValue(0);
    if (is_synced_) {
        updateActiveLine(false);
    }
    viewport()->update();
}

void LyricsView::relayoutLines() {
    const int vw = viewport()->width();
    const int textW = std::max(160, std::min(kMaxTextWidth, vw - kHorizontalPad * 2));

    QFont f = font();
    f.setPixelSize(24);
    f.setWeight(QFont::Bold);
    QFontMetrics fm(f);

    top_pad_ = kHeaderHeight + 24;
    bottom_pad_ = std::max(120, viewport()->height() / 2);

    int y = top_pad_;
    for (auto& line : lines_) {
        if (line.text.isEmpty()) {
            line.y = y;
            line.height = 18;
            y += line.height + kLineSpacing / 2;
            continue;
        }
        const QRect br =
            fm.boundingRect(QRect(0, 0, textW, 10000), Qt::AlignLeft | Qt::TextWordWrap, line.text);
        line.y = y;
        line.height = std::max(30, br.height() + 4);
        y += line.height + kLineSpacing;
    }

    total_height_ = y + bottom_pad_;
    const int maxScroll = std::max(0, total_height_ - viewport()->height());
    verticalScrollBar()->setRange(0, maxScroll);
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setSingleStep(40);
}

void LyricsView::updateActiveLine(bool allow_scroll) {
    if (!is_synced_ || lines_.empty() || !player_) return;

    const uint32_t pos = static_cast<uint32_t>(std::max(0, player_->positionMs()));
    auto it = std::upper_bound(lines_.begin(), lines_.end(), pos,
                               [](uint32_t t, const LayoutLine& l) { return t < l.time_ms; });

    const int next_idx =
        (it == lines_.begin()) ? -1 : static_cast<int>(std::distance(lines_.begin(), it) - 1);
    if (next_idx == active_index_) return;

    active_index_ = next_idx;
    viewport()->update();

    if (allow_scroll && active_index_ >= 0) {
        if (!has_manual_scroll_ || manual_scroll_timer_.elapsed() > 3000) {
            scrollToActiveLine();
        }
    }
}

void LyricsView::scrollToActiveLine() {
    if (active_index_ < 0 || active_index_ >= static_cast<int>(lines_.size())) return;
    const auto& line = lines_[static_cast<size_t>(active_index_)];
    const int target = std::clamp(line.y + line.height / 2 - viewport()->height() / 2, 0,
                                  verticalScrollBar()->maximum());
    if (std::abs(verticalScrollBar()->value() - target) < 4) return;
    scroll_anim_->stop();
    scroll_anim_->setStartValue(verticalScrollBar()->value());
    scroll_anim_->setEndValue(target);
    scroll_anim_->start();
}

int LyricsView::hitTestLine(int viewport_y) const {
    if (!is_synced_ || lines_.empty()) return -1;
    const int content_y = viewport_y + verticalScrollBar()->value();
    auto it = std::lower_bound(lines_.begin(), lines_.end(), content_y,
                               [](const LayoutLine& l, int y) { return (l.y + l.height) < y; });
    if (it != lines_.end() && content_y >= it->y && content_y <= (it->y + it->height)) {
        return static_cast<int>(std::distance(lines_.begin(), it));
    }
    return -1;
}

void LyricsView::resizeEvent(QResizeEvent* event) {
    QAbstractScrollArea::resizeEvent(event);
    relayoutLines();
    if (is_synced_ && active_index_ >= 0) {
        scrollToActiveLine();
    }
}

void LyricsView::wheelEvent(QWheelEvent* event) {
    scroll_anim_->stop();
    manual_scroll_timer_.restart();
    has_manual_scroll_ = true;
    QAbstractScrollArea::wheelEvent(event);
}

void LyricsView::mouseMoveEvent(QMouseEvent* event) {
    if (!is_synced_) return;
    const int hit = hitTestLine(static_cast<int>(event->position().y()));
    if (hit != hover_index_) {
        hover_index_ = hit;
        viewport()->setCursor(hover_index_ >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        viewport()->update();
    }
}

void LyricsView::mouseReleaseEvent(QMouseEvent* event) {
    if (is_synced_ && event->button() == Qt::LeftButton && player_) {
        const int hit = hitTestLine(static_cast<int>(event->position().y()));
        if (hit >= 0 && hit < static_cast<int>(lines_.size())) {
            has_manual_scroll_ = false;
            player_->seekMs(static_cast<int>(lines_[static_cast<size_t>(hit)].time_ms));
            return;
        }
    }
    QAbstractScrollArea::mouseReleaseEvent(event);
}

void LyricsView::leaveEvent(QEvent* event) {
    if (hover_index_ != -1) {
        hover_index_ = -1;
        viewport()->setCursor(Qt::ArrowCursor);
        viewport()->update();
    }
    QAbstractScrollArea::leaveEvent(event);
}

void LyricsView::paintEvent(QPaintEvent*) {
    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing, true);

    const int vw = viewport()->width();
    const int vh = viewport()->height();
    const int scrollY = verticalScrollBar()->value();
    const int textW = std::max(160, std::min(kMaxTextWidth, vw - kHorizontalPad * 2));
    const int leftX = (vw - textW) / 2;

    // Header (scrolls with content at top)
    if (!header_title_.isEmpty() && scrollY < kHeaderHeight + 40) {
        QFont titleF = font();
        titleF.setPixelSize(20);
        titleF.setWeight(QFont::Bold);
        p.setFont(titleF);
        p.setPen(theme::kTextPrimary);
        p.drawText(QRect(leftX, 16 - scrollY, textW, 28), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(titleF).elidedText(header_title_, Qt::ElideRight, textW));

        QFont artF = font();
        artF.setPixelSize(13);
        p.setFont(artF);
        p.setPen(theme::kTextSecondary);
        p.drawText(QRect(leftX, 46 - scrollY, textW, 20), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(artF).elidedText(header_artist_, Qt::ElideRight, textW));
    }

    if (lines_.empty()) {
        QFont statusF = font();
        statusF.setPixelSize(18);
        statusF.setWeight(QFont::DemiBold);
        p.setFont(statusF);
        p.setPen(theme::kTextSecondary);
        p.drawText(QRect(leftX, kHeaderHeight, textW, std::max(120, vh - kHeaderHeight)),
                   Qt::AlignCenter | Qt::TextWordWrap, status_message_);
        return;
    }

    // Paint ONLY visible lines (binary search first visible line)
    auto first = std::lower_bound(lines_.begin(), lines_.end(), scrollY - 40,
                                  [](const LayoutLine& l, int y) { return (l.y + l.height) < y; });

    QFont activeF = font();
    activeF.setPixelSize(24);
    activeF.setWeight(QFont::Bold);

    QFont normalF = font();
    normalF.setPixelSize(22);
    normalF.setWeight(QFont::DemiBold);

    for (auto it = first; it != lines_.end(); ++it) {
        const int drawY = it->y - scrollY;
        if (drawY > vh + 40) break;
        if (it->text.isEmpty()) continue;

        const int idx = static_cast<int>(std::distance(lines_.begin(), it));
        const bool isActive = is_synced_ && (idx == active_index_);
        const bool isPast = is_synced_ && (active_index_ >= 0) && (idx < active_index_);
        const bool isHovered = is_synced_ && (idx == hover_index_);

        p.setFont(isActive ? activeF : normalF);
        if (isActive) {
            p.setPen(theme::kTextPrimary);
        } else if (isHovered) {
            p.setPen(theme::kAccent);
        } else if (isPast) {
            p.setPen(QColor(0x72, 0x72, 0x72));
        } else {
            p.setPen(theme::kTextSecondary);
        }

        p.drawText(QRect(leftX, drawY, textW, it->height), Qt::AlignLeft | Qt::TextWordWrap,
                   it->text);
    }
}

}  // namespace sppoti::app
