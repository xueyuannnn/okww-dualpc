#pragma once
#include <QPainter>
#include <QRectF>
#include <algorithm>

namespace okww::art {
inline QRectF contain(const QSizeF &original,const QRectF &bounds,bool bottom=false){
    if(original.isEmpty()||bounds.isEmpty())return {};
    const qreal scale=std::min(bounds.width()/original.width(),bounds.height()/original.height());
    const QSizeF size=original*scale;
    return {QPointF(bounds.center().x()-size.width()/2,
                    bottom?bounds.bottom()-size.height():bounds.center().y()-size.height()/2),size};
}
inline QRectF stageCard(const QRect &cell){
    return contain(QSizeF(3,4),QRectF(cell).adjusted(1,1,-1,-1));
}
inline QRectF paintContained(QPainter &p,const QPixmap &figure,const QRectF &bounds,bool bottom=false) {
    if(figure.isNull())return {};
    const auto target=contain(QSizeF(figure.size()),bounds,bottom);
    if(!target.isEmpty()){
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform,true);
        p.drawPixmap(target,figure,QRectF(figure.rect()));
        p.restore();
    }
    return target;
}
} // namespace okww::art
