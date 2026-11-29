#pragma once

#include <QListView>
#include <QPropertyAnimation>
#include <QWidget>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"

namespace sppoti::app {

class QueueDrawer : public QWidget {
    Q_OBJECT
    Q_PROPERTY(bool isOpen READ isOpen WRITE setOpen NOTIFY openChanged)

public:
    explicit QueueDrawer(LibraryBridge* library, PlayerBridge* player, ArtImageLoader* art_loader,
                         QWidget* parent = nullptr);

    bool isOpen() const noexcept { return is_open_; }
    void setOpen(bool open);
    void toggle() { setOpen(!is_open_); }

signals:
    void openChanged(bool open);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    PlayerBridge* player_{nullptr};
    bool is_open_{true};
    QPropertyAnimation* width_anim_{nullptr};
    QListView* queue_list_{nullptr};
};

}  // namespace sppoti::app
