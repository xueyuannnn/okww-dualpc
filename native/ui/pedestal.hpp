#pragma once
#include "role_archive.hpp"
#include "portrait_fit.hpp"
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QStyledItemDelegate>

namespace okww::aurora {
// Only full-figure assets are admitted for the large stage. Compact chips
// and timeline labels continue using their designated square icons.
inline QPixmap theatreArt(const QWidget *control,const QString &id){
    if(auto source=art::Archive::of(control))return source->figure(id);
    return {};
}
inline void paintPedestal(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &idx){
    const bool on=o.state&QStyle::State_Selected,hover=o.state&QStyle::State_MouseOver;
    const QRectF r=art::stageCard(o.rect);const auto h=r.height(),w=r.width();
    if(r.isEmpty())return;
    const auto x=r.center().x(),foot=r.bottom()-qBound(21.,h*.157,29.);
    const qreal rx=std::min(w*.448,84.),ry=std::min(h*.066,13.);
    const QColor tones[]={QColor("#52d9ff"),QColor("#c18aff"),QColor("#ffda7a")};
    QColor c=tones[idx.row()%3];
    const auto id=idx.data(Qt::UserRole+1).toString();
    if(id=="Camellya")c=QColor("#ff798c");
    auto a=[c](int alpha){auto color=c;color.setAlpha(alpha);return color;};
    p->save();p->setClipRect(r);p->setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    // Atmospheric cone and far horizon.
    QRadialGradient halo(QPointF(x,foot),qMax(rx*1.48,h*.83));
    halo.setColorAt(0,a(on?127:91));halo.setColorAt(.63,a(on?40:23));halo.setColorAt(1,a(0));
    p->fillRect(r,halo);
    QLinearGradient light(x,foot,x,r.top()+3);
    light.setColorAt(0,a(59));light.setColorAt(.42,a(on?42:24));light.setColorAt(1,a(0));
    p->setBrush(light);p->setPen(Qt::NoPen);
    p->drawPolygon(QPolygonF{{x-rx*.66,foot},{x-rx*1.05,r.top()+1},{x+rx*1.05,r.top()+1},{x+rx*.66,foot}});
    auto orbit=QRectF(x-rx*1.08,foot-ry*1.3,rx*2.16,ry*2.6);
    p->setBrush(Qt::NoBrush);p->setPen(QPen(a(94),1));p->drawEllipse(orbit);
    p->drawArc(orbit.adjusted(3,3,-3,-3),185*16,132*16);
    p->setPen(QPen(a(128),1.2));p->drawArc(orbit.adjusted(-1,-3,1,3),237*16,60*16);
    p->setBrush(a(34));p->setPen(QPen(a(on?240:210),1.5));p->drawEllipse(QPointF(x,foot),rx*.91,ry*.94);
    p->setPen(QPen(a(218),1.15));p->drawEllipse(QPointF(x,foot-2),rx*.78,ry*.71);
    for(int n=0;n<21;n++){
        const double dx=(((31*n+idx.row()*9)%59)/58.-.5)*rx*1.9;
        const double y=foot-(21+n*17)%73*h/104.;
        p->setPen(QPen(a(46+n%4*31),n%3==0?1.6:.8));
        p->drawLine(QPointF(x+dx,y),QPointF(x+dx,y+1+n%3));
    }
    const auto figure=theatreArt(o.widget,id);
    if(!figure.isNull()){
        art::paintContained(*p,figure,QRectF(r.left()+3,r.top()+4,w-6,foot-r.top()-4),true);
    }else if(!id.isEmpty()){
        p->setPen(QColor("#c4c6e1"));
        p->drawText(r.adjusted(5,8,-5,-23),Qt::AlignCenter,"立绘待同步");
    }else{
        p->setPen(QPen(a(165),1.25));p->setBrush(a(13));
        auto at=QPointF(x,r.top()+h*.4);const auto radius=qMin(22.,w*.25);p->drawEllipse(at,radius,radius);
        p->drawLine(at+QPointF(-9,0),at+QPointF(9,0));p->drawLine(at+QPointF(0,-9),at+QPointF(0,9));
    }
    const auto draw=[&](const QString &s,double y,int size,QColor ink,bool bold) {
        auto font=o.font;font.setPixelSize(size);font.setBold(bold);p->setFont(font);
        const auto body=p->fontMetrics().elidedText(s,Qt::ElideRight,int(w-6));
        const auto bounds=QRectF(r.left(),y,w,size+6);
        p->setPen(QColor(0,0,0,205));p->drawText(bounds.translated(0,1),Qt::AlignCenter,body);
        p->setPen(ink);p->drawText(bounds,Qt::AlignCenter,body);
    };
    const QString tag=idx.data(Qt::UserRole+2).toString();
    auto small=o.font;small.setPixelSize(h>=150?11:10);small.setBold(true);p->setFont(small);
    p->setBrush(a(30));p->setPen(QPen(a(104),.8));
    const QRectF sign(r.left()+8,r.top()+8,20,20);
    p->drawRoundedRect(sign,6,6);p->setPen(c.lighter(132));p->drawText(sign,Qt::AlignCenter,QString::number(idx.row()+1));
    if(!tag.isEmpty()&&w>115){
        p->setPen(c.lighter(140));
        p->drawText(QRectF(sign.left()-6,sign.bottom()+2,33,17),Qt::AlignCenter,tag);
    }
    draw(idx.data().toString(),foot+2,h>=150?15:13,QColor("#fffaff"),true);
    if(on||hover){
        auto box=r.adjusted(3,3,-3,-3);
        if(on){
            auto badge=QRectF(box.right()-24,box.top()+5,18,18);
            p->setPen(Qt::NoPen);p->setBrush(c);p->drawEllipse(badge);
            p->setPen(QPen(QColor("#161c35"),1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            const auto center=badge.center();
            p->drawPolyline(QPolygonF{center+QPointF(-4,0),center+QPointF(-1,3),center+QPointF(4,-3)});
        }
        auto f=QRectF(x-rx*.54,r.bottom()-2,rx*1.08,2);
        QLinearGradient beam(f.topLeft(),f.topRight());beam.setColorAt(0,a(0));beam.setColorAt(.5,a(245));beam.setColorAt(1,a(0));p->fillRect(f,beam);
    }
    p->restore();
}
} // namespace okww::aurora
