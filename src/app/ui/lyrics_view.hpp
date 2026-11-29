#pragma once

#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QPropertyAnimation>
#include <QString>
#include <vector>

#include "app/models/player_bridge.hpp"
#include "core/types.hpp"

namespace sppoti::app {

class LyricsView : public QAbstractScrollArea {
    Q_OBJECT

public:
    explicit LyricsView(PlayerBridge* player, QWidget* parent = nullptr);

    int activeLineIndex() const noexcept { return active_index_; }
    size_t lineCount() const noexcept { return lines_.size(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct LayoutLine {
        uint32_t time_ms{0};
        QString text{};
        int y{0};
        int height{0};
    };

    void syncLyrics();
    void updateActiveLine(bool allow_scroll);
    void relayoutLines();
    void scrollToActiveLine();
    int hitTestLine(int viewport_y) const;

    PlayerBridge* player_{nullptr};
    std::vector<LayoutLine> lines_{};
    bool is_synced_{false};
    bool is_loading_{false};
    QString status_message_{};
    QString header_title_{};
    QString header_artist_{};

    int active_index_{-1};
    int hover_index_{-1};
    int total_height_{0};
    int top_pad_{80};
    int bottom_pad_{120};

    QPropertyAnimation* scroll_anim_{nullptr};
    QElapsedTimer manual_scroll_timer_{};
    bool has_manual_scroll_{false};
};

}  // namespace sppoti::app
