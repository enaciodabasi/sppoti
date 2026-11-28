#pragma once

#include <QStyledItemDelegate>

#include "app/models/art_image_loader.hpp"

namespace sppoti::app {

class TrackItemDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    enum class Mode {
        Table,
        SearchCompact,
        Queue,
    };

    explicit TrackItemDelegate(ArtImageLoader* art_loader, Mode mode = Mode::Table,
                               QObject* parent = nullptr);

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option,
                     const QModelIndex& index) override;

signals:
    void enqueueRequested(const QString& uri);
    void toggleLikeRequested(const QString& trackId);

private:
    QRect enqueueButtonRect(const QRect& rowRect) const;
    QRect heartButtonRect(const QRect& rowRect) const;

    ArtImageLoader* art_loader_{nullptr};
    Mode mode_{Mode::Table};
    QPoint hover_pos_{-1, -1};
};

}  // namespace sppoti::app
