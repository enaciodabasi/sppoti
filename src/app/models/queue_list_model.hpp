#pragma once

#include <QAbstractListModel>
#include <QString>
#include <optional>
#include <vector>

#include "core/types.hpp"

namespace sppoti::app {

class QueueListModel : public QAbstractListModel {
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
        IsPlayingRole
    };
    Q_ENUM(Roles)

    explicit QueueListModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : static_cast<int>(items_.size());
    }
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setQueue(const sppoti::core::QueueState& queue);

private:
    std::vector<sppoti::core::Track> items_{};
    std::optional<size_t> current_index_{};
};

}  // namespace sppoti::app
