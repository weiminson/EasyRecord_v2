#include "Theme.h"

#include <QApplication>
#include <QPalette>

namespace er {

void applyTheme(QApplication& app) {
    app.setStyle(QStringLiteral("Fusion"));

    QPalette pal;
    const QColor bg(QStringLiteral("#1a1c1e"));
    const QColor panel(QStringLiteral("#24272b"));
    const QColor alt(QStringLiteral("#2c3036"));
    const QColor text(QStringLiteral("#f0ebe3"));
    const QColor muted(QStringLiteral("#9a948a"));
    const QColor accent(QStringLiteral("#e8a04a"));
    pal.setColor(QPalette::Window, bg);
    pal.setColor(QPalette::WindowText, text);
    pal.setColor(QPalette::Base, alt);
    pal.setColor(QPalette::AlternateBase, panel);
    pal.setColor(QPalette::Text, text);
    pal.setColor(QPalette::Button, alt);
    pal.setColor(QPalette::ButtonText, text);
    pal.setColor(QPalette::Highlight, accent);
    pal.setColor(QPalette::HighlightedText, bg);
    pal.setColor(QPalette::PlaceholderText, muted);
    pal.setColor(QPalette::ToolTipBase, panel);
    pal.setColor(QPalette::ToolTipText, text);
    app.setPalette(pal);

    app.setStyleSheet(QStringLiteral(R"(
        QMainWindow, QDialog, QMenuBar, QMenu {
            background: #1a1c1e;
            color: #f0ebe3;
        }
        QMenuBar::item:selected, QMenu::item:selected { background: #3a3f46; }
        QMenu { border: 1px solid #3a3f46; }
        QLabel { background: transparent; color: #f0ebe3; }
        QLabel#muted, QLabel#status { color: #9a948a; }
        QLabel#title { font-size: 26px; font-weight: 600; }
        QLabel#subtitle { color: #9a948a; font-size: 13px; }
        QFrame#panel {
            background: #24272b;
            border: 1px solid #3a3f46;
            border-radius: 8px;
        }
        QPushButton {
            background: #2c3036;
            color: #f0ebe3;
            border: none;
            border-radius: 8px;
            padding: 6px 10px;
            font-size: 13px;
        }
        QPushButton:hover { background: #3a3f46; }
        QPushButton:disabled { color: #6e6a64; background: #2a2d31; }
        QPushButton#accent {
            background: #e8a04a;
            color: #1a1c1e;
            font-weight: 600;
            font-size: 17px;
            border-radius: 8px;
        }
        QPushButton#accent:hover { background: #f0b45e; }
        QPushButton#accent:disabled { background: #6a5430; color: #1a1c1e; }
        QPushButton#save {
            background: #e8a04a;
            color: #1a1c1e;
            font-weight: 600;
            font-size: 14px;
            border-radius: 8px;
        }
        QPushButton#save:hover { background: #f0b45e; }
        QPushButton#tiny { font-size: 12px; border-radius: 6px; padding: 2px 6px; }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
            background: #2c3036;
            color: #f0ebe3;
            border: 1px solid #3a3f46;
            border-radius: 6px;
            padding: 4px 8px;
            selection-background-color: #e8a04a;
            selection-color: #1a1c1e;
        }
        QComboBox QAbstractItemView {
            background: #24272b;
            color: #f0ebe3;
            selection-background-color: #3a3f46;
            border: 1px solid #3a3f46;
        }
        QCheckBox { color: #f0ebe3; spacing: 8px; }
        QCheckBox::indicator { width: 16px; height: 16px; }
        QProgressBar {
            background: #2c3036;
            border: none;
            border-radius: 7px;
            height: 14px;
            text-align: center;
            color: #1a1c1e;
        }
        QProgressBar::chunk { background: #e8a04a; border-radius: 7px; }
        QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }
        QScrollBar:horizontal { height: 8px; background: transparent; }
        QScrollBar::handle:horizontal { background: #3a3f46; border-radius: 4px; }
    )"));
}

}  // namespace er
