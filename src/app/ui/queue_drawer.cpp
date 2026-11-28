#include "app/ui/queue_drawer.hpp"

#include <QEasingCurve>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include "app/ui/theme.hpp"
#include "app/ui/track_item_delegate.hpp"

namespace sppoti::app {

QueueDrawer::QueueDrawer(LibraryBridge* library, ArtImageLoader* art_loader, QWidget* parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("queueDrawer"));
    setMinimumWidth(0);
    setMaximumWidth(theme::kQueueWidth);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    width_anim_ = new QPropertyAnimation(this, "maximumWidth", this);
    width_anim_->setDuration(180);
    width_anim_->setEasingCurve(QEasingCurve::OutQuad);
    connect(width_anim_, &QPropertyAnimation::finished, this, [this]() {
        if (!is_open_) hide();
    });

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 0, 0, 0);
    layout->setSpacing(0);

    auto* header = new QWidget(this);
    header->setFixedHeight(44);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(14, 0, 14, 0);

    auto* title = new QLabel(QStringLiteral("Queue"), header);
    title->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 700; color: #FFFFFF;"));
    headerLayout->addWidget(title);
    headerLayout->addStretch();

    auto* closeBtn = new QPushButton(QStringLiteral("✕"), header);
    closeBtn->setFixedSize(24, 24);
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: none; color: #B3B3B3; font-size: 13px; }"
        "QPushButton:hover { color: #FFFFFF; }"));
    connect(closeBtn, &QPushButton::clicked, this, [this]() { setOpen(false); });
    headerLayout->addWidget(closeBtn);
    layout->addWidget(header);

    queue_list_ = new QListView(this);
    queue_list_->setFrameShape(QFrame::NoFrame);
    queue_list_->setUniformItemSizes(true);
    queue_list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    queue_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    queue_list_->setSelectionMode(QAbstractItemView::NoSelection);
    queue_list_->setMouseTracking(true);
    queue_list_->setStyleSheet(
        QStringLiteral("QListView { background: transparent; border: none; }"));

    auto* delegate = new TrackItemDelegate(art_loader, TrackItemDelegate::Mode::Queue, queue_list_);
    queue_list_->setItemDelegate(delegate);
    if (library) {
        queue_list_->setModel(qobject_cast<QAbstractItemModel*>(library->queueModel()));
    }
    if (art_loader) {
        connect(art_loader, &ArtImageLoader::imageLoaded, queue_list_->viewport(),
                qOverload<>(&QWidget::update));
    }

    layout->addWidget(queue_list_, 1);
}

void QueueDrawer::setOpen(bool open) {
    if (is_open_ == open) return;
    is_open_ = open;
    if (open) show();

    width_anim_->stop();
    width_anim_->setStartValue(maximumWidth());
    width_anim_->setEndValue(open ? theme::kQueueWidth : 0);
    width_anim_->start();
    emit openChanged(open);
}

void QueueDrawer::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kSurface);
    p.fillRect(QRect(0, 0, 1, height()), theme::kBorder);
}

}  // namespace sppoti::app
