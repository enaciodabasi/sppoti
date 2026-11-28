#pragma once

#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QWidget>

#include "app/models/library_bridge.hpp"

namespace sppoti::app {

class LoginOverlay : public QWidget {
    Q_OBJECT
    Q_PROPERTY(QString guidanceText READ guidanceText CONSTANT)

public:
    explicit LoginOverlay(LibraryBridge* library, QWidget* parent = nullptr);

    QString guidanceText() const { return guidance_text_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void syncVisibility();

    LibraryBridge* library_{nullptr};
    QString guidance_text_{QStringLiteral(
        "Authenticate with Spotify to continue. Set SPPOTI_CLIENT_ID in your environment.")};
    QLabel* guidance_label_{nullptr};
    QPushButton* login_btn_{nullptr};
};

}  // namespace sppoti::app
