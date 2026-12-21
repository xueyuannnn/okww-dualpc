#pragma once
#include <QAbstractItemView>
#include <QComboBox>
#include <QScreen>
#include <algorithm>

namespace okww::classic {
inline void configureComboPopup(QComboBox &combo) {
    combo.setMaxVisibleItems(8);
    combo.view()->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    combo.view()->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    combo.view()->setTextElideMode(Qt::ElideRight);
}
inline void prepareComboPopup(QComboBox &combo) {
    for (int i = 0; i < combo.count(); ++i)
        if (combo.itemData(i, Qt::ToolTipRole).toString().isEmpty())
            combo.setItemData(i, combo.itemText(i), Qt::ToolTipRole);
}
inline void positionComboPopup(QComboBox &combo) {
    auto popup = combo.view()->window();
    if (!popup || popup == combo.window() || !popup->isVisible())
        return;
    const auto bounds = combo.screen()->availableGeometry().adjusted(6, 6, -6, -6);
    const auto anchor = combo.mapToGlobal(QPoint(0, combo.height() + 4));
    int rowHeight = 32;
    for (int i = 0; i < combo.count(); ++i)
        rowHeight = std::max(rowHeight, combo.view()->sizeHintForRow(i));
    int popupHeight = std::min(combo.count(), combo.maxVisibleItems()) * rowHeight + 12;
    const int below = bounds.bottom() - anchor.y() + 1;
    if (below >= rowHeight + 12)
        popupHeight = std::min(popupHeight, below);
    else
        popupHeight = std::min(popupHeight, bounds.height());
    const int popupWidth = std::min(bounds.width(), std::max(combo.width(),
        std::min(560, combo.view()->sizeHintForColumn(combo.modelColumn()) + 40)));
    const int x = std::clamp(anchor.x(), bounds.left(), bounds.right() - popupWidth + 1);
    // Keep item order fixed and use the available space beneath this field.
    // A field on the very last screen row has no space for a readable option;
    // only there use the nearest on-screen position for accessibility.
    const int y = below >= rowHeight + 12 ? anchor.y()
        : std::clamp(anchor.y(), bounds.top(), bounds.bottom() - popupHeight + 1);
    popup->setGeometry(x, y, popupWidth, popupHeight);
    combo.view()->scrollToTop();
}
// The standalone seasonal picker links no application UI object files.
class PopupComboBox final : public QComboBox {
public:
    explicit PopupComboBox(QWidget *parent=nullptr):QComboBox(parent){configureComboPopup(*this);}
    void showPopup() override {
        if (!count()) return;
        prepareComboPopup(*this);
        QComboBox::showPopup();
        positionComboPopup(*this);
    }
};
} // namespace okww::classic
