#include "app/ui/home_view.hpp"

#include <QHBoxLayout>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include "app/models/track_list_model.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/theme.hpp"
#include "app/ui/track_item_delegate.hpp"

namespace sppoti::app {

namespace {

QListWidget* makeCardList(bool horizontal, int iconPx, int gridW, int gridH, QWidget* parent) {
    auto* list = new QListWidget(parent);
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFrameShape(QFrame::NoFrame);
    list->setCursor(Qt::PointingHandCursor);
    list->setUniformItemSizes(true);
    list->setIconSize(QSize(iconPx, iconPx));
    list->setGridSize(QSize(gridW, gridH));
    list->setFlow(QListView::LeftToRight);

    if (horizontal) {
        list->setWrapping(false);
        list->setResizeMode(QListView::Fixed);
        list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setFixedHeight(gridH + 8);
    } else {
        list->setWrapping(true);
        list->setResizeMode(QListView::Adjust);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    }

    list->setStyleSheet(QStringLiteral(R"(
        QListWidget { background: transparent; border: none; outline: none; }
        QListWidget::item {
            background: #181818;
            color: #FFFFFF;
            border-radius: 8px;
            padding: 8px;
            font-size: 12px;
        }
        QListWidget::item:hover { background: #282828; }
    )"));
    return list;
}

}  // namespace

HomeView::HomeView(LibraryBridge* library, PlayerBridge* player, ArtImageLoader* art_loader,
                   QWidget* parent)
    : QWidget(parent), library_(library), player_(player), art_loader_(art_loader) {
    setObjectName(QStringLiteral("homeView"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 8, 0, 0);
    root->setSpacing(10);

    // Top tab strip + Liked Songs shortcut
    auto* tabRow = new QHBoxLayout();
    tabRow->setContentsMargins(16, 0, 16, 0);
    tabRow->setSpacing(8);

    auto makePill = [this](const QString& txt) {
        auto* b = new QPushButton(txt, this);
        b->setFixedHeight(30);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    tab_home_btn_ = makePill(QStringLiteral("Jump Back In"));
    tab_albums_btn_ = makePill(QStringLiteral("Saved Albums"));
    tab_artists_btn_ = makePill(QStringLiteral("Followed Artists"));

    auto* likedBtn = makePill(QStringLiteral("♥  Liked Songs"));
    likedBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: #1DB954; color: #000000; border: none; border-radius: 15px; "
        "padding: 0 14px; font-size: 12px; font-weight: 700; }"
        "QPushButton:hover { background: #1ED760; }"));
    connect(likedBtn, &QPushButton::clicked, this, [this]() {
        if (library_) library_->openHome();
        emit likedSongsRequested();
    });

    tabRow->addWidget(tab_home_btn_);
    tabRow->addWidget(tab_albums_btn_);
    tabRow->addWidget(tab_artists_btn_);
    tabRow->addStretch();
    tabRow->addWidget(likedBtn);
    root->addLayout(tabRow);

    tab_stack_ = new QStackedWidget(this);

    // --- Tab 0: Jump Back In ---
    auto* homeScroll = new QScrollArea(tab_stack_);
    homeScroll->setWidgetResizable(true);
    homeScroll->setFrameShape(QFrame::NoFrame);
    homeScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    homeScroll->setStyleSheet(
        QStringLiteral("QScrollArea { background: transparent; border: none; }"));

    auto* homeContent = new QWidget(homeScroll);
    homeContent->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* homeLayout = new QVBoxLayout(homeContent);
    homeLayout->setContentsMargins(0, 4, 0, 24);
    homeLayout->setSpacing(18);

    auto* plTitle = new QLabel(QStringLiteral("Your Playlists"), homeContent);
    plTitle->setContentsMargins(16, 0, 0, 0);
    plTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    homeLayout->addWidget(plTitle);

    playlists_shelf_ = makeCardList(true, 114, 144, 166, homeContent);
    playlists_shelf_->setContentsMargins(12, 0, 12, 0);
    connect(playlists_shelf_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString pid = item->data(Qt::UserRole).toString();
        if (!pid.isEmpty()) {
            if (library_) library_->selectPlaylist(pid);
            emit playlistOpened(pid);
        }
    });
    homeLayout->addWidget(playlists_shelf_);

    recent_section_ = new QWidget(homeContent);
    auto* recLayout = new QVBoxLayout(recent_section_);
    recLayout->setContentsMargins(0, 0, 0, 0);
    recLayout->setSpacing(6);

    auto* recTitle = new QLabel(QStringLiteral("Recently Played"), recent_section_);
    recTitle->setContentsMargins(16, 0, 0, 0);
    recTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    recLayout->addWidget(recTitle);

    recent_empty_ =
        new QLabel(QStringLiteral("Tracks you play will appear here."), recent_section_);
    recent_empty_->setContentsMargins(16, 4, 16, 8);
    recent_empty_->setStyleSheet(QStringLiteral("font-size: 12px; color: #727272;"));
    recLayout->addWidget(recent_empty_);

    recent_list_ = new QListView(recent_section_);
    recent_list_->setFrameShape(QFrame::NoFrame);
    recent_list_->setUniformItemSizes(true);
    recent_list_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    recent_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    recent_list_->setSelectionMode(QAbstractItemView::NoSelection);
    recent_list_->setMouseTracking(true);
    recent_list_->setCursor(Qt::PointingHandCursor);
    recent_list_->setStyleSheet(
        QStringLiteral("QListView { background: transparent; border: none; outline: none; }"));

    auto* recDelegate =
        new TrackItemDelegate(art_loader_, TrackItemDelegate::Mode::SearchCompact, recent_list_);
    recent_list_->setItemDelegate(recDelegate);
    connect(recDelegate, &TrackItemDelegate::enqueueRequested, this, [this](const QString& uri) {
        if (library_) library_->enqueueTrackByUri(uri);
    });
    connect(recDelegate, &TrackItemDelegate::toggleLikeRequested, this, [this](const QString& id) {
        if (library_) library_->toggleLikeTrack(id);
    });
    connect(recent_list_, &QListView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (!player_ || !idx.isValid()) return;
        const QString uri = idx.data(TrackListModel::UriRole).toString();
        if (!uri.isEmpty()) player_->playTrack(uri);
    });
    recLayout->addWidget(recent_list_);
    homeLayout->addWidget(recent_section_);
    homeLayout->addStretch();

    homeScroll->setWidget(homeContent);
    tab_stack_->addWidget(homeScroll);

    // --- Tab 1: Saved Albums ---
    auto* albumsPage = new QWidget(tab_stack_);
    auto* albumsLayout = new QVBoxLayout(albumsPage);
    albumsLayout->setContentsMargins(16, 4, 8, 8);
    albumsLayout->setSpacing(8);

    auto* albHdr = new QHBoxLayout();
    auto* albLbl = new QLabel(QStringLiteral("Saved Albums"), albumsPage);
    albLbl->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    auto* albRefresh = new QPushButton(QStringLiteral("Refresh"), albumsPage);
    albRefresh->setFixedHeight(26);
    albRefresh->setCursor(Qt::PointingHandCursor);
    albRefresh->setStyleSheet(QStringLiteral(
        "QPushButton { background: #242424; color: #FFFFFF; border: none; border-radius: 13px; "
        "padding: 0 12px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { background: #282828; }"));
    connect(albRefresh, &QPushButton::clicked, this, [this]() {
        if (library_) library_->loadSavedAlbums();
    });
    albHdr->addWidget(albLbl);
    albHdr->addStretch();
    albHdr->addWidget(albRefresh);
    albumsLayout->addLayout(albHdr);

    saved_albums_grid_ = makeCardList(false, 120, 152, 184, albumsPage);
    connect(saved_albums_grid_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QVariantMap data = item->data(Qt::UserRole).toMap();
        if (library_) library_->openAlbum(data);
        emit albumOpened(data);
    });
    albumsLayout->addWidget(saved_albums_grid_, 1);
    tab_stack_->addWidget(albumsPage);

    // --- Tab 2: Followed Artists ---
    auto* artistsPage = new QWidget(tab_stack_);
    auto* artistsLayout = new QVBoxLayout(artistsPage);
    artistsLayout->setContentsMargins(16, 4, 8, 8);
    artistsLayout->setSpacing(8);

    auto* artHdr = new QHBoxLayout();
    auto* artLbl = new QLabel(QStringLiteral("Followed Artists"), artistsPage);
    artLbl->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    auto* artRefresh = new QPushButton(QStringLiteral("Refresh"), artistsPage);
    artRefresh->setFixedHeight(26);
    artRefresh->setCursor(Qt::PointingHandCursor);
    artRefresh->setStyleSheet(QStringLiteral(
        "QPushButton { background: #242424; color: #FFFFFF; border: none; border-radius: 13px; "
        "padding: 0 12px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { background: #282828; }"));
    connect(artRefresh, &QPushButton::clicked, this, [this]() {
        if (library_) library_->loadFollowedArtists();
    });
    artHdr->addWidget(artLbl);
    artHdr->addStretch();
    artHdr->addWidget(artRefresh);
    artistsLayout->addLayout(artHdr);

    followed_artists_grid_ = makeCardList(false, 96, 136, 152, artistsPage);
    connect(followed_artists_grid_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QVariantMap data = item->data(Qt::UserRole).toMap();
        if (library_) library_->openArtist(data);
        emit artistOpened(data);
    });
    artistsLayout->addWidget(followed_artists_grid_, 1);
    tab_stack_->addWidget(artistsPage);

    root->addWidget(tab_stack_, 1);

    connect(tab_home_btn_, &QPushButton::clicked, this, [this]() { showTab(0); });
    connect(tab_albums_btn_, &QPushButton::clicked, this, [this]() {
        showTab(1);
        if (library_ && library_->savedAlbums().isEmpty()) library_->loadSavedAlbums();
    });
    connect(tab_artists_btn_, &QPushButton::clicked, this, [this]() {
        showTab(2);
        if (library_ && library_->followedArtists().isEmpty()) library_->loadFollowedArtists();
    });

    if (library_) {
        auto* recModel = qobject_cast<QAbstractItemModel*>(library_->recentTracksModel());
        recent_list_->setModel(recModel);
        if (recModel) {
            connect(recModel, &QAbstractItemModel::modelReset, this,
                    &HomeView::updateRecentSection);
            connect(recModel, &QAbstractItemModel::rowsInserted, this,
                    &HomeView::updateRecentSection);
        }
        connect(library_, &LibraryBridge::playlistsChanged, this, &HomeView::rebuildPlaylistsShelf);
        connect(library_, &LibraryBridge::savedLibraryChanged, this,
                &HomeView::rebuildSavedLibrary);
    }

    if (art_loader_) {
        connect(art_loader_, &ArtImageLoader::imageLoaded, this,
                [this](const QString& url, const QSize&, const QPixmap& pm) {
                    if (!isVisible()) return;
                    const int cur = tab_stack_->currentIndex();
                    if (cur == 0) {
                        recent_list_->viewport()->update();
                        for (int i = 0; i < playlists_shelf_->count(); ++i) {
                            auto* it = playlists_shelf_->item(i);
                            if (it->data(Qt::UserRole + 1).toString() == url) {
                                it->setIcon(QIcon(icons::roundedPixmap(pm, QSize(114, 114), 6,
                                                                       theme::kSurfaceElevated)));
                            }
                        }
                    } else if (cur == 1) {
                        for (int i = 0; i < saved_albums_grid_->count(); ++i) {
                            auto* it = saved_albums_grid_->item(i);
                            if (it->data(Qt::UserRole + 1).toString() == url) {
                                it->setIcon(QIcon(icons::roundedPixmap(pm, QSize(120, 120), 6,
                                                                       theme::kSurfaceElevated)));
                            }
                        }
                    } else if (cur == 2) {
                        for (int i = 0; i < followed_artists_grid_->count(); ++i) {
                            auto* it = followed_artists_grid_->item(i);
                            if (it->data(Qt::UserRole + 1).toString() == url) {
                                it->setIcon(QIcon(icons::roundedPixmap(pm, QSize(96, 96), 48,
                                                                       theme::kSurfaceElevated)));
                            }
                        }
                    }
                });
    }

    rebuildPlaylistsShelf();
    updateRecentSection();
    updateTabStyles();
}

void HomeView::showTab(int index) {
    if (index < 0 || index >= tab_stack_->count()) return;
    tab_stack_->setCurrentIndex(index);
    updateTabStyles();
    if (index == 1 || index == 2) {
        rebuildSavedLibrary();
    }
}

void HomeView::updateTabStyles() {
    const int cur = tab_stack_->currentIndex();
    auto styleFor = [](bool active) {
        return QStringLiteral(
                   "QPushButton { background: %1; color: %2; border: none; border-radius: 15px; "
                   "padding: 0 14px; font-size: 12px; font-weight: 600; }"
                   "QPushButton:hover { background: %3; }")
            .arg(active ? QStringLiteral("#FFFFFF") : QStringLiteral("#242424"),
                 active ? QStringLiteral("#121212") : QStringLiteral("#FFFFFF"),
                 active ? QStringLiteral("#E6E6E6") : QStringLiteral("#282828"));
    };
    tab_home_btn_->setStyleSheet(styleFor(cur == 0));
    tab_albums_btn_->setStyleSheet(styleFor(cur == 1));
    tab_artists_btn_->setStyleSheet(styleFor(cur == 2));
}

void HomeView::rebuildPlaylistsShelf() {
    playlists_shelf_->clear();
    if (!library_) return;

    QStringList pending_urls;
    const QVariantList pls = library_->playlists();
    const int limit = std::min<int>(pls.size(), 20);
    for (int i = 0; i < limit; ++i) {
        const QVariantMap map = pls[i].toMap();
        const QString id = map.value(QStringLiteral("id")).toString();
        const QString name = map.value(QStringLiteral("name")).toString();
        const QString artUrl = map.value(QStringLiteral("artUrl")).toString();
        QPixmap pm = (art_loader_ && !artUrl.isEmpty())
                         ? art_loader_->cachedPixmap(artUrl, QSize(114, 114))
                         : QPixmap{};
        if (pm.isNull() && !artUrl.isEmpty()) {
            pending_urls.append(artUrl);
        }
        auto* item = new QListWidgetItem(
            QIcon(icons::roundedPixmap(pm, QSize(114, 114), 6, theme::kSurfaceElevated)), name,
            playlists_shelf_);
        item->setData(Qt::UserRole, id);
        item->setData(Qt::UserRole + 1, artUrl);
        item->setSizeHint(QSize(134, 162));
    }

    if (!pending_urls.isEmpty() && art_loader_) {
        QTimer::singleShot(50, this, [this, urls = std::move(pending_urls)]() {
            if (!art_loader_) return;
            for (const QString& url : urls) {
                art_loader_->requestImage(url, QSize(114, 114));
            }
        });
    }
}

void HomeView::rebuildSavedLibrary() {
    saved_albums_grid_->clear();
    followed_artists_grid_->clear();
    if (!library_) return;

    for (const auto& entry : library_->savedAlbums()) {
        const QVariantMap map = entry.toMap();
        const QString name = map.value(QStringLiteral("name")).toString();
        const QString artist = map.value(QStringLiteral("artist")).toString();
        const QString artUrl = map.value(QStringLiteral("artUrl")).toString();
        const QString label = artist.isEmpty() ? name : QStringLiteral("%1\n%2").arg(name, artist);
        QPixmap pm = (art_loader_ && !artUrl.isEmpty())
                         ? art_loader_->cachedPixmap(artUrl, QSize(120, 120))
                         : QPixmap{};
        if (pm.isNull() && art_loader_ && !artUrl.isEmpty()) {
            art_loader_->requestImage(artUrl, QSize(120, 120));
        }
        auto* item = new QListWidgetItem(
            QIcon(icons::roundedPixmap(pm, QSize(120, 120), 6, theme::kSurfaceElevated)), label,
            saved_albums_grid_);
        item->setData(Qt::UserRole, map);
        item->setData(Qt::UserRole + 1, artUrl);
        item->setSizeHint(QSize(140, 174));
    }

    for (const auto& entry : library_->followedArtists()) {
        const QVariantMap map = entry.toMap();
        const QString name = map.value(QStringLiteral("name")).toString();
        const QString imgUrl = map.value(QStringLiteral("imageUrl")).toString();
        QPixmap pm = (art_loader_ && !imgUrl.isEmpty())
                         ? art_loader_->cachedPixmap(imgUrl, QSize(96, 96))
                         : QPixmap{};
        if (pm.isNull() && art_loader_ && !imgUrl.isEmpty()) {
            art_loader_->requestImage(imgUrl, QSize(96, 96));
        }
        auto* item = new QListWidgetItem(
            QIcon(icons::roundedPixmap(pm, QSize(96, 96), 48, theme::kSurfaceElevated)), name,
            followed_artists_grid_);
        item->setData(Qt::UserRole, map);
        item->setData(Qt::UserRole + 1, imgUrl);
        item->setTextAlignment(Qt::AlignHCenter);
        item->setSizeHint(QSize(128, 148));
    }
}

void HomeView::updateRecentSection() {
    const int rows = recent_list_->model() ? recent_list_->model()->rowCount() : 0;
    recent_empty_->setVisible(rows == 0);
    recent_list_->setVisible(rows > 0);
    recent_list_->setFixedHeight(rows * 48);
}

}  // namespace sppoti::app
