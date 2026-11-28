#pragma once

#include <QWidget>

namespace sppoti::app {

class ScrubSlider : public QWidget {
    Q_OBJECT

public:
    explicit ScrubSlider(QWidget* parent = nullptr);

    double ratio() const noexcept { return dragging_ ? drag_ratio_ : ratio_; }
    bool isDragging() const noexcept { return dragging_; }
    void setRatio(double ratio);
    void setInteractive(bool interactive);

signals:
    void scrubMoved(double ratio);
    void scrubReleased(double ratio);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    double ratioForX(qreal x) const;

    double ratio_{0.0};
    double drag_ratio_{0.0};
    bool hovered_{false};
    bool dragging_{false};
    bool interactive_{true};
};

}  // namespace sppoti::app
