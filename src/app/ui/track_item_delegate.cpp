#include "app/ui/track_item_delegate.hpp"

#include <QEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include "app/models/track_list_model.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/theme.hpp"

namespace sppoti::app {

TrackItemDelegate::TrackItemDelegate(ArtImageLoader* art_loader, Mode mode, QObject* parent)
    : QStyledItemDelegate(parent), art_loader_(art_loader), mode_(mode) {}

QSize TrackItemDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const {
    switch (mode_) {
        case Mode::Table:
            return {option.rect.width(), theme::kTrackRowHeight};
        case Mode::SearchCompact:
            return {option.rect.width(), 48};
        case Mode::Queue:
            return {option.rect.width(), 44};
    }
    return {option.rect.width(), theme::kTrackRowHeight};
}

QRect TrackItemDelegate::enqueueButtonRect(const QRect& rowRect) const {
    if (mode_ == Mode::Queue) return {};
    constexpr int btnSize = 24;
    const int rightMargin = 16 + 50 + 12;
    const int x = rowRect.right() - rightMargin - btnSize;
    const int y = rowRect.center().y() - btnSize / 2;
    return QRect(x, y, btnSize, btnSize);
}

QRect TrackItemDelegate::heartButtonRect(const QRect& rowRect) const {
    if (mode_ == Mode::Queue) return {};
    const QRect enq = enqueueButtonRect(rowRect);
    return QRect(enq.left() - 28, enq.top(), 24, 24);
}

void TrackItemDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QRect rect = option.rect;
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);

    if (hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme::kSurfaceHover);
        if (mode_ == Mode::Queue) {
            painter->drawRect(rect);
        } else {
            painter->drawRoundedRect(rect.adjusted(4, 1, -4, -1), theme::kRadius, theme::kRadius);
        }
    }

    const QString title = index.data(TrackListModel::TitleRole).toString();
    const QString artist = index.data(TrackListModel::ArtistRole).toString();
    const QString album = index.data(TrackListModel::AlbumRole).toString();
    const QString artUrl = index.data(TrackListModel::ArtUrlRole).toString();
    const int durationMs = index.data(TrackListModel::DurationMsRole).toInt();
    const bool isPlaying = index.data(TrackListModel::IsPlayingRole).toBool();
    const bool isLiked = index.data(TrackListModel::IsLikedRole).toBool();

    const auto drawArt = [&](const QRect& artRect) {
        const QSize reqSize = artRect.size();
        if (art_loader_) {
            if (!artUrl.isEmpty() && !art_loader_->hasCachedRoundedPixmap(artUrl, reqSize, 4) &&
                art_loader_->cachedPixmap(artUrl, reqSize).isNull()) {
                art_loader_->requestImage(artUrl, reqSize);
            }
            const QPixmap rounded = art_loader_->cachedRoundedPixmap(artUrl, artRect.size(), 4,
                                                                     theme::kSurfaceElevated);
            painter->drawPixmap(artRect.topLeft(), rounded);
        } else {
            painter->drawPixmap(artRect.topLeft(), icons::roundedPixmap({}, artRect.size(), 4,
                                                                        theme::kSurfaceElevated));
        }
    };

    QFont titleFont = option.font;
    titleFont.setWeight(QFont::DemiBold);
    QFont subFont = option.font;

    if (mode_ == Mode::Queue) {
        const QRect artRect(rect.left() + 12, rect.center().y() - 15, 30, 30);
        drawArt(artRect);

        const int textX = artRect.right() + 10;
        const int textW = std::max(0, rect.right() - textX - 12);
        titleFont.setPixelSize(12);
        subFont.setPixelSize(11);

        painter->setFont(titleFont);
        painter->setPen(isPlaying ? theme::kAccent : theme::kTextPrimary);
        painter->drawText(QRect(textX, rect.top() + 6, textW, 16), Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(titleFont).elidedText(title, Qt::ElideRight, textW));

        painter->setFont(subFont);
        painter->setPen(theme::kTextSecondary);
        painter->drawText(QRect(textX, rect.top() + 22, textW, 15),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(subFont).elidedText(artist, Qt::ElideRight, textW));
        painter->restore();
        return;
    }

    int x = rect.left() + 16;
    const int totalW = rect.width() - 32;

    if (mode_ == Mode::Table) {
        QFont idxFont = option.font;
        idxFont.setPixelSize(13);
        painter->setFont(idxFont);
        painter->setPen(isPlaying ? theme::kAccent : theme::kTextSecondary);
        const QString idxText = isPlaying ? QStringLiteral("▶") : QString::number(index.row() + 1);
        painter->drawText(QRect(x, rect.top(), 32, rect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                          idxText);
        x += 32 + 12;

        const QRect artRect(x, rect.center().y() - 19, 38, 38);
        drawArt(artRect);
        x += 38 + 12;

        const int titleColW = std::max(80, static_cast<int>(totalW * 0.45) - 50);
        titleFont.setPixelSize(13);
        subFont.setPixelSize(11);

        painter->setFont(titleFont);
        painter->setPen(isPlaying ? theme::kAccent : theme::kTextPrimary);
        painter->drawText(QRect(x, rect.top() + 8, titleColW, 18), Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(titleFont).elidedText(title, Qt::ElideRight, titleColW));

        painter->setFont(subFont);
        painter->setPen(theme::kTextSecondary);
        painter->drawText(QRect(x, rect.top() + 27, titleColW, 16),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(subFont).elidedText(artist, Qt::ElideRight, titleColW));
        x += titleColW + 12;

        const QRect heartRect = heartButtonRect(rect);
        const int albumW = std::max(0, heartRect.left() - x - 12);
        QFont albFont = option.font;
        albFont.setPixelSize(12);
        painter->setFont(albFont);
        painter->setPen(theme::kTextSecondary);
        painter->drawText(QRect(x, rect.top(), albumW, rect.height()),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(albFont).elidedText(album, Qt::ElideRight, albumW));
    } else {
        // SearchCompact
        const QRect artRect(x, rect.center().y() - 17, 34, 34);
        drawArt(artRect);
        x += 34 + 12;

        const QRect heartRect = heartButtonRect(rect);
        const int titleColW = std::max(60, heartRect.left() - x - 12);
        titleFont.setPixelSize(13);
        subFont.setPixelSize(11);

        painter->setFont(titleFont);
        painter->setPen(isPlaying ? theme::kAccent : theme::kTextPrimary);
        painter->drawText(QRect(x, rect.top() + 6, titleColW, 18), Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(titleFont).elidedText(title, Qt::ElideRight, titleColW));

        const QString subtitle =
            album.isEmpty() ? artist : QStringLiteral("%1 • %2").arg(artist, album);
        painter->setFont(subFont);
        painter->setPen(theme::kTextSecondary);
        painter->drawText(QRect(x, rect.top() + 25, titleColW, 16),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(subFont).elidedText(subtitle, Qt::ElideRight, titleColW));
    }

    // Heart like/unlike button (visible when liked or hovered)
    const QRect heartRect = heartButtonRect(rect);
    if ((isLiked || hovered) && heartRect.isValid()) {
        const bool overHeart = heartRect.contains(hover_pos_);
        QFont heartFont = option.font;
        heartFont.setPixelSize(14);
        painter->setFont(heartFont);
        painter->setPen(isLiked ? theme::kAccent
                                : (overHeart ? theme::kTextPrimary : theme::kTextSecondary));
        painter->drawText(heartRect, Qt::AlignCenter,
                          isLiked ? QStringLiteral("♥") : QStringLiteral("♡"));
    }

    // Hover '+' enqueue button
    const QRect btnRect = enqueueButtonRect(rect);
    if (hovered && btnRect.isValid()) {
        const bool overBtn = btnRect.contains(hover_pos_);
        if (overBtn) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(theme::kSurfaceElevated);
            painter->drawEllipse(btnRect);
        }
        QFont plusFont = option.font;
        plusFont.setPixelSize(15);
        plusFont.setWeight(QFont::Bold);
        painter->setFont(plusFont);
        painter->setPen(overBtn ? theme::kAccent : theme::kTextSecondary);
        painter->drawText(btnRect, Qt::AlignCenter, QStringLiteral("+"));
    }

    // Duration column
    QFont durFont = option.font;
    durFont.setPixelSize(12);
    painter->setFont(durFont);
    painter->setPen(theme::kTextSecondary);
    const QRect durRect(rect.right() - 16 - 50, rect.top(), 50, rect.height());
    painter->drawText(durRect, Qt::AlignVCenter | Qt::AlignRight,
                      theme::formatDurationMs(durationMs));

    painter->restore();
}

bool TrackItemDelegate::editorEvent(QEvent* event, QAbstractItemModel*,
                                    const QStyleOptionViewItem& option, const QModelIndex& index) {
    if (mode_ == Mode::Queue) return false;

    if (event->type() == QEvent::MouseMove) {
        auto* me = static_cast<QMouseEvent*>(event);
        hover_pos_ = me->pos();
        return false;
    }

    if (event->type() == QEvent::MouseButtonRelease) {
        auto* me = static_cast<QMouseEvent*>(event);
        if (me->button() == Qt::LeftButton) {
            if (enqueueButtonRect(option.rect).contains(me->pos())) {
                const QString uri = index.data(TrackListModel::UriRole).toString();
                if (!uri.isEmpty()) emit enqueueRequested(uri);
                return true;
            }
            if (heartButtonRect(option.rect).contains(me->pos())) {
                const QString trackId = index.data(TrackListModel::TrackIdRole).toString();
                if (!trackId.isEmpty()) emit toggleLikeRequested(trackId);
                return true;
            }
        }
    }

    return false;
}

}  // namespace sppoti::app
