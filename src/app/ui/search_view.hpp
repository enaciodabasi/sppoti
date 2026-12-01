#pragma once

#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QTimer>
#include <QVariantMap>
#include <QWidget>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"

namespace sppoti::app {

class SearchView : public QWidget {
    Q_OBJECT

public:
    explicit SearchView(LibraryBridge* library, PlayerBridge* player, ArtImageLoader* art_loader,
                        QWidget* parent = nullptr);

    void focusSearch();
    void searchFor(const QString& query);

signals:
    void albumOpened(const QVariantMap& albumData);
    void artistOpened(const QVariantMap& artistData);

protected:
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rebuildShelves();
    void updateTracksSection();

    LibraryBridge* library_{nullptr};
    PlayerBridge* player_{nullptr};
    ArtImageLoader* art_loader_{nullptr};

    QLineEdit* search_input_{nullptr};
    QTimer* debounce_timer_{nullptr};

    QWidget* artists_section_{nullptr};
    QLabel* artists_title_{nullptr};
    QListWidget* artists_list_{nullptr};

    QWidget* albums_section_{nullptr};
    QLabel* albums_title_{nullptr};
    QListWidget* albums_list_{nullptr};

    QWidget* tracks_section_{nullptr};
    QListView* tracks_list_{nullptr};
};

}  // namespace sppoti::app
