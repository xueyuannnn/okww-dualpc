#pragma once
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QWidget>
#include <functional>

namespace okww::aurora {
// One art plane for the frameless window. All text, controls and state live above it.
class NebulaRoot final : public QWidget {
  protected:
    void paintEvent(QPaintEvent *) override;
};
class Banner final : public QWidget {
  public:
    explicit Banner(QWidget *parent=nullptr) : QWidget(parent) {
        setFixedHeight(82);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    }
};
void fitPage(QWidget *page,int width,int height);
QPixmap emblem(int extent);
class BattleCard final : public QPushButton {
  public:
    explicit BattleCard(const QString &text) : QPushButton(text) {
        setCheckable(true);setMouseTracking(true);
        setAccessibleName(QString(text).replace('\n',' '));
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
    QSize sizeHint() const override {return {134,66};}
    QSize minimumSizeHint() const override {return {80,48};}
  protected:
    void paintEvent(QPaintEvent *) override;
};
class TextSwitch final : public QCheckBox {
  public:
    explicit TextSwitch(const QString &text) : QCheckBox(text) {
        setCursor(Qt::PointingHandCursor); setMinimumHeight(24);
    }
    QSize sizeHint() const override {return {QCheckBox::sizeHint().width()+32,26};}
  protected:
    void paintEvent(QPaintEvent *) override;
    bool hitButton(const QPoint &pt)const override{return rect().contains(pt);}
};
class DockDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<void(int,int)> activate;
    bool editorEvent(QEvent *,QAbstractItemModel *,const QStyleOptionViewItem &,const QModelIndex &) override;
    void paint(QPainter*, const QStyleOptionViewItem&,const QModelIndex&) const override;
};
} // namespace okww::aurora
