#include "app/ui/track_table_view.hpp"

#include <QApplication>
#include <QClipboard>
#include <QEasingCurve>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QVBoxLayout>

#include "app/models/track_list_model.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/theme.hpp"
#include "app/ui/track_item_delegate.hpp"

namespace sppoti::app {

LoadingBar::LoadingBar(QWidget* parent) : QWidget(parent) {
    setFixedHeight(2);
    hide();

    anim_ = new QVariantAnimation(this);
    anim_->setStartValue(0.0);
    anim_->setEndValue(1.0);
    anim_->setDuration(1100);
    anim_->setEasingCurve(QEasingCurve::InOutQuad);
    anim_->setLoopCount(-1);
    connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        progress_ = v.toReal();
        update();
    });
}

void LoadingBar::setRunning(bool running) {
    setVisible(running);
    if (running) {
        if (anim_->state() != QAbstractAnimation::Running) anim_->start();
    } else {
        anim_->stop();
    }
}

void LoadingBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kSurfaceElevated);

    const qreal barW = width() * 0.35;
    const qreal x = -barW + progress_ * (width() + barW);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kAccent);
    p.drawRoundedRect(QRectF(x, 0, barW, height()), 1.0, 1.0);
}

namespace {

class TrackFilterProxyModel : public QSortFilterProxyModel {
public:
    explicit TrackFilterProxyModel(QObject* parent = nullptr) : QSortFilterProxyModel(parent) {}

    void setQuery(const QString& q) {
        if (query_ == q) return;
        query_ = q;
        invalidateFilter();
    }

protected:
    bool filterAcceptsRow(int source_row, const QModelIndex& source_parent) const override {
        if (query_.isEmpty()) return true;
        const QModelIndex idx = sourceModel()->index(source_row, 0, source_parent);
        return idx.data(TrackListModel::TitleRole)
                   .toString()
                   .contains(query_, Qt::CaseInsensitive) ||
               idx.data(TrackListModel::ArtistRole)
                   .toString()
                   .contains(query_, Qt::CaseInsensitive) ||
               idx.data(TrackListModel::AlbumRole).toString().contains(query_, Qt::CaseInsensitive);
    }

private:
    QString query_{};
};

QListWidget* makeAlbumCardList(bool horizontalShelf, QWidget* parent) {
    auto* list = new QListWidget(parent);
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFrameShape(QFrame::NoFrame);
    list->setCursor(Qt::PointingHandCursor);
    list->setUniformItemSizes(true);

    if (horizontalShelf) {
        list->setFlow(QListView::LeftToRight);
        list->setWrapping(false);
        list->setResizeMode(QListView::Fixed);
        list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setIconSize(QSize(114, 114));
        list->setGridSize(QSize(144, 166));
        list->setFixedHeight(174);
    } else {
        list->setFlow(QListView::LeftToRight);
        list->setWrapping(true);
        list->setResizeMode(QListView::Adjust);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setIconSize(QSize(120, 120));
        list->setGridSize(QSize(152, 184));
    }

    list->setStyleSheet(QStringLiteral(R"(
        QListWidget {
            background: transparent;
            border: none;
            outline: none;
        }
        QListWidget::item {
            background: #181818;
            color: #FFFFFF;
            border-radius: 8px;
            padding: 8px;
            font-size: 12px;
        }
        QListWidget::item:hover {
            background: #282828;
        }
    )"));
    return list;
}

}  // namespace

TrackTableView::TrackTableView(LibraryBridge* library, PlayerBridge* player,
                               ArtImageLoader* art_loader, QWidget* parent)
    : QWidget(parent), library_(library), player_(player), art_loader_(art_loader) {
    setObjectName(QStringLiteral("trackTableView"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Detail banner
    detail_banner_ = new QWidget(this);
    detail_banner_->setFixedHeight(108);
    auto* bannerOuter = new QVBoxLayout(detail_banner_);
    bannerOuter->setContentsMargins(0, 0, 0, 0);
    bannerOuter->setSpacing(0);

    auto* bannerRow = new QHBoxLayout();
    bannerRow->setContentsMargins(16, 14, 16, 14);
    bannerRow->setSpacing(16);

    banner_art_ = new QLabel(detail_banner_);
    banner_art_->setFixedSize(76, 76);
    banner_art_->hide();
    bannerRow->addWidget(banner_art_);

    auto* bannerTextCol = new QVBoxLayout();
    bannerTextCol->setSpacing(4);
    bannerTextCol->addStretch();

    banner_kind_ = new QLabel(detail_banner_);
    banner_kind_->setStyleSheet(QStringLiteral(
        "font-size: 10px; font-weight: 700; color: #B3B3B3; background: transparent;"));
    bannerTextCol->addWidget(banner_kind_);

    banner_title_ = new QLabel(detail_banner_);
    banner_title_->setStyleSheet(QStringLiteral(
        "font-size: 22px; font-weight: 700; color: #FFFFFF; background: transparent;"));
    banner_title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    bannerTextCol->addWidget(banner_title_);

    banner_subtitle_ = new QLabel(detail_banner_);
    banner_subtitle_->setStyleSheet(
        QStringLiteral("font-size: 12px; color: #B3B3B3; background: transparent;"));
    banner_subtitle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    bannerTextCol->addWidget(banner_subtitle_);
    bannerTextCol->addStretch();

    bannerRow->addLayout(bannerTextCol, 1);

    banner_play_btn_ = new QPushButton(QStringLiteral(" Play"), detail_banner_);
    banner_play_btn_->setFixedSize(84, 34);
    banner_play_btn_->setCursor(Qt::PointingHandCursor);
    banner_play_btn_->setIcon(icons::makeIcon(icons::Glyph::Play, QSize(12, 12), QColor(0, 0, 0)));
    banner_play_btn_->setIconSize(QSize(12, 12));
    banner_play_btn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: #1DB954; color: #000000; border: none; border-radius: 17px; "
        "font-size: 13px; font-weight: 700; }"
        "QPushButton:hover { background: #1ED760; }"));
    connect(banner_play_btn_, &QPushButton::clicked, this, [this]() {
        if (library_) library_->playActiveView();
    });
    bannerRow->addWidget(banner_play_btn_, 0, Qt::AlignVCenter);

    banner_refresh_btn_ = new QPushButton(QStringLiteral("↻ Refresh"), detail_banner_);
    banner_refresh_btn_->setFixedHeight(30);
    banner_refresh_btn_->setCursor(Qt::PointingHandCursor);
    banner_refresh_btn_->setToolTip(QStringLiteral("Refresh from Spotify"));
    banner_refresh_btn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: #242424; color: #FFFFFF; border: none; border-radius: 15px; "
        "padding: 0 12px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { background: #2F2F2F; }"));
    connect(banner_refresh_btn_, &QPushButton::clicked, this, [this]() {
        if (library_) library_->refreshActiveView();
    });
    banner_refresh_btn_->hide();
    bannerRow->addWidget(banner_refresh_btn_, 0, Qt::AlignVCenter);

    bannerOuter->addLayout(bannerRow, 1);
    loading_bar_ = new LoadingBar(detail_banner_);
    bannerOuter->addWidget(loading_bar_);
    root->addWidget(detail_banner_);

    // Artist albums compact shelf
    albums_shelf_ = new QWidget(this);
    auto* shelfLayout = new QVBoxLayout(albums_shelf_);
    shelfLayout->setContentsMargins(16, 4, 16, 8);
    shelfLayout->setSpacing(8);

    auto* shelfHeader = new QHBoxLayout();
    albums_shelf_title_ = new QLabel(QStringLiteral("Albums"), albums_shelf_);
    albums_shelf_title_->setStyleSheet(QStringLiteral(
        "font-size: 15px; font-weight: 700; color: #FFFFFF; background: transparent;"));
    shelfHeader->addWidget(albums_shelf_title_);
    shelfHeader->addStretch();

    auto* allAlbumsBtn = new QPushButton(QStringLiteral("All Albums"), albums_shelf_);
    allAlbumsBtn->setFixedHeight(24);
    allAlbumsBtn->setCursor(Qt::PointingHandCursor);
    allAlbumsBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: #242424; color: #FFFFFF; border: none; border-radius: 12px; "
        "padding: 0 12px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { background: #282828; }"));
    connect(allAlbumsBtn, &QPushButton::clicked, this, [this]() {
        setShowAllAlbums(true);
        if (library_ && library_->activeAlbumsHasMore()) {
            library_->loadAllArtistAlbums();
        }
    });
    shelfHeader->addWidget(allAlbumsBtn);
    shelfLayout->addLayout(shelfHeader);

    albums_shelf_list_ = makeAlbumCardList(true, albums_shelf_);
    shelfLayout->addWidget(albums_shelf_list_);
    albums_shelf_->hide();
    root->addWidget(albums_shelf_);

    // Full-page All Albums grid
    all_albums_page_ = new QWidget(this);
    auto* allPageLayout = new QVBoxLayout(all_albums_page_);
    allPageLayout->setContentsMargins(16, 4, 8, 8);
    allPageLayout->setSpacing(8);

    auto* allBar = new QHBoxLayout();
    auto* backArtistBtn = new QPushButton(QStringLiteral("← Back to Artist"), all_albums_page_);
    backArtistBtn->setFixedHeight(26);
    backArtistBtn->setCursor(Qt::PointingHandCursor);
    backArtistBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: #242424; color: #FFFFFF; border: none; border-radius: 13px; "
        "padding: 0 12px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { background: #282828; }"));
    connect(backArtistBtn, &QPushButton::clicked, this, [this]() { setShowAllAlbums(false); });
    allBar->addWidget(backArtistBtn);

    auto makeFilterBtn = [&](const QString& label, int mode) {
        auto* btn = new QPushButton(label, all_albums_page_);
        btn->setFixedHeight(24);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, mode]() { setAlbumFilter(mode); });
        allBar->addWidget(btn);
        return btn;
    };
    filter_all_btn_ = makeFilterBtn(QStringLiteral("All"), 0);
    filter_albums_btn_ = makeFilterBtn(QStringLiteral("Albums"), 1);
    filter_singles_btn_ = makeFilterBtn(QStringLiteral("Singles"), 2);
    setAlbumFilter(0);

    allBar->addStretch();

    all_albums_count_ = new QLabel(all_albums_page_);
    all_albums_count_->setStyleSheet(QStringLiteral(
        "font-size: 12px; color: #B3B3B3; background: transparent; padding-right: 8px;"));
    allBar->addWidget(all_albums_count_);

    load_more_albums_btn_ = new QPushButton(QStringLiteral("Load More"), all_albums_page_);
    load_more_albums_btn_->setFixedHeight(26);
    load_more_albums_btn_->setCursor(Qt::PointingHandCursor);
    load_more_albums_btn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: #242424; color: #FFFFFF; border: none; border-radius: 13px; "
        "padding: 0 12px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { background: #2F2F2F; }"));
    connect(load_more_albums_btn_, &QPushButton::clicked, this, [this]() {
        if (library_) library_->loadAllArtistAlbums();
    });
    load_more_albums_btn_->hide();
    allBar->addWidget(load_more_albums_btn_);
    allPageLayout->addLayout(allBar);

    all_albums_grid_ = makeAlbumCardList(false, all_albums_page_);
    allPageLayout->addWidget(all_albums_grid_, 1);
    all_albums_page_->hide();
    root->addWidget(all_albums_page_, 1);

    auto handleAlbumClick = [this](QListWidgetItem* item) {
        if (!item) return;
        const QVariantMap data = item->data(Qt::UserRole).toMap();
        setShowAllAlbums(false);
        if (library_) library_->openAlbum(data);
        emit albumOpened(data);
    };
    connect(albums_shelf_list_, &QListWidget::itemClicked, this, handleAlbumClick);
    connect(all_albums_grid_, &QListWidget::itemClicked, this, handleAlbumClick);

    // Track column header + collapsible Ctrl+F filter bar
    filter_bar_ = new QWidget(this);
    filter_bar_->setFixedHeight(36);
    auto* fltLayout = new QHBoxLayout(filter_bar_);
    fltLayout->setContentsMargins(16, 4, 16, 4);
    fltLayout->setSpacing(8);

    filter_input_ = new QLineEdit(filter_bar_);
    filter_input_->setObjectName(QStringLiteral("trackFilterInput"));
    filter_input_->setPlaceholderText(
        QStringLiteral("Filter tracks by title, artist, or album... (Esc to close)"));
    filter_input_->setStyleSheet(QStringLiteral(
        "QLineEdit { background: #242424; color: #FFFFFF; border: 1px solid #383838; "
        "border-radius: 14px; padding: 3px 12px; font-size: 12px; }"));
    filter_input_->installEventFilter(this);
    fltLayout->addWidget(filter_input_, 1);

    auto* fltClose = new QPushButton(QStringLiteral("✕"), filter_bar_);
    fltClose->setFixedSize(24, 24);
    fltClose->setCursor(Qt::PointingHandCursor);
    fltClose->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: none; color: #B3B3B3; font-size: 13px; }"
        "QPushButton:hover { color: #FFFFFF; }"));
    connect(fltClose, &QPushButton::clicked, this, &TrackTableView::clearFilter);
    fltLayout->addWidget(fltClose);
    filter_bar_->hide();
    root->addWidget(filter_bar_);

    track_header_ = new QWidget(this);
    track_header_->setFixedHeight(32);
    auto* hdrLayout = new QHBoxLayout(track_header_);
    hdrLayout->setContentsMargins(16, 0, 16, 0);
    hdrLayout->setSpacing(12);

    auto makeHdr = [this](const QString& txt,
                          Qt::Alignment align = Qt::AlignLeft | Qt::AlignVCenter) {
        auto* lbl = new QLabel(txt, track_header_);
        lbl->setAlignment(align);
        lbl->setStyleSheet(
            QStringLiteral("font-size: 12px; color: #B3B3B3; background: transparent;"));
        return lbl;
    };

    auto* idxHdr = makeHdr(QStringLiteral("#"));
    idxHdr->setFixedWidth(32);
    hdrLayout->addWidget(idxHdr);
    hdrLayout->addWidget(makeHdr(QStringLiteral("Title")), 45);
    hdrLayout->addWidget(makeHdr(QStringLiteral("Album")), 32);
    auto* durHdr = makeHdr(QStringLiteral("Duration"), Qt::AlignRight | Qt::AlignVCenter);
    durHdr->setFixedWidth(60);
    hdrLayout->addWidget(durHdr);
    root->addWidget(track_header_);

    // Virtualized track list
    track_list_ = new QListView(this);
    track_list_->setObjectName(QStringLiteral("trackListView"));
    track_list_->setFrameShape(QFrame::NoFrame);
    track_list_->setUniformItemSizes(true);
    track_list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    track_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    track_list_->setSelectionMode(QAbstractItemView::NoSelection);
    track_list_->setMouseTracking(true);
    track_list_->setCursor(Qt::PointingHandCursor);
    track_list_->setStyleSheet(
        QStringLiteral("QListView { background: transparent; border: none; outline: none; }"));

    auto* delegate =
        new TrackItemDelegate(art_loader_, TrackItemDelegate::Mode::Table, track_list_);
    track_list_->setItemDelegate(delegate);
    connect(delegate, &TrackItemDelegate::enqueueRequested, this, [this](const QString& uri) {
        if (library_) library_->enqueueTrackByUri(uri);
    });
    connect(delegate, &TrackItemDelegate::toggleLikeRequested, this, [this](const QString& id) {
        if (library_) library_->toggleLikeTrack(id);
    });

    track_list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(track_list_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex idx = track_list_->indexAt(pos);
        if (!idx.isValid()) return;
        const QString id = idx.data(TrackListModel::TrackIdRole).toString();
        const QString uri = idx.data(TrackListModel::UriRole).toString();
        const QString artist = idx.data(TrackListModel::ArtistRole).toString();
        const QString album = idx.data(TrackListModel::AlbumRole).toString();
        const QString albumId = idx.data(TrackListModel::AlbumIdRole).toString();
        const QString artistId = idx.data(TrackListModel::ArtistIdRole).toString();
        const QString artUrl = idx.data(TrackListModel::ArtUrlRole).toString();
        const bool liked = idx.data(TrackListModel::IsLikedRole).toBool();

        QMenu menu(this);
        auto* playAct = menu.addAction(QStringLiteral("Play"));
        auto* queueAct = menu.addAction(QStringLiteral("Add to Queue"));
        auto* likeAct = menu.addAction(liked ? QStringLiteral("Remove from Liked Songs")
                                             : QStringLiteral("Save to Liked Songs"));

        QMenu* addPlMenu = nullptr;
        if (library_ && !library_->playlists().isEmpty() && !uri.isEmpty()) {
            addPlMenu = menu.addMenu(QStringLiteral("Add to Playlist"));
            for (const auto& entry : library_->playlists()) {
                const QVariantMap pm = entry.toMap();
                auto* act = addPlMenu->addAction(pm.value(QStringLiteral("name")).toString());
                act->setData(pm.value(QStringLiteral("id")).toString());
            }
        }
        QAction* removePlAct = nullptr;
        if (library_ && !active_playlist_id_.isEmpty() && !uri.isEmpty()) {
            removePlAct = menu.addAction(QStringLiteral("Remove from this Playlist"));
        }

        menu.addSeparator();
        QAction* goArtistAct = artist.isEmpty()
                                   ? nullptr
                                   : menu.addAction(QStringLiteral("Go to Artist: %1").arg(artist));
        QAction* goAlbumAct = album.isEmpty()
                                  ? nullptr
                                  : menu.addAction(QStringLiteral("Go to Album: %1").arg(album));
        menu.addSeparator();
        auto* copyUrlAct = menu.addAction(QStringLiteral("Copy Spotify Link"));
        auto* copyUriAct = menu.addAction(QStringLiteral("Copy Spotify URI"));

        QAction* chosen = menu.exec(track_list_->viewport()->mapToGlobal(pos));
        if (!chosen) return;
        if (chosen == playAct && player_ && !uri.isEmpty()) {
            player_->playTrack(uri);
        } else if (chosen == queueAct && library_ && !uri.isEmpty()) {
            library_->enqueueTrackByUri(uri);
        } else if (chosen == likeAct && library_ && !id.isEmpty()) {
            library_->toggleLikeTrack(id);
        } else if (removePlAct && chosen == removePlAct && library_) {
            library_->removeTrackFromPlaylist(active_playlist_id_, uri);
        } else if (addPlMenu && chosen->parent() == addPlMenu && library_) {
            library_->addTrackToPlaylist(chosen->data().toString(), uri);
        } else if (goArtistAct && chosen == goArtistAct) {
            if (!artistId.isEmpty() && library_) {
                QVariantMap data{
                    {QStringLiteral("id"), artistId},
                    {QStringLiteral("uri"), QStringLiteral("spotify:artist:%1").arg(artistId)},
                    {QStringLiteral("name"), artist},
                    {QStringLiteral("imageUrl"), QString{}}};
                library_->openArtist(data);
                emit artistOpened(data);
            } else {
                emit searchQueryRequested(artist);
            }
        } else if (goAlbumAct && chosen == goAlbumAct) {
            if (!albumId.isEmpty() && library_) {
                QVariantMap data{
                    {QStringLiteral("id"), albumId},
                    {QStringLiteral("uri"), QStringLiteral("spotify:album:%1").arg(albumId)},
                    {QStringLiteral("name"), album},
                    {QStringLiteral("artist"), artist},
                    {QStringLiteral("artUrl"), artUrl}};
                library_->openAlbum(data);
                emit albumOpened(data);
            } else {
                emit searchQueryRequested(album);
            }
        } else if (chosen == copyUrlAct && !id.isEmpty()) {
            QApplication::clipboard()->setText(
                QStringLiteral("https://open.spotify.com/track/%1").arg(id));
        } else if (chosen == copyUriAct && !uri.isEmpty()) {
            QApplication::clipboard()->setText(uri);
        }
    });

    connect(track_list_, &QListView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (!player_ || !idx.isValid()) return;
        const QString uri = idx.data(TrackListModel::UriRole).toString();
        if (!uri.isEmpty()) player_->playTrack(uri);
    });

    auto* proxy = new TrackFilterProxyModel(this);
    filter_proxy_ = proxy;
    connect(filter_input_, &QLineEdit::textChanged, this,
            [proxy](const QString& text) { proxy->setQuery(text.trimmed()); });

    if (library_) {
        auto* model = qobject_cast<QAbstractItemModel*>(library_->activeTracksModel());
        proxy->setSourceModel(model);
        track_list_->setModel(proxy);
        if (model) {
            connect(model, &QAbstractItemModel::modelReset, this,
                    &TrackTableView::updatePlayButtonVisibility);
            connect(model, &QAbstractItemModel::rowsInserted, this,
                    &TrackTableView::updatePlayButtonVisibility);
            connect(model, &QAbstractItemModel::rowsRemoved, this,
                    &TrackTableView::updatePlayButtonVisibility);
        }
        connect(library_, &LibraryBridge::activeViewChanged, this, &TrackTableView::syncActiveView);
    }

    if (art_loader_) {
        connect(art_loader_, &ArtImageLoader::imageLoaded, this,
                [this](const QString& url, const QSize&, const QPixmap& pm) {
                    track_list_->viewport()->update();
                    if (url == current_banner_art_ && !url.isEmpty()) {
                        const int rad =
                            (library_ && library_->activeKind() == QStringLiteral("artist")) ? 38
                                                                                             : 8;
                        banner_art_->setPixmap(
                            icons::roundedPixmap(pm, QSize(76, 76), rad, theme::kSurfaceElevated));
                    }
                    auto updateListIcons = [&](QListWidget* list, int px) {
                        for (int i = 0; i < list->count(); ++i) {
                            auto* it = list->item(i);
                            if (it->data(Qt::UserRole + 1).toString() == url) {
                                it->setIcon(QIcon(icons::roundedPixmap(pm, QSize(px, px), 6,
                                                                       theme::kSurfaceElevated)));
                            }
                        }
                    };
                    updateListIcons(albums_shelf_list_, 114);
                    updateListIcons(all_albums_grid_, 120);
                });
    }

    root->addWidget(track_list_, 1);

    syncActiveView();
}

void TrackTableView::setShowAllAlbums(bool show) {
    show_all_albums_ = show;
    const bool hasAlbums = library_ && !library_->activeAlbums().isEmpty();
    albums_shelf_->setVisible(hasAlbums && !show_all_albums_);
    all_albums_page_->setVisible(show_all_albums_);
    track_header_->setVisible(!show_all_albums_);
    track_list_->setVisible(!show_all_albums_);
    updatePlayButtonVisibility();
}

void TrackTableView::updatePlayButtonVisibility() {
    const int count = track_list_->model() ? track_list_->model()->rowCount() : 0;
    banner_play_btn_->setVisible(count > 0 && !show_all_albums_);
}

void TrackTableView::openFilter() {
    if (show_all_albums_) return;
    filter_bar_->show();
    filter_input_->setFocus(Qt::ShortcutFocusReason);
    filter_input_->selectAll();
}

void TrackTableView::clearFilter() {
    filter_input_->clear();
    filter_input_->clearFocus();
    filter_bar_->hide();
}

bool TrackTableView::eventFilter(QObject* watched, QEvent* event) {
    if (watched == filter_input_ && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape) {
            clearFilter();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TrackTableView::syncActiveView() {
    if (!library_) {
        show_all_albums_ = false;
        last_active_view_key_.clear();
        clearFilter();
        detail_banner_->hide();
        albums_shelf_->hide();
        all_albums_page_->hide();
        return;
    }

    const QString title = library_->activeTitle();
    const QString kind = library_->activeKind();
    const QString viewKey = kind + QStringLiteral("|") + title;
    const bool viewChanged = (viewKey != last_active_view_key_);
    if (viewChanged) {
        last_active_view_key_ = viewKey;
        show_all_albums_ = false;
        setAlbumFilter(0);
        clearFilter();
    }

    detail_banner_->setVisible(!title.isEmpty());
    banner_title_->setText(title);
    banner_kind_->setText(kind.toUpper());
    banner_kind_->setVisible(!kind.isEmpty());
    banner_subtitle_->setText(library_->activeSubtitle());
    banner_subtitle_->setVisible(!library_->activeSubtitle().isEmpty());
    const bool isRefreshable =
        (kind == QStringLiteral("artist") || kind == QStringLiteral("album"));
    banner_refresh_btn_->setVisible(isRefreshable && !library_->loadingView());
    loading_bar_->setRunning(library_->loadingView());

    updateBannerArt();
    rebuildAlbumViews();
    setShowAllAlbums(show_all_albums_);
}

void TrackTableView::updateBannerArt() {
    const QString artUrl = library_ ? library_->activeArtUrl() : QString{};
    current_banner_art_ = artUrl;
    if (artUrl.isEmpty()) {
        banner_art_->hide();
        return;
    }
    banner_art_->show();
    const int rad = (library_ && library_->activeKind() == QStringLiteral("artist")) ? 38 : 8;
    QPixmap pm = art_loader_ ? art_loader_->cachedPixmap(artUrl, QSize(152, 152)) : QPixmap{};
    banner_art_->setPixmap(icons::roundedPixmap(pm, QSize(76, 76), rad, theme::kSurfaceElevated));
    if (pm.isNull() && art_loader_) {
        art_loader_->requestImage(artUrl, QSize(152, 152));
    }
}

void TrackTableView::setAlbumFilter(int filter) {
    album_filter_ = filter;
    const QString activeStyle = QStringLiteral(
        "QPushButton { background: #FFFFFF; color: #000000; border: none; border-radius: 12px; "
        "padding: 0 11px; font-size: 11px; font-weight: 700; }");
    const QString idleStyle = QStringLiteral(
        "QPushButton { background: #242424; color: #FFFFFF; border: none; border-radius: 12px; "
        "padding: 0 11px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { background: #2F2F2F; }");
    if (filter_all_btn_) filter_all_btn_->setStyleSheet(filter == 0 ? activeStyle : idleStyle);
    if (filter_albums_btn_)
        filter_albums_btn_->setStyleSheet(filter == 1 ? activeStyle : idleStyle);
    if (filter_singles_btn_)
        filter_singles_btn_->setStyleSheet(filter == 2 ? activeStyle : idleStyle);
    rebuildAlbumViews();
}

void TrackTableView::rebuildAlbumViews() {
    if (!albums_shelf_list_ || !all_albums_grid_ || !all_albums_count_) return;
    albums_shelf_list_->clear();
    all_albums_grid_->clear();
    if (!library_) return;

    constexpr int kMaxShelfAlbums = 15;
    const QVariantList albums = library_->activeAlbums();
    const bool hasMore = library_->activeAlbumsHasMore();
    const QString suffix = hasMore ? QStringLiteral("+") : QString{};
    albums_shelf_title_->setText(QStringLiteral("Albums (%1%2)").arg(albums.size()).arg(suffix));
    if (load_more_albums_btn_) {
        load_more_albums_btn_->setVisible(hasMore && !library_->loadingView());
    }

    int shelfCount = 0;
    int gridCount = 0;
    for (const auto& entry : albums) {
        const QVariantMap map = entry.toMap();
        const QString name = map.value(QStringLiteral("name")).toString();
        const QString year = map.value(QStringLiteral("releaseDate")).toString().left(4);
        const QString artUrl = map.value(QStringLiteral("artUrl")).toString();
        const QString albumType = map.value(QStringLiteral("albumType")).toString().toLower();
        const int totalTracks = map.value(QStringLiteral("totalTracks")).toInt();
        const bool isSingle = (albumType == QStringLiteral("single")) ||
                              (albumType.isEmpty() && totalTracks > 0 && totalTracks <= 3);
        const QString label = year.isEmpty() ? name : QStringLiteral("%1\n%2").arg(name, year);

        auto addCard = [&](QListWidget* target, int px) {
            QPixmap pm = (art_loader_ && !artUrl.isEmpty())
                             ? art_loader_->cachedPixmap(artUrl, QSize(px * 2, px * 2))
                             : QPixmap{};
            if (pm.isNull() && art_loader_ && !artUrl.isEmpty()) {
                art_loader_->requestImage(artUrl, QSize(px * 2, px * 2));
            }
            auto* item = new QListWidgetItem(
                QIcon(icons::roundedPixmap(pm, QSize(px, px), 6, theme::kSurfaceElevated)), label,
                target);
            item->setData(Qt::UserRole, map);
            item->setData(Qt::UserRole + 1, artUrl);
            item->setSizeHint(QSize(px + 20, px + 50));
        };
        if (shelfCount < kMaxShelfAlbums) {
            addCard(albums_shelf_list_, 114);
            ++shelfCount;
        }
        const bool matchesFilter = (album_filter_ == 0) || (album_filter_ == 1 && !isSingle) ||
                                   (album_filter_ == 2 && isSingle);
        if (matchesFilter) {
            addCard(all_albums_grid_, 120);
            ++gridCount;
        }
    }
    all_albums_count_->setText(QStringLiteral("%1%2 albums").arg(gridCount).arg(suffix));
}

}  // namespace sppoti::app
