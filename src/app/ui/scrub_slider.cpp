#include "app/ui/scrub_slider.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <algorithm>

#include "app/ui/theme.hpp"

namespace sppoti::app {

ScrubSlider::ScrubSlider(QWidget* parent) : QWidget(parent) {
    setFixedHeight(16);
    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
}

void ScrubSlider::setRatio(double ratio) {
    const double clamped = std::clamp(ratio, 0.0, 1.0);
    if (std::abs(ratio_ - clamped) > 0.0005) {
        ratio_ = clamped;
        if (!dragging_) update();
    }
}

void ScrubSlider::setInteractive(bool interactive) {
    if (interactive_ != interactive) {
        interactive_ = interactive;
        setCursor(interactive_ ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

double ScrubSlider::ratioForX(qreal x) const {
    if (width() <= 1) return 0.0;
    return std::clamp(x / static_cast<double>(width()), 0.0, 1.0);
}

void ScrubSlider::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool active = hovered_ || dragging_;
    const double r = dragging_ ? drag_ratio_ : ratio_;
    const qreal trackY = (height() - 4.0) / 2.0;

    p.setPen(Qt::NoPen);
    p.setBrush(theme::kSurfaceElevated);
    p.drawRoundedRect(QRectF(0, trackY, width(), 4.0), 2.0, 2.0);

    const qreal fillW = width() * r;
    if (fillW > 0.0) {
        p.setBrush(active ? theme::kAccent : theme::kTextPrimary);
        p.drawRoundedRect(QRectF(0, trackY, fillW, 4.0), 2.0, 2.0);
    }

    if (active && interactive_) {
        constexpr qreal knobD = 12.0;
        const qreal knobX = std::clamp(fillW - knobD / 2.0, 0.0, width() - knobD);
        const qreal knobY = (height() - knobD) / 2.0;
        p.setBrush(theme::kTextPrimary);
        p.drawEllipse(QRectF(knobX, knobY, knobD, knobD));
    }
}

void ScrubSlider::enterEvent(QEnterEvent*) {
    hovered_ = true;
    update();
}

void ScrubSlider::leaveEvent(QEvent*) {
    hovered_ = false;
    update();
}

void ScrubSlider::mousePressEvent(QMouseEvent* event) {
    if (!interactive_ || event->button() != Qt::LeftButton) return;
    dragging_ = true;
    drag_ratio_ = ratioForX(event->position().x());
    emit scrubMoved(drag_ratio_);
    update();
}

void ScrubSlider::mouseMoveEvent(QMouseEvent* event) {
    if (!dragging_) return;
    drag_ratio_ = ratioForX(event->position().x());
    emit scrubMoved(drag_ratio_);
    update();
}

void ScrubSlider::mouseReleaseEvent(QMouseEvent* event) {
    if (!dragging_ || event->button() != Qt::LeftButton) return;
    const double final_ratio = ratioForX(event->position().x());
    dragging_ = false;
    ratio_ = final_ratio;
    emit scrubReleased(final_ratio);
    update();
}

}  // namespace sppoti::app
