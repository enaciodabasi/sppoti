#pragma once

#include <QAbstractListModel>
#include <QString>
#include <string>
#include <unordered_set>
#include <vector>

#include "core/types.hpp"

namespace sppoti::app {

class TrackListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        TrackIdRole = Qt::UserRole + 1,
        UriRole,
        TitleRole,
        ArtistRole,
        AlbumRole,
        DurationMsRole,
        ArtUrlRole,
        IsPlayingRole,
        IsLikedRole,
        AlbumIdRole,
        ArtistIdRole
    };
    Q_ENUM(Roles)

    explicit TrackListModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(tracks_.size());
    }
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setTracks(std::vector<sppoti::core::Track> tracks, const std::string& playing_uri = "");
    void setLikedIds(const std::unordered_set<std::string>& liked_ids);
    const std::vector<sppoti::core::Track>& tracks() const noexcept { return tracks_; }

private:
    std::vector<sppoti::core::Track> tracks_{};
    std::string playing_uri_{};
    std::unordered_set<std::string> liked_ids_{};
};

}  // namespace sppoti::app
