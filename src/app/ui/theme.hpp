#pragma once

#include <QColor>
#include <QString>

class QApplication;

namespace sppoti::app::theme {

inline const QColor kBackground{0x12, 0x12, 0x12};
inline const QColor kSurface{0x18, 0x18, 0x18};
inline const QColor kSurfaceElevated{0x24, 0x24, 0x24};
inline const QColor kSurfaceHover{0x28, 0x28, 0x28};
inline const QColor kBorder{0x28, 0x28, 0x28};
inline const QColor kAccent{0x1D, 0xB9, 0x54};
inline const QColor kTextPrimary{0xFF, 0xFF, 0xFF};
inline const QColor kTextSecondary{0xB3, 0xB3, 0xB3};
inline const QColor kTextMuted{0x72, 0x72, 0x72};
inline const QColor kError{0xE2, 0x21, 0x34};

inline constexpr int kSidebarWidth = 200;
inline constexpr int kQueueWidth = 250;
inline constexpr int kNowPlayingHeight = 80;
inline constexpr int kTrackRowHeight = 52;
inline constexpr int kRadius = 4;

QString formatDurationMs(int ms);
void applyDarkTheme(QApplication& app);

}  // namespace sppoti::app::theme
