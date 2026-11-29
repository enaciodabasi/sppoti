#include "app/models/track_list_model.hpp"

namespace sppoti::app {

QVariant TrackListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(tracks_.size()))
        return {};
    const auto& t = tracks_[static_cast<size_t>(index.row())];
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
            return !playing_uri_.empty() && t.uri == playing_uri_;
        case IsLikedRole:
            return !t.id.empty() && liked_ids_.contains(t.id);
        case AlbumIdRole:
            return QString::fromStdString(t.album_id);
        case ArtistIdRole:
            return QString::fromStdString(t.artist_id);
        default:
            return {};
    }
}

QHash<int, QByteArray> TrackListModel::roleNames() const {
    return {{TrackIdRole, "trackId"},  {UriRole, "uri"},
            {TitleRole, "title"},      {ArtistRole, "artist"},
            {AlbumRole, "album"},      {DurationMsRole, "durationMs"},
            {ArtUrlRole, "artUrl"},    {IsPlayingRole, "isPlaying"},
            {IsLikedRole, "isLiked"},  {AlbumIdRole, "albumId"},
            {ArtistIdRole, "artistId"}};
}

void TrackListModel::setTracks(std::vector<sppoti::core::Track> tracks,
                               const std::string& playing_uri) {
    if (tracks_ == tracks) {
        if (playing_uri_ != playing_uri) {
            const std::string old_uri = std::move(playing_uri_);
            playing_uri_ = playing_uri;
            for (int i = 0; i < static_cast<int>(tracks_.size()); ++i) {
                const auto& u = tracks_[static_cast<size_t>(i)].uri;
                if (u == old_uri || u == playing_uri_) {
                    const auto idx = index(i, 0);
                    emit dataChanged(idx, idx, {IsPlayingRole});
                }
            }
        }
        return;
    }
    beginResetModel();
    tracks_ = std::move(tracks);
    playing_uri_ = playing_uri;
    endResetModel();
}

void TrackListModel::setLikedIds(const std::unordered_set<std::string>& liked_ids) {
    if (liked_ids_ == liked_ids) return;
    liked_ids_ = liked_ids;
    if (!tracks_.empty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(tracks_.size()) - 1, 0),
                         {IsLikedRole});
    }
}

}  // namespace sppoti::app
