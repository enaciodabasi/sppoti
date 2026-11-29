#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QSize>

namespace sppoti::app::icons {

enum class Glyph {
    BrandLogo,
    Home,
    Search,
    Back,
    Forward,
    Shuffle,
    Previous,
    Play,
    Pause,
    Next,
    Repeat,
    Lyrics,
    Queue,
    VolumeOn,
    VolumeMuted,
};

QPixmap renderGlyph(Glyph glyph, const QSize& size, const QColor& color, qreal dpr = 2.0);
QIcon makeIcon(Glyph glyph, const QSize& size, const QColor& color);
QPixmap roundedPixmap(const QPixmap& source, const QSize& size, int radius,
                      const QColor& fallbackBg);

}  // namespace sppoti::app::icons
