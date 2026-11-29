#include "app/ui/sidebar.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

#include "app/ui/icons.hpp"
#include "app/ui/theme.hpp"

namespace sppoti::app {

Sidebar::Sidebar(LibraryBridge* library, QWidget* parent) : QWidget(parent), library_(library) {
    setObjectName(QStringLiteral("sidebar"));
    setFixedWidth(theme::kSidebarWidth);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 11, 10);
    layout->setSpacing(6);

    // Brand row
    auto* brandRow = new QHBoxLayout();
    brandRow->setContentsMargins(4, 4, 4, 6);
    brandRow->setSpacing(8);

    auto* logoLbl = new QLabel(this);
    logoLbl->setPixmap(icons::renderGlyph(icons::Glyph::BrandLogo, QSize(22, 22), theme::kAccent));
    logoLbl->setFixedSize(22, 22);
    brandRow->addWidget(logoLbl);

    auto* brandText = new QLabel(QStringLiteral("Sppoti"), this);
    brandText->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; color: #FFFFFF;"));
    brandRow->addWidget(brandText);
    brandRow->addStretch();
    layout->addLayout(brandRow);

    auto makeNavBtn = [this](const QString& text, icons::Glyph glyph) {
        auto* btn = new QPushButton(text, this);
        btn->setFixedHeight(34);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setIcon(icons::makeIcon(glyph, QSize(16, 16), theme::kTextSecondary));
        btn->setIconSize(QSize(16, 16));
        return btn;
    };

    home_btn_ = makeNavBtn(QStringLiteral("  Home"), icons::Glyph::Home);
    search_btn_ = makeNavBtn(QStringLiteral("  Search"), icons::Glyph::Search);
    layout->addWidget(home_btn_);
    layout->addWidget(search_btn_);

    auto* divider = new QFrame(this);
    divider->setFixedHeight(1);
    divider->setStyleSheet(QStringLiteral("background-color: #282828; border: none;"));
    layout->addWidget(divider);

    auto* plHeaderRow = new QHBoxLayout();
    plHeaderRow->setContentsMargins(6, 2, 2, 2);
    auto* plHeader = new QLabel(QStringLiteral("PLAYLISTS"), this);
    plHeader->setStyleSheet(QStringLiteral("font-size: 10px; font-weight: 700; color: #727272;"));
    plHeaderRow->addWidget(plHeader);
    plHeaderRow->addStretch();

    auto* newPlBtn = new QPushButton(QStringLiteral("+"), this);
    newPlBtn->setObjectName(QStringLiteral("newPlaylistButton"));
    newPlBtn->setToolTip(QStringLiteral("Create New Playlist"));
    newPlBtn->setFixedSize(22, 22);
    newPlBtn->setCursor(Qt::PointingHandCursor);
    newPlBtn->setStyleSheet(
        QStringLiteral("QPushButton { background: transparent; border: none; border-radius: 11px; "
                       "color: #B3B3B3; font-size: 15px; font-weight: 700; }"
                       "QPushButton:hover { background: #282828; color: #FFFFFF; }"));
    connect(newPlBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("New Playlist"),
                                                   QStringLiteral("Playlist name:"),
                                                   QLineEdit::Normal, QString{}, &ok);
        if (ok && !name.trimmed().isEmpty() && library_) {
            library_->createPlaylist(name.trimmed());
        }
    });
    plHeaderRow->addWidget(newPlBtn);
    layout->addLayout(plHeaderRow);

    playlist_list_ = new QListWidget(this);
    playlist_list_->setFrameShape(QFrame::NoFrame);
    playlist_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    playlist_list_->setCursor(Qt::PointingHandCursor);
    playlist_list_->setStyleSheet(QStringLiteral(R"(
        QListWidget {
            background: transparent;
            border: none;
            outline: none;
        }
        QListWidget::item {
            color: #B3B3B3;
            padding: 6px 10px;
            border-radius: 4px;
            font-size: 12px;
        }
        QListWidget::item:hover {
            background: #282828;
            color: #FFFFFF;
        }
        QListWidget::item:selected {
            background: #242424;
            color: #FFFFFF;
            font-weight: 600;
        }
    )"));
    layout->addWidget(playlist_list_, 1);

    connect(home_btn_, &QPushButton::clicked, this, [this]() {
        active_playlist_id_.clear();
        current_view_ = QStringLiteral("home");
        updateButtonStyles();
        emit viewRequested(QStringLiteral("home"));
    });

    connect(search_btn_, &QPushButton::clicked, this, [this]() {
        current_view_ = QStringLiteral("search");
        updateButtonStyles();
        emit viewRequested(QStringLiteral("search"));
    });

    connect(playlist_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString id = item->data(Qt::UserRole).toString();
        active_playlist_id_ = id;
        current_view_ = QStringLiteral("tracks");
        updateButtonStyles();
        if (library_) library_->selectPlaylist(id);
        emit playlistSelected(id);
    });

    if (library_) {
        connect(library_, &LibraryBridge::playlistsChanged, this, &Sidebar::rebuildPlaylists);
        rebuildPlaylists();
    }
    updateButtonStyles();
}

void Sidebar::setNavigationState(const QString& view, const QString& playlistId) {
    current_view_ = view;
    active_playlist_id_ = playlistId;
    updateButtonStyles();
}

void Sidebar::rebuildPlaylists() {
    playlist_list_->clear();
    if (!library_) return;

    const QVariantList pls = library_->playlists();
    for (const auto& entry : pls) {
        const QVariantMap map = entry.toMap();
        const QString id = map.value(QStringLiteral("id")).toString();
        const QString name = map.value(QStringLiteral("name")).toString();
        auto* item = new QListWidgetItem(name, playlist_list_);
        item->setData(Qt::UserRole, id);
        item->setSizeHint(QSize(0, 30));
        if (current_view_ == QStringLiteral("tracks") && active_playlist_id_ == id) {
            item->setSelected(true);
        }
    }
}

void Sidebar::updateButtonStyles() {
    const bool homeActive = (current_view_ == QStringLiteral("home"));
    const bool searchActive = (current_view_ == QStringLiteral("search"));

    auto styleFor = [](bool active) {
        return QStringLiteral(
                   "QPushButton { text-align: left; padding-left: 10px; border: none; "
                   "border-radius: 4px; font-size: 13px; font-weight: %1; "
                   "color: %2; background: %3; }"
                   "QPushButton:hover { background: #282828; color: #FFFFFF; }")
            .arg(active ? QStringLiteral("600") : QStringLiteral("400"),
                 active ? QStringLiteral("#FFFFFF") : QStringLiteral("#B3B3B3"),
                 active ? QStringLiteral("#242424") : QStringLiteral("transparent"));
    };

    home_btn_->setStyleSheet(styleFor(homeActive));
    home_btn_->setIcon(icons::makeIcon(icons::Glyph::Home, QSize(16, 16),
                                       homeActive ? theme::kTextPrimary : theme::kTextSecondary));

    search_btn_->setStyleSheet(styleFor(searchActive));
    search_btn_->setIcon(
        icons::makeIcon(icons::Glyph::Search, QSize(16, 16),
                        searchActive ? theme::kTextPrimary : theme::kTextSecondary));

    playlist_list_->blockSignals(true);
    for (int i = 0; i < playlist_list_->count(); ++i) {
        auto* item = playlist_list_->item(i);
        const bool sel = (current_view_ == QStringLiteral("tracks") &&
                          item->data(Qt::UserRole).toString() == active_playlist_id_);
        item->setSelected(sel);
    }
    playlist_list_->blockSignals(false);
}

void Sidebar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kBackground);
    p.fillRect(QRect(width() - 1, 0, 1, height()), theme::kBorder);
}

}  // namespace sppoti::app
