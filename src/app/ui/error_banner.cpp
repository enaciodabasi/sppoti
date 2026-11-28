#include "app/ui/error_banner.hpp"

#include <QHBoxLayout>
#include <QPainter>

#include "app/ui/theme.hpp"

namespace sppoti::app {

ErrorBanner::ErrorBanner(PlayerBridge* player, QWidget* parent) : QWidget(parent), player_(player) {
    setObjectName(QStringLiteral("errorBanner"));
    setFixedHeight(40);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 0, 16, 0);
    layout->setSpacing(16);
    layout->addStretch();

    message_label_ = new QLabel(this);
    message_label_->setStyleSheet(QStringLiteral(
        "font-size: 13px; font-weight: 600; color: #FFFFFF; background: transparent;"));
    layout->addWidget(message_label_);

    retry_btn_ = new QPushButton(QStringLiteral("Retry"), this);
    retry_btn_->setObjectName(QStringLiteral("retryButton"));
    retry_btn_->setFixedSize(64, 24);
    retry_btn_->setCursor(Qt::PointingHandCursor);
    retry_btn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: #FFFFFF; color: #121212; border: none; border-radius: 4px; "
        "font-size: 12px; font-weight: 700; }"
        "QPushButton:hover { background: #E6E6E6; }"));
    connect(retry_btn_, &QPushButton::clicked, this, [this]() {
        if (player_) player_->retryLastError();
    });
    layout->addWidget(retry_btn_);

    dismiss_btn_ = new QPushButton(QStringLiteral("✕"), this);
    dismiss_btn_->setObjectName(QStringLiteral("dismissButton"));
    dismiss_btn_->setFixedSize(24, 24);
    dismiss_btn_->setCursor(Qt::PointingHandCursor);
    dismiss_btn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; color: #FFFFFF; border: none; font-size: 13px; }"
        "QPushButton:hover { color: #E0E0E0; }"));
    connect(dismiss_btn_, &QPushButton::clicked, this, [this]() { setDismissed(true); });
    layout->addWidget(dismiss_btn_);

    layout->addStretch();

    if (player_) {
        connect(player_, &PlayerBridge::errorBannerChanged, this, [this]() {
            if (player_) setErrorMessage(player_->errorBanner());
        });
        setErrorMessage(player_->errorBanner());
    }
    syncVisibility();
}

void ErrorBanner::setErrorMessage(const QString& msg) {
    if (error_message_ == msg) return;
    error_message_ = msg;
    message_label_->setText(msg);
    if (!msg.isEmpty() && dismissed_) {
        dismissed_ = false;
        emit dismissedChanged();
    }
    syncVisibility();
    emit errorMessageChanged();
}

void ErrorBanner::setDismissed(bool dismissed) {
    if (dismissed_ == dismissed) return;
    dismissed_ = dismissed;
    syncVisibility();
    emit dismissedChanged();
}

void ErrorBanner::syncVisibility() {
    const bool showBanner = !error_message_.isEmpty() && !dismissed_;
    setVisible(showBanner);
    if (showBanner) raise();
}

void ErrorBanner::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kError);
}

}  // namespace sppoti::app
