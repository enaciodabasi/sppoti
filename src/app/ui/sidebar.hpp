#pragma once

#include <QListWidget>
#include <QPushButton>
#include <QString>
#include <QWidget>

#include "app/models/library_bridge.hpp"

namespace sppoti::app {

class Sidebar : public QWidget {
    Q_OBJECT

public:
    explicit Sidebar(LibraryBridge* library, QWidget* parent = nullptr);

    QString currentView() const { return current_view_; }
    QString activePlaylistId() const { return active_playlist_id_; }
    void setNavigationState(const QString& view, const QString& playlistId);

signals:
    void viewRequested(const QString& view);
    void playlistSelected(const QString& playlistId);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void rebuildPlaylists();
    void updateButtonStyles();

    LibraryBridge* library_{nullptr};
    QString current_view_{QStringLiteral("tracks")};
    QString active_playlist_id_{};
    QPushButton* home_btn_{nullptr};
    QPushButton* search_btn_{nullptr};
    QListWidget* playlist_list_{nullptr};
};

}  // namespace sppoti::app
