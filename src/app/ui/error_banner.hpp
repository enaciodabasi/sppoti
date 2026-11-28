#pragma once

#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QWidget>

#include "app/models/player_bridge.hpp"

namespace sppoti::app {

class ErrorBanner : public QWidget {
    Q_OBJECT
    Q_PROPERTY(
        QString errorMessage READ errorMessage WRITE setErrorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(bool dismissed READ dismissed WRITE setDismissed NOTIFY dismissedChanged)

public:
    explicit ErrorBanner(PlayerBridge* player, QWidget* parent = nullptr);

    QString errorMessage() const { return error_message_; }
    void setErrorMessage(const QString& msg);

    bool dismissed() const noexcept { return dismissed_; }
    void setDismissed(bool dismissed);

signals:
    void errorMessageChanged();
    void dismissedChanged();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void syncVisibility();

    PlayerBridge* player_{nullptr};
    QString error_message_{};
    bool dismissed_{false};
    QLabel* message_label_{nullptr};
    QPushButton* retry_btn_{nullptr};
    QPushButton* dismiss_btn_{nullptr};
};

}  // namespace sppoti::app
