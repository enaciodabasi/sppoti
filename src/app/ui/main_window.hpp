#pragma once

#include <QAction>
#include <QCloseEvent>
#include <QColor>
#include <QPushButton>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QVariantAnimation>
#include <QVariantMap>
#include <QWidget>
#include <vector>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/ui/error_banner.hpp"
#include "app/ui/home_view.hpp"
#include "app/ui/login_overlay.hpp"
#include "app/ui/lyrics_view.hpp"
#include "app/ui/now_playing_bar.hpp"
#include "app/ui/queue_drawer.hpp"
#include "app/ui/search_view.hpp"
#include "app/ui/sidebar.hpp"
#include "app/ui/track_table_view.hpp"

namespace sppoti::app {

class AccentHeaderPane : public QWidget {
    Q_OBJECT

public:
    explicit AccentHeaderPane(QWidget* parent = nullptr);
    void animateAccentTo(const QColor& color);
    QColor currentAccent() const noexcept { return accent_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QColor accent_{30, 215, 96};
    QVariantAnimation* anim_{nullptr};
};

class MainWindow : public QWidget {
    Q_OBJECT

public:
    MainWindow(PlayerBridge* player, LibraryBridge* library, ArtImageLoader* art_loader,
               QWidget* parent = nullptr);

    void raiseAndActivate();
    void saveUiState();
    void restoreUiState();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    struct NavEntry {
        QString type;  // "home", "search", "playlist", "album", "artist"
        QString id;
        QVariantMap data;
        bool operator==(const NavEntry& other) const;
    };

    void setupShortcuts();
    void setupSystemTray();
    bool isTextInputActive() const;
    void pushNav(const NavEntry& entry);
    void applyNav(const NavEntry& entry);
    void goBack();
    void goForward();
    void toggleLyricsView();
    void updateNavButtons();

    PlayerBridge* player_{nullptr};
    LibraryBridge* library_{nullptr};
    ArtImageLoader* art_loader_{nullptr};

    Sidebar* sidebar_{nullptr};
    AccentHeaderPane* content_pane_{nullptr};
    QPushButton* back_btn_{nullptr};
    QPushButton* forward_btn_{nullptr};
    QStackedWidget* view_stack_{nullptr};
    HomeView* home_view_{nullptr};
    TrackTableView* track_table_view_{nullptr};
    SearchView* search_view_{nullptr};
    LyricsView* lyrics_view_{nullptr};
    QWidget* pre_lyrics_view_{nullptr};
    QueueDrawer* queue_drawer_{nullptr};
    NowPlayingBar* now_playing_bar_{nullptr};
    ErrorBanner* error_banner_{nullptr};
    LoginOverlay* login_overlay_{nullptr};

    QSystemTrayIcon* tray_icon_{nullptr};
    QAction* tray_play_action_{nullptr};
    bool quitting_{false};

    std::vector<NavEntry> nav_history_{{NavEntry{QStringLiteral("home"), {}, {}}}};
    size_t nav_index_{0};
};

}  // namespace sppoti::app
