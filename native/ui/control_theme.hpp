#pragma once

#include "light_tone.hpp"
#include <QAbstractButton>
#include <QApplication>
#include <QColor>
#include <QPalette>

// QSS and hand-painted controls share these solid surfaces. A state change
// only changes fill / ink: no glow, outline or geometry change on selection.
namespace okww::controls {
inline bool dark() { return QApplication::palette().window().color().lightness()<128; }
inline QColor plate(const QAbstractButton &button, bool selected=false) {
    const bool night=dark();
    const auto &d=day();
    const bool hot=button.underMouse() || (button.hasFocus() && button.testAttribute(Qt::WA_KeyboardFocusChange));
    if (!button.isEnabled()) return QColor(night?"#222b40":d.disabled);
    if (button.isDown()) return QColor(night?"#51369f":d.tintHover);
    if (selected) return QColor(night?(hot?"#7654cf":"#6746be"):(hot?d.tintHover:d.tint));
    return QColor(night?(hot?"#3b4764":"#2c354d"):(hot?d.hover:d.surface));
}

inline QString buttons(bool night) {
    // The same box metrics apply at all weights, so switching theme keeps
    // hit targets stationary. Primary actions use white on a solid accent.
    const auto &d=day();
    auto rules=QStringLiteral(R"qss(
        QPushButton, QToolButton, QTabBar::tab, QRadioButton[themeChoice="true"] {
            background:%1; color:%2; border:0; outline:none; border-radius:7px;
        }
        QPushButton { min-height:18px; padding:7px 12px; }
        QToolButton { padding:5px; }
        QToolButton[teamSegment="true"] { padding:7px 10px; }
        QToolButton[topPage] { padding:7px 15px; font-size:15px; font-weight:500; border-radius:11px; }
        QToolButton#taskSchedule, QToolButton#taskSettings { padding:0; font-size:12px; }
        QPushButton#disclosure { text-align:left; padding:5px 8px; }
        QPushButton[chip="true"] { min-height:0; padding:6px 12px; font-size:12px; }
        QPushButton[compactTask="true"] { min-height:0; min-width:0; padding:1px 8px; font-size:12px; font-weight:500; }
        QToolButton[characterCard="true"] { padding:6px; font-size:12px; }
        QTabBar::tab { padding:6px 12px; margin-right:4px; }
        QTabWidget::pane { border:0; background:transparent; }
        QRadioButton[themeChoice="true"] { padding:5px 8px; spacing:6px; }
        QPushButton:hover:enabled, QToolButton:hover:enabled, QRadioButton[themeChoice="true"]:hover:enabled,
        QPushButton:focus:enabled, QToolButton:focus:enabled, QTabBar::tab:hover { background:%3; }
        QPushButton:checked:enabled, QToolButton:checked:enabled, QRadioButton[themeChoice="true"]:checked,
        QTabBar::tab:selected { background:%4; color:%5; }
        QToolButton:checked:hover:enabled, QPushButton:checked:hover:enabled,
        QToolButton:checked:focus:enabled, QPushButton:checked:focus:enabled { background:%6; }
        QPushButton:pressed:enabled,QToolButton:pressed:enabled { background:%6; color:%5; }
        QToolButton:disabled, QPushButton:disabled, QTabBar::tab:disabled, QRadioButton[themeChoice="true"]:disabled {
            background:%7; color:%8;
        }
        QCheckBox, QRadioButton { spacing:7px; outline:none; }
        QCheckBox::indicator, QRadioButton::indicator {
            width:18px; height:18px; border-radius:5px; border:0; background:%9;
        }
        QRadioButton::indicator { border-radius:9px; }
        QCheckBox::indicator:focus:unchecked, QRadioButton::indicator:focus:unchecked { background:%8; }
        QCheckBox::indicator:checked, QRadioButton::indicator:checked { background:#6948bd; image:url(:/classic-ui/check.png); }
        QCheckBox::indicator:disabled:checked, QRadioButton::indicator:disabled:checked { background:#747c96; }
        QCheckBox:disabled, QRadioButton:disabled { color:%8; }
        QPushButton#primary:enabled, QPushButton[primary="true"]:enabled,
        QPushButton[compactTask="true"][taskActionRole="run"]:enabled {
            background:#6746be; color:#ffffff; font-weight:600;
        }
        QPushButton#primary:enabled:hover, QPushButton[primary="true"]:enabled:hover,
        QPushButton#primary:enabled:focus, QPushButton[primary="true"]:enabled:focus,
        QPushButton[compactTask="true"][taskActionRole="run"]:enabled:hover { background:#7654cf; }
        QPushButton#primary:enabled:pressed, QPushButton[primary="true"]:enabled:pressed { background:#51369f; }
        QToolButton#closeButton:hover { background:#b82d40; color:#ffffff; }
        QFrame#dockSurface QPushButton[dockTitle="true"] { font-size:18px; font-weight:600; }
        QWidget#sectionRail, QWidget#categoriesBar { background:none; border:0; }
        QWidget#sectionRail QToolButton, QWidget#categoriesBar QToolButton {
           font-size:14px; font-weight:500; border-radius:8px; padding:5px 12px;
        }
        QWidget#sectionRail[settingsNav="true"] QToolButton { font-weight:600; padding:0; }
        QWidget#sectionRail[settingsNav="true"] QToolButton:checked { background:#6746be; color:#ffffff; }
        QWidget#severityBar QToolButton { font-size:12px; padding:6px 9px; }
        QToolButton[captureTile="true"] { padding:9px 7px; }
        QWidget#dailyStep QToolButton { border-radius:5px; font-size:16px; padding:0; min-height:16px; }
        QToolButton[planExtra="true"] { padding:2px; font-size:12px; }
        QPushButton[quickAdd="true"] { padding:6px 3px; }
        QFrame#dailyTeamPreview QPushButton { font-size:12px; padding:0 2px; min-height:16px; }
    )qss").arg(night?"#2c354d":d.surface,night?"#f1f4ff":d.ink,night?"#3b4764":d.hover,
             night?"#6746be":d.tint,night?"#ffffff":d.onTint,night?"#7654cf":d.tintHover,
             night?"#222b40":d.disabled,night?"#a4afc9":d.disabledInk,night?"#495775":d.indicator);
    if(!night) {
        rules.replace("#6948bd", d.accent).replace("#6746be",d.accent)
             .replace("#7654cf",d.accentHover).replace("#51369f",d.accentDown);
    }
    rules+=QStringLiteral(R"qss(
        QPushButton[danger="true"]:enabled, QPushButton[taskActionRole="cancel"]:enabled,
        QPushButton[taskActionRole="stop"]:enabled { background:%1; color:%2; }
        QPushButton[danger="true"]:hover:enabled, QPushButton[taskActionRole="cancel"]:hover:enabled,
        QPushButton[taskActionRole="stop"]:hover:enabled { background:%3; }
        QWidget#severityBar QToolButton[severity="1"]:!checked { color:%4; }
        QWidget#severityBar QToolButton[severity="2"]:!checked { color:%5; }
        QWidget#severityBar QToolButton[severity="3"]:!checked { color:%6; }
        QWidget#severityBar QToolButton[severity="4"]:!checked { color:%7; }
        QWidget#severityBar QToolButton[severity="5"]:!checked { color:%8; }
    )qss").arg(night?"#482c40":"#fbe3e8",night?"#ffb9c6":"#932139",night?"#60354b":"#f8ccd6",
               night?"#addcff":"#165e9a",night?"#ffcdad":"#924411",night?"#ffe19c":"#75510b",
               night?"#ffaebc":"#9f2343",night?"#d9baff":"#693da2");
    rules += QStringLiteral(R"qss(
        QComboBox:enabled:hover, QLineEdit:enabled:hover, QAbstractSpinBox:enabled:hover { border-color:%1; }
        QComboBox:enabled:focus, QLineEdit:enabled:focus, QAbstractSpinBox:enabled:focus,
        QPlainTextEdit:enabled:focus { border-color:%2; }
        QComboBox:disabled, QLineEdit:disabled, QAbstractSpinBox:disabled { color:%3; }
    )qss").arg(night?"#7482a3":d.indicator, night?"#b198ff":d.accent, night?"#a4afc9":d.disabledInk);
    return rules;
}
// Secondary windows are also used outside the main window in offline tools.
// Keep their widget rules local, with the same colors and controls.
inline QString panel(const QString &details) {
    const bool night=dark();
    const auto &d=day();
    auto style=QStringLiteral(R"qss(
        QDialog { background:%1; color:%2; }
        QLabel { background:transparent; border:0; font-size:13px; color:%2; }
        QLabel[kind="title"], QLabel[tone="title"], QLabel#buffHeading { font-size:22px; font-weight:700; }
        QLabel[tone="heading"] { font-size:16px; font-weight:650; }
        QLabel[kind="accent"], QLabel[tone="accent"], QLabel#buffKicker { color:%3; }
        QLabel[kind="hint"], QLabel[tone="hint"], QLabel#buffSource { color:%4; font-size:12px; }
        QLabel#buffStatus, QLabel#buffCaption, QLabel#buffEmpty { color:%4; }
        QLabel#buffNotice { color:%5; }
        QFrame#atlasPanel, QFrame#raidCard, QFrame#buffScope, QFrame#buffPlan {
            background:%6; border:1px solid %7; border-radius:12px;
        }
        QScrollArea, QScrollArea>QWidget, QScrollArea>QWidget>QWidget, QStackedWidget,
        QWidget#buffGrid, QListWidget { background:transparent; border:0; outline:0; }
        QLineEdit, QComboBox, QSpinBox {
            background:%8; color:%2; border:1px solid %7; border-radius:7px;
            padding:4px 8px; min-height:21px; font-size:13px;
        }
        QComboBox QAbstractItemView { background:%6; color:%2; selection-background-color:#6746be; selection-color:white; }
        QProgressBar { background:%8; border:0; border-radius:2px; }
        QProgressBar::chunk { background:#7952bf; border-radius:2px; }
        QPushButton#buffApply:enabled, QPushButton#raidApply:enabled,
        QPushButton[seasonal="true"]:enabled, QPushButton[kind="main"]:enabled {
            background:#6746be; color:white; font-weight:600;
        }
        QPushButton#buffApply:enabled:hover, QPushButton#raidApply:enabled:hover,
        QPushButton[seasonal="true"]:enabled:hover, QPushButton[kind="main"]:enabled:hover { background:#7654cf; }
    )qss").arg(night?"#101425":d.bg,night?"#e9eefc":d.ink,night?"#cbb4ff":d.onTint,
               night?"#b5c1df":d.muted,night?"#ffd196":"#8c5113",night?"#1c2438":"#ffffff",
               night?"#3b4663":d.line,night?"#282e48":d.field);
    if(!night) style.replace("#6746be",d.accent).replace("#7654cf",d.accentHover)
                    .replace("#7952bf",d.accent);
    return buttons(night)+style+details;
}
} // namespace okww::controls
