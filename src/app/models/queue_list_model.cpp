#include "app/models/queue_list_model.hpp"

namespace sppoti::app {

QVariant QueueListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(items_.size()))
        return {};
    const auto& t = items_[static_cast<size_t>(index.row())];
    switch (role) {
        case TrackIdRole:
            return QString::fromStdString(t.id);
        case UriRole:
            return QString::fromStdString(t.uri);
        case TitleRole:
            return QString::fromStdString(t.title);
        case ArtistRole:
            return QString::fromStdString(t.artist);
        case AlbumRole:
            return QString::fromStdString(t.album);
        case DurationMsRole:
            return static_cast<qulonglong>(t.duration_ms);
        case ArtUrlRole:
            return QString::fromStdString(t.art_url);
        case IsPlayingRole:
            return current_index_.has_value() &&
                   static_cast<size_t>(index.row()) == *current_index_;
        default:
            return {};
    }
}

QHash<int, QByteArray> QueueListModel::roleNames() const {
    return {{TrackIdRole, "trackId"}, {UriRole, "uri"},
            {TitleRole, "title"},     {ArtistRole, "artist"},
            {AlbumRole, "album"},     {DurationMsRole, "durationMs"},
            {ArtUrlRole, "artUrl"},   {IsPlayingRole, "isPlaying"}};
}

void QueueListModel::setQueue(const sppoti::core::QueueState& queue) {
    if (items_ == queue.items) {
        if (current_index_ != queue.current_index) {
            const auto old_idx = current_index_;
            current_index_ = queue.current_index;
            if (old_idx.has_value() && *old_idx < items_.size()) {
                const auto idx = index(static_cast<int>(*old_idx), 0);
                emit dataChanged(idx, idx, {IsPlayingRole});
            }
            if (current_index_.has_value() && *current_index_ < items_.size()) {
                const auto idx = index(static_cast<int>(*current_index_), 0);
                emit dataChanged(idx, idx, {IsPlayingRole});
            }
        }
        return;
    }
    beginResetModel();
    items_ = queue.items;
    current_index_ = queue.current_index;
    endResetModel();
}

}  // namespace sppoti::app
