#include "app/ui/main_window.hpp"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>

#include "app/ui/icons.hpp"
#include "app/ui/theme.hpp"

namespace sppoti::app {

AccentHeaderPane::AccentHeaderPane(QWidget* parent) : QWidget(parent) {
    anim_ = new QVariantAnimation(this);
    anim_->setDuration(400);
    connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        accent_ = v.value<QColor>();
        update();
    });
}

void AccentHeaderPane::animateAccentTo(const QColor& color) {
    anim_->stop();
    anim_->setStartValue(accent_);
    anim_->setEndValue(color);
    anim_->start();
}

void AccentHeaderPane::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kBackground);

    QLinearGradient grad(0, 0, 0, 200);
    QColor top = accent_;
    top.setAlphaF(0.45);
    grad.setColorAt(0.0, top);
    grad.setColorAt(1.0, Qt::transparent);
    p.fillRect(QRect(0, 0, width(), 200), grad);
}

bool MainWindow::NavEntry::operator==(const NavEntry& other) const {
    if (type != other.type) return false;
    if (type == QStringLiteral("playlist")) return id == other.id;
    if (type == QStringLiteral("album") || type == QStringLiteral("artist")) {
        return data.value(QStringLiteral("id")) == other.data.value(QStringLiteral("id"));
    }
    return true;
}

MainWindow::MainWindow(PlayerBridge* player, LibraryBridge* library, ArtImageLoader* art_loader,
                       QWidget* parent)
    : QWidget(parent), player_(player), library_(library), art_loader_(art_loader) {
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QStringLiteral("Sppoti"));
    setWindowIcon(icons::makeIcon(icons::Glyph::BrandLogo, QSize(64, 64), theme::kAccent));
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                   Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    resize(1200, 800);

    auto* outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);

    auto* bodyRow = new QHBoxLayout();
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(0);

    sidebar_ = new Sidebar(library_, this);
    bodyRow->addWidget(sidebar_);

    content_pane_ = new AccentHeaderPane(this);
    if (player_) {
        content_pane_->animateAccentTo(player_->accentColor());
        connect(player_, &PlayerBridge::accentColorChanged, this, [this]() {
            if (player_) content_pane_->animateAccentTo(player_->accentColor());
        });
    }

    auto* contentLayout = new QVBoxLayout(content_pane_);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    // Top navigation bar (Back / Forward)
    auto* navBar = new QHBoxLayout();
    navBar->setContentsMargins(16, 12, 16, 4);
    navBar->setSpacing(8);

    auto makeNavBtn = [this](icons::Glyph glyph) {
        auto* btn = new QPushButton(content_pane_);
        btn->setFixedSize(30, 30);
        btn->setIcon(icons::makeIcon(glyph, QSize(14, 14), theme::kTextPrimary));
        btn->setIconSize(QSize(14, 14));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: rgba(24, 24, 24, 170); border: none; border-radius: 15px; }"
            "QPushButton:hover:enabled { background: #282828; }"
            "QPushButton:disabled { background: rgba(24, 24, 24, 80); }"));
        return btn;
    };

    back_btn_ = makeNavBtn(icons::Glyph::Back);
    forward_btn_ = makeNavBtn(icons::Glyph::Forward);
    connect(back_btn_, &QPushButton::clicked, this, &MainWindow::goBack);
    connect(forward_btn_, &QPushButton::clicked, this, &MainWindow::goForward);
    navBar->addWidget(back_btn_);
    navBar->addWidget(forward_btn_);
    navBar->addStretch();
    contentLayout->addLayout(navBar);

    view_stack_ = new QStackedWidget(content_pane_);
    home_view_ = new HomeView(library_, player_, art_loader_, view_stack_);
    track_table_view_ = new TrackTableView(library_, player_, art_loader_, view_stack_);
    search_view_ = new SearchView(library_, player_, art_loader_, view_stack_);
    lyrics_view_ = new LyricsView(player_, view_stack_);
    view_stack_->addWidget(home_view_);
    view_stack_->addWidget(track_table_view_);
    view_stack_->addWidget(search_view_);
    view_stack_->addWidget(lyrics_view_);
    view_stack_->setCurrentWidget(home_view_);
    sidebar_->setNavigationState(QStringLiteral("home"), QString{});
    connect(view_stack_, &QStackedWidget::currentChanged, this, [this]() {
        if (now_playing_bar_) {
            now_playing_bar_->setLyricsActive(view_stack_->currentWidget() == lyrics_view_);
        }
    });
    contentLayout->addWidget(view_stack_, 1);

    bodyRow->addWidget(content_pane_, 1);

    queue_drawer_ = new QueueDrawer(library_, player_, art_loader_, this);
    bodyRow->addWidget(queue_drawer_);

    outerLayout->addLayout(bodyRow, 1);

    now_playing_bar_ = new NowPlayingBar(player_, library_, art_loader_, this);
    outerLayout->addWidget(now_playing_bar_);

    // Overlays
    error_banner_ = new ErrorBanner(player_, this);
    login_overlay_ = new LoginOverlay(library_, this);

    // Navigation wiring
    connect(now_playing_bar_, &NowPlayingBar::toggleQueueRequested, queue_drawer_,
            &QueueDrawer::toggle);
    connect(now_playing_bar_, &NowPlayingBar::toggleLyricsRequested, this,
            &MainWindow::toggleLyricsView);
    connect(now_playing_bar_, &NowPlayingBar::artistClicked, this,
            [this](const QVariantMap& artistData) {
                const QString id = artistData.value(QStringLiteral("id")).toString();
                if (!id.isEmpty() && library_) {
                    sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
                    track_table_view_->setActivePlaylistId(QString{});
                    view_stack_->setCurrentWidget(track_table_view_);
                    library_->openArtist(artistData);
                    pushNav(NavEntry{QStringLiteral("artist"), {}, artistData});
                } else {
                    const QString name = artistData.value(QStringLiteral("name")).toString();
                    sidebar_->setNavigationState(QStringLiteral("search"),
                                                 sidebar_->activePlaylistId());
                    view_stack_->setCurrentWidget(search_view_);
                    pushNav(NavEntry{QStringLiteral("search"), {}, {}});
                    search_view_->searchFor(name);
                }
            });

    connect(sidebar_, &Sidebar::viewRequested, this, [this](const QString& view) {
        if (view == QStringLiteral("search")) {
            view_stack_->setCurrentWidget(search_view_);
            pushNav(NavEntry{QStringLiteral("search"), {}, {}});
            search_view_->focusSearch();
        } else {
            view_stack_->setCurrentWidget(home_view_);
            pushNav(NavEntry{QStringLiteral("home"), {}, {}});
        }
    });

    connect(sidebar_, &Sidebar::playlistSelected, this, [this](const QString& plId) {
        track_table_view_->setActivePlaylistId(plId);
        view_stack_->setCurrentWidget(track_table_view_);
        pushNav(NavEntry{QStringLiteral("playlist"), plId, {}});
    });

    connect(home_view_, &HomeView::likedSongsRequested, this, [this]() {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        pushNav(NavEntry{QStringLiteral("liked"), {}, {}});
    });

    connect(home_view_, &HomeView::playlistOpened, this, [this](const QString& plId) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), plId);
        track_table_view_->setActivePlaylistId(plId);
        view_stack_->setCurrentWidget(track_table_view_);
        pushNav(NavEntry{QStringLiteral("playlist"), plId, {}});
    });

    connect(home_view_, &HomeView::albumOpened, this, [this](const QVariantMap& albumData) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        pushNav(NavEntry{QStringLiteral("album"), {}, albumData});
    });

    connect(home_view_, &HomeView::artistOpened, this, [this](const QVariantMap& artistData) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        pushNav(NavEntry{QStringLiteral("artist"), {}, artistData});
    });

    connect(track_table_view_, &TrackTableView::albumOpened, this,
            [this](const QVariantMap& albumData) {
                sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
                track_table_view_->setActivePlaylistId(QString{});
                pushNav(NavEntry{QStringLiteral("album"), {}, albumData});
            });

    connect(track_table_view_, &TrackTableView::artistOpened, this,
            [this](const QVariantMap& artistData) {
                sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
                track_table_view_->setActivePlaylistId(QString{});
                pushNav(NavEntry{QStringLiteral("artist"), {}, artistData});
            });

    connect(track_table_view_, &TrackTableView::searchQueryRequested, this,
            [this](const QString& query) {
                sidebar_->setNavigationState(QStringLiteral("search"),
                                             sidebar_->activePlaylistId());
                view_stack_->setCurrentWidget(search_view_);
                pushNav(NavEntry{QStringLiteral("search"), {}, {}});
                search_view_->searchFor(query);
            });

    connect(search_view_, &SearchView::albumOpened, this, [this](const QVariantMap& albumData) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        pushNav(NavEntry{QStringLiteral("album"), {}, albumData});
    });

    connect(search_view_, &SearchView::artistOpened, this, [this](const QVariantMap& artistData) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        pushNav(NavEntry{QStringLiteral("artist"), {}, artistData});
    });

    setupShortcuts();
    setupSystemTray();
    updateNavButtons();
}

void MainWindow::setupShortcuts() {
    auto addShortcut = [this](const QString& seq, auto&& fn) {
        auto* sc = new QShortcut(QKeySequence(seq), this);
        sc->setContext(Qt::ApplicationShortcut);
        connect(sc, &QShortcut::activated, this, std::forward<decltype(fn)>(fn));
    };

    addShortcut(QStringLiteral("Space"), [this]() {
        if (isTextInputActive()) return;
        if (player_) player_->togglePlayPause();
    });
    addShortcut(QStringLiteral("Ctrl+K"), [this]() {
        sidebar_->setNavigationState(QStringLiteral("search"), sidebar_->activePlaylistId());
        view_stack_->setCurrentWidget(search_view_);
        pushNav(NavEntry{QStringLiteral("search"), {}, {}});
        search_view_->focusSearch();
    });
    addShortcut(QStringLiteral("Ctrl+F"), [this]() {
        if (view_stack_->currentWidget() == track_table_view_) {
            track_table_view_->openFilter();
        }
    });
    addShortcut(QStringLiteral("Left"), [this]() {
        if (isTextInputActive()) return;
        if (player_) player_->seekMs(std::max(0, player_->positionMs() - 5000));
    });
    addShortcut(QStringLiteral("Right"), [this]() {
        if (isTextInputActive()) return;
        if (player_) player_->seekMs(player_->positionMs() + 5000);
    });
    addShortcut(QStringLiteral("Ctrl+Right"), [this]() {
        if (player_) player_->nextTrack();
    });
    addShortcut(QStringLiteral("Ctrl+Left"), [this]() {
        if (player_) player_->previousTrack();
    });
    addShortcut(QStringLiteral("Alt+Left"), [this]() { goBack(); });
    addShortcut(QStringLiteral("Alt+Right"), [this]() { goForward(); });
    addShortcut(QStringLiteral("M"), [this]() {
        if (isTextInputActive()) return;
        if (player_) player_->setMuted(!player_->muted());
    });
    addShortcut(QStringLiteral("L"), [this]() {
        if (isTextInputActive()) return;
        toggleLyricsView();
    });
    addShortcut(QStringLiteral("Ctrl+L"), [this]() { toggleLyricsView(); });
    addShortcut(QStringLiteral("F5"), [this]() {
        if (library_) library_->refreshActiveView();
    });
    addShortcut(QStringLiteral("Ctrl+Q"), [this]() {
        quitting_ = true;
        saveUiState();
        QApplication::quit();
    });
}

void MainWindow::setupSystemTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;

    tray_icon_ = new QSystemTrayIcon(
        icons::makeIcon(icons::Glyph::BrandLogo, QSize(32, 32), theme::kAccent), this);
    tray_icon_->setToolTip(QStringLiteral("Sppoti"));

    auto* menu = new QMenu(this);
    auto* showHideAct = menu->addAction(QStringLiteral("Show / Hide"));
    connect(showHideAct, &QAction::triggered, this, [this]() {
        if (isVisible() && !isMinimized()) {
            hide();
        } else {
            raiseAndActivate();
        }
    });

    menu->addSeparator();
    tray_play_action_ = menu->addAction(QStringLiteral("Play / Pause"));
    connect(tray_play_action_, &QAction::triggered, this, [this]() {
        if (player_) player_->togglePlayPause();
    });
    auto* nextAct = menu->addAction(QStringLiteral("Next Track"));
    connect(nextAct, &QAction::triggered, this, [this]() {
        if (player_) player_->nextTrack();
    });
    auto* prevAct = menu->addAction(QStringLiteral("Previous Track"));
    connect(prevAct, &QAction::triggered, this, [this]() {
        if (player_) player_->previousTrack();
    });

    menu->addSeparator();
    auto* quitAct = menu->addAction(QStringLiteral("Quit"));
    connect(quitAct, &QAction::triggered, this, [this]() {
        quitting_ = true;
        saveUiState();
        QApplication::quit();
    });

    tray_icon_->setContextMenu(menu);
    connect(tray_icon_, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
                    if (isVisible() && !isMinimized()) {
                        hide();
                    } else {
                        raiseAndActivate();
                    }
                }
            });

    if (player_) {
        auto syncPlayLabel = [this]() {
            if (!tray_play_action_) return;
            tray_play_action_->setText(player_->playing() ? QStringLiteral("Pause")
                                                          : QStringLiteral("Play"));
        };
        connect(player_, &PlayerBridge::playingChanged, this, syncPlayLabel);
        syncPlayLabel();
    }

    tray_icon_->show();
}

void MainWindow::raiseAndActivate() {
    if (isMinimized()) showNormal();
    show();
    raise();
    activateWindow();
}

void MainWindow::saveUiState() {
    QSettings settings(QStringLiteral("sppoti"), QStringLiteral("Sppoti"));
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    if (queue_drawer_) {
        settings.setValue(QStringLiteral("ui/queueOpen"), queue_drawer_->isOpen());
    }
}

void MainWindow::restoreUiState() {
    QSettings settings(QStringLiteral("sppoti"), QStringLiteral("Sppoti"));
    const QByteArray geom = settings.value(QStringLiteral("window/geometry")).toByteArray();
    if (!geom.isEmpty()) {
        restoreGeometry(geom);
    }
    if (queue_drawer_ && settings.contains(QStringLiteral("ui/queueOpen"))) {
        const bool open = settings.value(QStringLiteral("ui/queueOpen"), true).toBool();
        if (!open) {
            queue_drawer_->setOpen(false);
            queue_drawer_->setMaximumWidth(0);
            queue_drawer_->hide();
        }
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    saveUiState();
    quitting_ = true;
    if (tray_icon_) {
        tray_icon_->hide();
        tray_icon_->deleteLater();
        tray_icon_ = nullptr;
    }
    event->accept();
    QCoreApplication::exit(0);
}

bool MainWindow::isTextInputActive() const {
    return qobject_cast<QLineEdit*>(QApplication::focusWidget()) != nullptr;
}

void MainWindow::pushNav(const NavEntry& entry) {
    if (nav_history_[nav_index_] == entry) return;
    nav_history_.resize(nav_index_ + 1);
    nav_history_.push_back(entry);
    nav_index_ = nav_history_.size() - 1;
    updateNavButtons();
}

void MainWindow::applyNav(const NavEntry& entry) {
    if (entry.type == QStringLiteral("home")) {
        sidebar_->setNavigationState(QStringLiteral("home"), QString{});
        view_stack_->setCurrentWidget(home_view_);
    } else if (entry.type == QStringLiteral("liked")) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        if (library_) library_->openHome();
    } else if (entry.type == QStringLiteral("search")) {
        sidebar_->setNavigationState(QStringLiteral("search"), sidebar_->activePlaylistId());
        view_stack_->setCurrentWidget(search_view_);
    } else if (entry.type == QStringLiteral("playlist")) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), entry.id);
        track_table_view_->setActivePlaylistId(entry.id);
        view_stack_->setCurrentWidget(track_table_view_);
        if (library_) library_->selectPlaylist(entry.id);
    } else if (entry.type == QStringLiteral("album")) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        if (library_) library_->openAlbum(entry.data);
    } else if (entry.type == QStringLiteral("artist")) {
        sidebar_->setNavigationState(QStringLiteral("tracks"), QString{});
        track_table_view_->setActivePlaylistId(QString{});
        view_stack_->setCurrentWidget(track_table_view_);
        if (library_) library_->openArtist(entry.data);
    }
    updateNavButtons();
}

void MainWindow::goBack() {
    if (nav_index_ == 0) return;
    --nav_index_;
    applyNav(nav_history_[nav_index_]);
}

void MainWindow::goForward() {
    if (nav_index_ + 1 >= nav_history_.size()) return;
    ++nav_index_;
    applyNav(nav_history_[nav_index_]);
}

void MainWindow::toggleLyricsView() {
    if (view_stack_->currentWidget() == lyrics_view_) {
        view_stack_->setCurrentWidget(pre_lyrics_view_ ? pre_lyrics_view_ : track_table_view_);
    } else {
        pre_lyrics_view_ = view_stack_->currentWidget();
        view_stack_->setCurrentWidget(lyrics_view_);
    }
}

void MainWindow::updateNavButtons() {
    const bool canBack = nav_index_ > 0;
    const bool canFwd = (nav_index_ + 1) < nav_history_.size();
    back_btn_->setEnabled(canBack);
    back_btn_->setCursor(canBack ? Qt::PointingHandCursor : Qt::ArrowCursor);
    forward_btn_->setEnabled(canFwd);
    forward_btn_->setCursor(canFwd ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    error_banner_->setGeometry(0, 0, width(), error_banner_->height());
    login_overlay_->setGeometry(rect());
    if (login_overlay_->isVisible()) login_overlay_->raise();
    if (error_banner_->isVisible()) error_banner_->raise();
}

}  // namespace sppoti::app
