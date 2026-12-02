#include "app/ui/search_view.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QScrollArea>
#include <QVBoxLayout>

#include "app/models/track_list_model.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/theme.hpp"
#include "app/ui/track_item_delegate.hpp"

namespace sppoti::app {

namespace {

QListWidget* makeShelfList(int iconPx, int gridW, int gridH, QWidget* parent) {
    auto* list = new QListWidget(parent);
    list->setViewMode(QListView::IconMode);
    list->setFlow(QListView::LeftToRight);
    list->setWrapping(false);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Fixed);
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFrameShape(QFrame::NoFrame);
    list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setCursor(Qt::PointingHandCursor);
    list->setUniformItemSizes(true);
    list->setIconSize(QSize(iconPx, iconPx));
    list->setGridSize(QSize(gridW, gridH));
    list->setFixedHeight(gridH + 8);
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

SearchView::SearchView(LibraryBridge* library, PlayerBridge* player, ArtImageLoader* art_loader,
                       QWidget* parent)
    : QWidget(parent), library_(library), player_(player), art_loader_(art_loader) {
    setObjectName(QStringLiteral("searchView"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 12, 0, 0);
    root->setSpacing(12);

    // Pill search box
    auto* searchBarRow = new QHBoxLayout();
    searchBarRow->setContentsMargins(16, 0, 16, 0);

    auto* searchFrame = new QFrame(this);
    searchFrame->setFixedHeight(38);
    searchFrame->setMaximumWidth(360);
    searchFrame->setMinimumWidth(240);
    searchFrame->setStyleSheet(QStringLiteral(
        "QFrame { background: #242424; border-radius: 19px; border: 1px solid transparent; }"));

    auto* boxLayout = new QHBoxLayout(searchFrame);
    boxLayout->setContentsMargins(13, 0, 14, 0);
    boxLayout->setSpacing(8);

    auto* iconLbl = new QLabel(searchFrame);
    iconLbl->setPixmap(
        icons::renderGlyph(icons::Glyph::Search, QSize(15, 15), theme::kTextSecondary));
    iconLbl->setFixedSize(15, 15);
    iconLbl->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    boxLayout->addWidget(iconLbl);

    search_input_ = new QLineEdit(searchFrame);
    search_input_->setObjectName(QStringLiteral("searchInput"));
    search_input_->setPlaceholderText(QStringLiteral("What do you want to play? (Ctrl+K)"));
    search_input_->setStyleSheet(QStringLiteral(
        "QLineEdit { background: transparent; border: none; color: #FFFFFF; font-size: 13px; }"));
    search_input_->installEventFilter(this);
    boxLayout->addWidget(search_input_, 1);

    searchBarRow->addWidget(searchFrame);
    searchBarRow->addStretch();
    root->addLayout(searchBarRow);

    debounce_timer_ = new QTimer(this);
    debounce_timer_->setInterval(350);
    debounce_timer_->setSingleShot(true);
    connect(debounce_timer_, &QTimer::timeout, this, [this]() {
        if (!library_) return;
        const QString q = search_input_->text().trimmed();
        if (q.isEmpty()) {
            library_->search(QString{});
        } else if (q.size() >= 2) {
            library_->search(q);
        }
    });

    connect(search_input_, &QLineEdit::textChanged, this, [this]() {
        debounce_timer_->start();
        if (search_input_->text().trimmed().isEmpty()) {
            rebuildShelves();
            updateTracksSection();
        }
    });
    connect(search_input_, &QLineEdit::returnPressed, this, [this]() {
        debounce_timer_->stop();
        const QString q = search_input_->text().trimmed();
        if (library_ && !q.isEmpty()) library_->search(q);
        search_input_->clearFocus();
    });

    // Scrollable results area
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));

    auto* scrollContent = new QWidget(scroll);
    scrollContent->setStyleSheet(QStringLiteral("background: transparent;"));
    auto* contentLayout = new QVBoxLayout(scrollContent);
    contentLayout->setContentsMargins(0, 0, 0, 24);
    contentLayout->setSpacing(18);

    // Artists shelf
    artists_section_ = new QWidget(scrollContent);
    auto* artSecLayout = new QVBoxLayout(artists_section_);
    artSecLayout->setContentsMargins(16, 0, 16, 0);
    artSecLayout->setSpacing(8);
    artists_title_ = new QLabel(QStringLiteral("Artists"), artists_section_);
    artists_title_->setStyleSheet(
        QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    artSecLayout->addWidget(artists_title_);
    artists_list_ = makeShelfList(92, 136, 148, artists_section_);
    artSecLayout->addWidget(artists_list_);
    artists_section_->hide();
    contentLayout->addWidget(artists_section_);

    // Albums shelf
    albums_section_ = new QWidget(scrollContent);
    auto* albSecLayout = new QVBoxLayout(albums_section_);
    albSecLayout->setContentsMargins(16, 0, 16, 0);
    albSecLayout->setSpacing(8);
    albums_title_ = new QLabel(QStringLiteral("Albums"), albums_section_);
    albums_title_->setStyleSheet(
        QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    albSecLayout->addWidget(albums_title_);
    albums_list_ = makeShelfList(116, 148, 176, albums_section_);
    albSecLayout->addWidget(albums_list_);
    albums_section_->hide();
    contentLayout->addWidget(albums_section_);

    // Tracks section
    tracks_section_ = new QWidget(scrollContent);
    auto* trSecLayout = new QVBoxLayout(tracks_section_);
    trSecLayout->setContentsMargins(0, 0, 0, 0);
    trSecLayout->setSpacing(6);
    auto* trHeader = new QLabel(QStringLiteral("Songs"), tracks_section_);
    trHeader->setContentsMargins(16, 0, 0, 0);
    trHeader->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    trSecLayout->addWidget(trHeader);

    tracks_list_ = new QListView(tracks_section_);
    tracks_list_->setFrameShape(QFrame::NoFrame);
    tracks_list_->setUniformItemSizes(true);
    tracks_list_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tracks_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tracks_list_->setSelectionMode(QAbstractItemView::NoSelection);
    tracks_list_->setMouseTracking(true);
    tracks_list_->setCursor(Qt::PointingHandCursor);
    tracks_list_->setStyleSheet(
        QStringLiteral("QListView { background: transparent; border: none; outline: none; }"));

    auto* delegate =
        new TrackItemDelegate(art_loader_, TrackItemDelegate::Mode::SearchCompact, tracks_list_);
    tracks_list_->setItemDelegate(delegate);
    connect(delegate, &TrackItemDelegate::enqueueRequested, this, [this](const QString& uri) {
        if (library_) library_->enqueueTrackByUri(uri);
    });
    connect(delegate, &TrackItemDelegate::toggleLikeRequested, this, [this](const QString& id) {
        if (library_) library_->toggleLikeTrack(id);
    });
    tracks_list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tracks_list_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex idx = tracks_list_->indexAt(pos);
        if (!idx.isValid()) return;
        const QString id = idx.data(TrackListModel::TrackIdRole).toString();
        const QString uri = idx.data(TrackListModel::UriRole).toString();
        const bool liked = idx.data(TrackListModel::IsLikedRole).toBool();

        QMenu menu(this);
        auto* playAct = menu.addAction(QStringLiteral("Play"));
        auto* queueAct = menu.addAction(QStringLiteral("Add to Queue"));
        auto* likeAct = menu.addAction(liked ? QStringLiteral("Remove from Liked Songs")
                                             : QStringLiteral("Save to Liked Songs"));
        menu.addSeparator();
        auto* copyUrlAct = menu.addAction(QStringLiteral("Copy Spotify Link"));
        auto* copyUriAct = menu.addAction(QStringLiteral("Copy Spotify URI"));

        QAction* chosen = menu.exec(tracks_list_->viewport()->mapToGlobal(pos));
        if (!chosen) return;
        if (chosen == playAct && player_ && !uri.isEmpty()) {
            player_->playTrack(uri);
        } else if (chosen == queueAct && library_ && !uri.isEmpty()) {
            library_->enqueueTrackByUri(uri);
        } else if (chosen == likeAct && library_ && !id.isEmpty()) {
            library_->toggleLikeTrack(id);
        } else if (chosen == copyUrlAct && !id.isEmpty()) {
            QApplication::clipboard()->setText(
                QStringLiteral("https://open.spotify.com/track/%1").arg(id));
        } else if (chosen == copyUriAct && !uri.isEmpty()) {
            QApplication::clipboard()->setText(uri);
        }
    });
    connect(tracks_list_, &QListView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (!player_ || !idx.isValid()) return;
        const QString uri = idx.data(TrackListModel::UriRole).toString();
        if (!uri.isEmpty()) player_->playTrack(uri);
    });

    trSecLayout->addWidget(tracks_list_);
    tracks_section_->hide();
    contentLayout->addWidget(tracks_section_);
    contentLayout->addStretch();

    scroll->setWidget(scrollContent);
    root->addWidget(scroll, 1);

    connect(artists_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        search_input_->clearFocus();
        const QVariantMap data = item->data(Qt::UserRole).toMap();
        if (library_) library_->openArtist(data);
        emit artistOpened(data);
    });

    connect(albums_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        search_input_->clearFocus();
        const QVariantMap data = item->data(Qt::UserRole).toMap();
        if (library_) library_->openAlbum(data);
        emit albumOpened(data);
    });

    artists_list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(artists_list_, &QListWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                if (!search_input_->text().trimmed().isEmpty() || !library_) return;
                auto* item = artists_list_->itemAt(pos);
                if (!item) return;
                const QString id = item->data(Qt::UserRole).toMap().value("id").toString();
                if (id.isEmpty()) return;
                QMenu menu(this);
                auto* removeAct = menu.addAction(QStringLiteral("Remove from recent"));
                if (menu.exec(artists_list_->viewport()->mapToGlobal(pos)) == removeAct) {
                    library_->removeRecentArtist(id);
                }
            });

    albums_list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(albums_list_, &QListWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) {
                if (!search_input_->text().trimmed().isEmpty() || !library_) return;
                auto* item = albums_list_->itemAt(pos);
                if (!item) return;
                const QString id = item->data(Qt::UserRole).toMap().value("id").toString();
                if (id.isEmpty()) return;
                QMenu menu(this);
                auto* removeAct = menu.addAction(QStringLiteral("Remove from recent"));
                if (menu.exec(albums_list_->viewport()->mapToGlobal(pos)) == removeAct) {
                    library_->removeRecentAlbum(id);
                }
            });

    if (library_) {
        auto* model = qobject_cast<QAbstractItemModel*>(library_->searchResultsModel());
        tracks_list_->setModel(model);
        if (model) {
            connect(model, &QAbstractItemModel::modelReset, this, &SearchView::updateTracksSection);
            connect(model, &QAbstractItemModel::rowsInserted, this,
                    &SearchView::updateTracksSection);
            connect(model, &QAbstractItemModel::rowsRemoved, this,
                    &SearchView::updateTracksSection);
        }
        connect(library_, &LibraryBridge::searchResultsChanged, this, &SearchView::rebuildShelves);
        connect(library_, &LibraryBridge::recentCachedChanged, this, &SearchView::rebuildShelves);
    }

    if (art_loader_) {
        connect(art_loader_, &ArtImageLoader::imageLoaded, this,
                [this](const QString& url, const QSize&, const QPixmap& pm) {
                    tracks_list_->viewport()->update();
                    for (int i = 0; i < artists_list_->count(); ++i) {
                        auto* it = artists_list_->item(i);
                        if (it->data(Qt::UserRole + 1).toString() == url) {
                            it->setIcon(QIcon(icons::roundedPixmap(pm, QSize(92, 92), 46,
                                                                   theme::kSurfaceElevated)));
                        }
                    }
                    for (int i = 0; i < albums_list_->count(); ++i) {
                        auto* it = albums_list_->item(i);
                        if (it->data(Qt::UserRole + 1).toString() == url) {
                            it->setIcon(QIcon(icons::roundedPixmap(pm, QSize(116, 116), 6,
                                                                   theme::kSurfaceElevated)));
                        }
                    }
                });
    }

    rebuildShelves();
    updateTracksSection();
}

void SearchView::focusSearch() {
    search_input_->setFocus(Qt::ShortcutFocusReason);
    search_input_->selectAll();
}

void SearchView::searchFor(const QString& query) {
    debounce_timer_->stop();
    search_input_->setText(query);
    if (library_ && !query.trimmed().isEmpty()) {
        library_->search(query.trimmed());
    }
}

void SearchView::hideEvent(QHideEvent* event) {
    search_input_->clearFocus();
    QWidget::hideEvent(event);
}

bool SearchView::eventFilter(QObject* watched, QEvent* event) {
    if (watched == search_input_ && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape) {
            search_input_->clearFocus();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SearchView::rebuildShelves() {
    artists_list_->clear();
    albums_list_->clear();
    if (!library_) return;

    const bool showingRecent = search_input_->text().trimmed().isEmpty();
    artists_title_->setText(showingRecent ? QStringLiteral("Recent Artists")
                                          : QStringLiteral("Artists"));
    albums_title_->setText(showingRecent ? QStringLiteral("Recent Albums")
                                         : QStringLiteral("Albums"));

    const QVariantList artists =
        showingRecent ? library_->recentArtists() : library_->searchArtists();
    artists_section_->setVisible(!artists.isEmpty());
    for (const auto& entry : artists) {
        const QVariantMap map = entry.toMap();
        const QString name = map.value(QStringLiteral("name")).toString();
        const QString imgUrl = map.value(QStringLiteral("imageUrl")).toString();
        QPixmap pm = (art_loader_ && !imgUrl.isEmpty())
                         ? art_loader_->cachedPixmap(imgUrl, QSize(184, 184))
                         : QPixmap{};
        if (pm.isNull() && art_loader_ && !imgUrl.isEmpty()) {
            art_loader_->requestImage(imgUrl, QSize(184, 184));
        }
        auto* item = new QListWidgetItem(
            QIcon(icons::roundedPixmap(pm, QSize(92, 92), 46, theme::kSurfaceElevated)), name,
            artists_list_);
        item->setData(Qt::UserRole, map);
        item->setData(Qt::UserRole + 1, imgUrl);
        item->setTextAlignment(Qt::AlignHCenter);
        item->setSizeHint(QSize(124, 144));
    }

    const QVariantList albums = showingRecent ? library_->recentAlbums() : library_->searchAlbums();
    albums_section_->setVisible(!albums.isEmpty());
    for (const auto& entry : albums) {
        const QVariantMap map = entry.toMap();
        const QString name = map.value(QStringLiteral("name")).toString();
        const QString year = map.value(QStringLiteral("releaseDate")).toString().left(4);
        const QString artist = map.value(QStringLiteral("artist")).toString();
        const QString artUrl = map.value(QStringLiteral("artUrl")).toString();
        const QString sub = year.isEmpty() ? artist : QStringLiteral("%1 • %2").arg(year, artist);
        const QString label = sub.isEmpty() ? name : QStringLiteral("%1\n%2").arg(name, sub);

        QPixmap pm = (art_loader_ && !artUrl.isEmpty())
                         ? art_loader_->cachedPixmap(artUrl, QSize(232, 232))
                         : QPixmap{};
        if (pm.isNull() && art_loader_ && !artUrl.isEmpty()) {
            art_loader_->requestImage(artUrl, QSize(232, 232));
        }
        auto* item = new QListWidgetItem(
            QIcon(icons::roundedPixmap(pm, QSize(116, 116), 6, theme::kSurfaceElevated)), label,
            albums_list_);
        item->setData(Qt::UserRole, map);
        item->setData(Qt::UserRole + 1, artUrl);
        item->setSizeHint(QSize(136, 172));
    }
}

void SearchView::updateTracksSection() {
    const bool hasQuery = !search_input_->text().trimmed().isEmpty();
    const int rows = (hasQuery && tracks_list_->model()) ? tracks_list_->model()->rowCount() : 0;
    tracks_section_->setVisible(rows > 0);
    tracks_list_->setFixedHeight(rows * 48);
}

}  // namespace sppoti::app
