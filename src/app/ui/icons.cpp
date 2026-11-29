#include "app/ui/icons.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPen>

namespace sppoti::app::icons {

QPixmap renderGlyph(Glyph glyph, const QSize& size, const QColor& color, qreal dpr) {
    QPixmap pm(size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal w = size.width();
    const qreal h = size.height();

    auto strokePen = [&](qreal width) {
        QPen pen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        return pen;
    };

    switch (glyph) {
        case Glyph::BrandLogo: {
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawEllipse(QRectF(0, 0, w, h));
            QPen wavePen(QColor(0, 0, 0), 1.8 * (w / 22.0), Qt::SolidLine, Qt::RoundCap);
            p.setPen(wavePen);
            p.setBrush(Qt::NoBrush);
            const qreal s = w / 22.0;
            auto drawArc = [&](qreal cx, qreal cy, qreal r) {
                QRectF rect((cx - r) * s, (cy - r) * s, 2 * r * s, 2 * r * s);
                p.drawArc(rect, 55 * 16, 70 * 16);
            };
            drawArc(11.0, 15.0, 7.5);
            drawArc(11.0, 15.5, 5.2);
            drawArc(11.0, 16.0, 3.0);
            break;
        }
        case Glyph::Home: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(strokePen(1.6));
            p.setBrush(Qt::NoBrush);
            QPainterPath path;
            path.moveTo(2.5, 7.5);
            path.lineTo(8.0, 2.5);
            path.lineTo(13.5, 7.5);
            path.lineTo(13.5, 13.5);
            path.lineTo(9.8, 13.5);
            path.lineTo(9.8, 9.5);
            path.lineTo(6.2, 9.5);
            path.lineTo(6.2, 13.5);
            path.lineTo(2.5, 13.5);
            path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case Glyph::Search: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(strokePen(1.6));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(7.0, 7.0), 4.5, 4.5);
            p.drawLine(QPointF(10.5, 10.5), QPointF(14.0, 14.0));
            break;
        }
        case Glyph::Back: {
            p.scale(w / 14.0, h / 14.0);
            p.setPen(strokePen(1.8));
            QPainterPath path;
            path.moveTo(9.5, 2.5);
            path.lineTo(4.5, 7.0);
            path.lineTo(9.5, 11.5);
            p.drawPath(path);
            break;
        }
        case Glyph::Forward: {
            p.scale(w / 14.0, h / 14.0);
            p.setPen(strokePen(1.8));
            QPainterPath path;
            path.moveTo(4.5, 2.5);
            path.lineTo(9.5, 7.0);
            path.lineTo(4.5, 11.5);
            p.drawPath(path);
            break;
        }
        case Glyph::Shuffle: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(strokePen(1.6));
            QPainterPath p1;
            p1.moveTo(2, 4);
            p1.lineTo(5, 4);
            p1.lineTo(11, 12);
            p1.lineTo(14, 12);
            p.drawPath(p1);
            QPainterPath p2;
            p2.moveTo(2, 12);
            p2.lineTo(5, 12);
            p2.lineTo(11, 4);
            p2.lineTo(14, 4);
            p.drawPath(p2);
            QPainterPath a1;
            a1.moveTo(12, 2.2);
            a1.lineTo(14.2, 4);
            a1.lineTo(12, 5.8);
            p.drawPath(a1);
            QPainterPath a2;
            a2.moveTo(12, 10.2);
            a2.lineTo(14.2, 12);
            a2.lineTo(12, 13.8);
            p.drawPath(a2);
            break;
        }
        case Glyph::Previous: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRect(QRectF(2.5, 3.0, 2.0, 10.0));
            QPolygonF tri;
            tri << QPointF(13.0, 3.0) << QPointF(5.5, 8.0) << QPointF(13.0, 13.0);
            p.drawPolygon(tri);
            break;
        }
        case Glyph::Play: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            QPolygonF tri;
            tri << QPointF(4.5, 2.5) << QPointF(13.5, 8.0) << QPointF(4.5, 13.5);
            p.drawPolygon(tri);
            break;
        }
        case Glyph::Pause: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRect(QRectF(3.5, 2.5, 3.2, 11.0));
            p.drawRect(QRectF(9.3, 2.5, 3.2, 11.0));
            break;
        }
        case Glyph::Next: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            p.drawRect(QRectF(11.5, 3.0, 2.0, 10.0));
            QPolygonF tri;
            tri << QPointF(3.0, 3.0) << QPointF(10.5, 8.0) << QPointF(3.0, 13.0);
            p.drawPolygon(tri);
            break;
        }
        case Glyph::Repeat: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(strokePen(1.6));
            QPainterPath top;
            top.moveTo(3, 7);
            top.lineTo(3, 5);
            top.quadTo(3, 3.5, 4.5, 3.5);
            top.lineTo(12.5, 3.5);
            p.drawPath(top);
            QPainterPath ta;
            ta.moveTo(10.5, 1.8);
            ta.lineTo(12.8, 3.5);
            ta.lineTo(10.5, 5.2);
            p.drawPath(ta);
            QPainterPath bot;
            bot.moveTo(13, 9);
            bot.lineTo(13, 11);
            bot.quadTo(13, 12.5, 11.5, 12.5);
            bot.lineTo(3.5, 12.5);
            p.drawPath(bot);
            QPainterPath ba;
            ba.moveTo(5.5, 10.8);
            ba.lineTo(3.2, 12.5);
            ba.lineTo(5.5, 14.2);
            p.drawPath(ba);
            break;
        }
        case Glyph::Lyrics: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(strokePen(1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(5.5, 2.0, 5.0, 7.5), 2.5, 2.5);
            p.drawArc(QRectF(3.5, 5.5, 9.0, 6.5), 180 * 16, 180 * 16);
            p.drawLine(QPointF(8.0, 12.0), QPointF(8.0, 14.2));
            p.drawLine(QPointF(5.5, 14.2), QPointF(10.5, 14.2));
            break;
        }
        case Glyph::Queue: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(strokePen(1.6));
            p.drawLine(QPointF(2.5, 4.0), QPointF(13.5, 4.0));
            p.drawLine(QPointF(2.5, 8.0), QPointF(13.5, 8.0));
            p.drawLine(QPointF(2.5, 12.0), QPointF(9.5, 12.0));
            break;
        }
        case Glyph::VolumeOn:
        case Glyph::VolumeMuted: {
            p.scale(w / 16.0, h / 16.0);
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            QPolygonF spk;
            spk << QPointF(2, 6) << QPointF(5, 6) << QPointF(8.5, 3) << QPointF(8.5, 13)
                << QPointF(5, 10) << QPointF(2, 10);
            p.drawPolygon(spk);
            p.setPen(strokePen(1.5));
            p.setBrush(Qt::NoBrush);
            if (glyph == Glyph::VolumeMuted) {
                p.drawLine(QPointF(11.0, 5.5), QPointF(14.5, 10.5));
                p.drawLine(QPointF(14.5, 5.5), QPointF(11.0, 10.5));
            } else {
                p.drawArc(QRectF(9.5 - 2.8, 8.0 - 2.8, 5.6, 5.6), -43 * 16, 86 * 16);
                p.drawArc(QRectF(9.5 - 5.0, 8.0 - 5.0, 10.0, 10.0), -46 * 16, 92 * 16);
            }
            break;
        }
    }

    return pm;
}

QIcon makeIcon(Glyph glyph, const QSize& size, const QColor& color) {
    return QIcon(renderGlyph(glyph, size, color));
}

QPixmap roundedPixmap(const QPixmap& source, const QSize& size, int radius,
                      const QColor& fallbackBg) {
    QPixmap out(size);
    out.fill(Qt::transparent);

    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size.width(), size.height()), radius, radius);
    p.setClipPath(clip);
    p.fillRect(QRect(QPoint(0, 0), size), fallbackBg);

    if (!source.isNull()) {
        QPixmap scaled =
            source.scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int x = (size.width() - scaled.width()) / 2;
        const int y = (size.height() - scaled.height()) / 2;
        p.drawPixmap(x, y, scaled);
    }

    return out;
}

}  // namespace sppoti::app::icons
