#include "app/ui/login_overlay.hpp"

#include <QPainter>
#include <QVBoxLayout>

#include "app/ui/theme.hpp"

namespace sppoti::app {

LoginOverlay::LoginOverlay(LibraryBridge* library, QWidget* parent)
    : QWidget(parent), library_(library) {
    setObjectName(QStringLiteral("loginOverlay"));
    setAttribute(Qt::WA_StyledBackground, false);

    auto* outer = new QVBoxLayout(this);
    outer->setAlignment(Qt::AlignCenter);

    auto* box = new QWidget(this);
    box->setMaximumWidth(400);
    auto* col = new QVBoxLayout(box);
    col->setAlignment(Qt::AlignHCenter);
    col->setSpacing(16);

    auto* heading = new QLabel(QStringLiteral("Welcome to Sppoti"), box);
    heading->setAlignment(Qt::AlignCenter);
    heading->setStyleSheet(QStringLiteral(
        "font-size: 26px; font-weight: 700; color: #FFFFFF; background: transparent;"));
    col->addWidget(heading);

    guidance_label_ = new QLabel(guidance_text_, box);
    guidance_label_->setWordWrap(true);
    guidance_label_->setAlignment(Qt::AlignCenter);
    guidance_label_->setStyleSheet(
        QStringLiteral("font-size: 13px; color: #B3B3B3; background: transparent;"));
    col->addWidget(guidance_label_);

    login_btn_ = new QPushButton(QStringLiteral("Log In with Spotify"), box);
    login_btn_->setObjectName(QStringLiteral("loginButton"));
    login_btn_->setFixedSize(180, 40);
    login_btn_->setCursor(Qt::PointingHandCursor);
    login_btn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: #1DB954; color: #000000; border: none; border-radius: 20px; "
        "font-size: 13px; font-weight: 700; }"
        "QPushButton:hover { background: #1ED760; }"));
    connect(login_btn_, &QPushButton::clicked, this, [this]() {
        if (library_) library_->login();
    });
    col->addWidget(login_btn_, 0, Qt::AlignHCenter);

    outer->addWidget(box);

    if (library_) {
        connect(library_, &LibraryBridge::authenticatedChanged, this,
                &LoginOverlay::syncVisibility);
    }
    syncVisibility();
}

void LoginOverlay::syncVisibility() {
    const bool showOverlay = !library_ || !library_->authenticated();
    setVisible(showOverlay);
    if (showOverlay) raise();
}

void LoginOverlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(0x12, 0x12, 0x12, 0xE6));
}

}  // namespace sppoti::app
