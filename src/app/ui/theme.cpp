#include "app/ui/theme.hpp"

#include <QApplication>
#include <QPalette>

namespace sppoti::app::theme {

QString formatDurationMs(int ms) {
    if (ms <= 0) return QStringLiteral("0:00");
    const int s = ms / 1000;
    const int m = s / 60;
    const int rem = s % 60;
    return QStringLiteral("%1:%2").arg(m).arg(rem, 2, 10, QLatin1Char('0'));
}

void applyDarkTheme(QApplication& app) {
    QPalette pal;
    pal.setColor(QPalette::Window, kBackground);
    pal.setColor(QPalette::WindowText, kTextPrimary);
    pal.setColor(QPalette::Base, kSurface);
    pal.setColor(QPalette::AlternateBase, kSurfaceElevated);
    pal.setColor(QPalette::ToolTipBase, kSurfaceElevated);
    pal.setColor(QPalette::ToolTipText, kTextPrimary);
    pal.setColor(QPalette::Text, kTextPrimary);
    pal.setColor(QPalette::Button, kSurfaceElevated);
    pal.setColor(QPalette::ButtonText, kTextPrimary);
    pal.setColor(QPalette::BrightText, kTextPrimary);
    pal.setColor(QPalette::Highlight, kAccent);
    pal.setColor(QPalette::HighlightedText, QColor(0, 0, 0));
    pal.setColor(QPalette::PlaceholderText, kTextMuted);
    app.setPalette(pal);

    app.setStyleSheet(QStringLiteral(R"(
        QWidget {
            color: #FFFFFF;
            font-family: "Inter", "Noto Sans", "DejaVu Sans", sans-serif;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 8px;
            margin: 0px;
        }
        QScrollBar::handle:vertical {
            background: #404040;
            border-radius: 4px;
            min-height: 24px;
        }
        QScrollBar::handle:vertical:hover {
            background: #5A5A5A;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
            background: none;
            height: 0px;
        }
        QScrollBar:horizontal {
            background: transparent;
            height: 8px;
            margin: 0px;
        }
        QScrollBar::handle:horizontal {
            background: #404040;
            border-radius: 4px;
            min-width: 24px;
        }
        QScrollBar::handle:horizontal:hover {
            background: #5A5A5A;
        }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal,
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
            background: none;
            width: 0px;
        }
        QMenu {
            background-color: #242424;
            color: #FFFFFF;
            border: 1px solid #383838;
            border-radius: 6px;
            padding: 4px;
        }
        QMenu::item {
            padding: 6px 18px;
            border-radius: 4px;
            font-size: 12px;
        }
        QMenu::item:selected {
            background-color: #383838;
        }
        QMenu::separator {
            height: 1px;
            background: #383838;
            margin: 4px 8px;
        }
    )"));
}

}  // namespace sppoti::app::theme
