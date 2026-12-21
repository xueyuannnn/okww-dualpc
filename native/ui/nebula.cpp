#include "control_theme.hpp"
#include "nebula.hpp"
#include <QMouseEvent>
#include <QApplication>
#include <QBoxLayout>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QTableWidget>
#include <QScrollArea>
#include <algorithm>

namespace okww::aurora {
namespace {
QColor tone(QColor value,int alpha){value.setAlpha(alpha);return value;}
void glow(QPainter &p,QPointF at,qreal radius,QColor color) {
    QRadialGradient g(at,radius);
    g.setColorAt(0,color);g.setColorAt(1,tone(color,0));
    p.fillRect(QRectF(at-QPointF(radius,radius),QSizeF(radius*2,radius*2)),g);
}
void setFace(QPainter &p,int size,int weight=400){
    auto f=p.font(); f.setPixelSize(size);f.setWeight(QFont::Weight(weight));p.setFont(f);
}
void capsule(QPainter &p,QRectF bounds,QColor ink,QColor fill) {
    p.setBrush(fill);p.setPen(QPen(ink,1));
    p.drawRoundedRect(bounds,bounds.height()*.45,bounds.height()*.45);
}
}
QPixmap emblem(int extent) {
    static const auto source=[] {
        QImage src(":/classic-ui/nebula-emblem.png");
        auto img=src.convertToFormat(QImage::Format_ARGB32);
        for(int y=0;y<img.height();++y){
            auto pixels=reinterpret_cast<QRgb*>(img.scanLine(y));
            for(int x=0;x<img.width();++x){
                const auto c=pixels[x]; auto a=std::clamp((qBlue(c)-59)*4,0,255);
                const int sparkle=std::clamp((qGreen(c)-100)*2,0,185);
                pixels[x]=qRgba(std::clamp(193+sparkle,0,255),std::clamp(85+sparkle,0,255),255,a);
            }
        }
        return QPixmap::fromImage(img);
    }();
    return source.scaled(extent,extent,Qt::KeepAspectRatio,Qt::SmoothTransformation);
}
void NebulaRoot::paintEvent(QPaintEvent *) {
    QPainter p(this);
    if(palette().window().color().lightness()>=128){p.fillRect(rect(),palette().window());return;}
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const int w=width(),h=height();
    const auto scene=property("scene").toString();
    const bool tower=scene=="endgame" && property("quietHeader").toBool();
    const bool hero=(scene=="teamHub"||scene=="about") && h>=870;
    QLinearGradient plane(0,0,w,h);
    plane.setColorAt(0,QColor("#101522")); plane.setColorAt(.32,QColor("#0e121f"));
    plane.setColorAt(.76,QColor("#0b0f1c")); plane.setColorAt(1,QColor("#141527"));
    p.fillRect(rect(),plane);
    glow(p,QPointF(.2*w,h+42),.34*w,QColor(116,66,206,72));
    glow(p,QPointF(.78*w,h+70),.32*w,QColor(70,59,155,68));
    glow(p,QPointF(w-55,h*.55),.27*w,QColor(45,50,113,56));
    glow(p,QPointF(w*.69,25),w*.31,QColor(93,66,175,31));
    if(!tower){
        // Feather each art layer into the underlying plane rather than painting
        // opaque rectangular gradients over it. Preserve full-strength artwork
        // at the face and soften the part behind the titlebar controls.
        static const auto feather=[](QString path,bool crown,int bottom){
            QPixmap img(path);if(img.isNull())return img;
            QPixmap layer(img.size());layer.fill(Qt::transparent);QPainter painter(&layer);
            painter.drawPixmap(0,0,img);painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QLinearGradient sides(0,0,img.width(),0);sides.setColorAt(0,Qt::transparent);
            sides.setColorAt(crown?.27:.37,Qt::black);
            if(crown){sides.setColorAt(.8,Qt::black);sides.setColorAt(1,Qt::transparent);}
            else sides.setColorAt(1,Qt::black);
            painter.fillRect(layer.rect(),sides);
            if(!crown){
                QLinearGradient fade(0,0,0,bottom);
                fade.setColorAt(0,Qt::black);fade.setColorAt(.62,Qt::black);fade.setColorAt(1,Qt::transparent);
                painter.fillRect(layer.rect(),fade);
            }
            painter.end();return layer;
        };
        static const QPixmap sky=feather(":/classic-ui/nebula-sky.png",false,98);
        static const QPixmap fullSky=feather(":/classic-ui/nebula-sky.png",false,150);
        static const QPixmap crown=feather(":/classic-ui/nebula-crown.png",true,60);
        static const QPixmap mist=crown.scaled(52,9,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        const auto k=std::clamp(w/1600.,.76,1.17);
        const int span=qRound(k*744);
        const auto x=w-span;
        const int y=61;
        const auto &art=hero?fullSky:sky;
        p.setOpacity(.98);p.drawPixmap(QRectF(x,y,span,hero?150.:141.),art,QRectF(art.rect()));
        const QRectF face(w-562*k,0,345*k,y);
        const bool sharp=hero||scene=="deviceHub"||scene=="axis"||scene=="settings";
        p.setOpacity(sharp?.98:.68);p.drawPixmap(face,sharp?crown:mist,sharp?QRectF(crown.rect()):QRectF(mist.rect()));
        p.setOpacity(1.);
        glow(p,QPointF(w-367*k,92),190*k,QColor(134,96,209,29));
    }
    p.setPen(QColor("#35394e"));p.drawRect(rect().adjusted(0,0,-1,-1));
}
void fitPage(QWidget *page,int, int h) {
    if(!page)return;
    const auto scene=page->objectName();
    if(auto area=qobject_cast<QScrollArea*>(page))page=area->widget();
    if(!page||!page->layout())return;
    const auto title=page->findChild<QWidget*>("workspaceBanner",Qt::FindDirectChildrenOnly);
    if(!title)return;
    if(scene=="endgame")if(auto rail=page->findChild<QWidget*>("towerRail",Qt::FindDirectChildrenOnly))
        rail->hide();
    // Settings uses one invariant horizontal header. Only the columns
    // beneath it can scroll; changing page or theme must not move the rail.
    const bool settings=scene=="settings"||scene=="logs"||scene=="about";
    const int next=h<825?66:settings?82:scene=="teamHub"?94:82;
    if(title->minimumHeight()!=next) title->setFixedHeight(next);
}
void BattleCard::paintEvent(QPaintEvent *) {
    const bool dark=controls::dark();
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    const bool on=isChecked(),dense=width()<182,tight=height()<62;
    const auto bounds=QRectF(rect()).adjusted(1,1,-1,-1);
    p.setPen(Qt::NoPen);
    p.setBrush(controls::plate(*this,on));
    p.drawRoundedRect(bounds,9,9);
    p.setBrush(QColor(on?(dark?"#6948bd":controls::day().accent):dark?"#535e79":controls::day().indicator));
    const auto midpoint=int(height()/2);
    const QPointF radio(dense?14:21,midpoint-(tight?9:10));
    p.drawEllipse(radio,7.,7.);
    if(on){
        p.setPen(QPen(Qt::white,1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{radio+QPointF(-3,0),radio+QPointF(-1,2),radio+QPointF(3,-2)});
    }
    const auto lines=text().split('\n');
    const int tx=dense?26:39;
    auto row=[&](QString s,int x,int y,int width,int sz,QColor c,bool bold){
        p.setPen(isEnabled()?c:QColor(dark?"#a7b0c6":controls::day().disabledInk));setFace(p,sz,bold?600:400);
        p.drawText(QRect(x,y,width,21),Qt::AlignLeft|Qt::AlignVCenter,p.fontMetrics().elidedText(s,Qt::ElideRight,width));
    };
    auto heading = lines.value(0);
    const int labelWidth = width() - tx - 6;
    const int titleSize = dense ? 13 : 15;
    setFace(p, titleSize, 600);
    if (heading == "按 F 开启战斗" && p.fontMetrics().horizontalAdvance(heading) > labelWidth)
        heading = "按 F 开战";
    row(heading,tx,midpoint-21,labelWidth,titleSize,QColor(dark?"#f4f5ff":controls::day().ink),true);
    if(on&&width()>=146&&width()<186&&height()>=64){
        capsule(p,QRectF(width()-42,2,39,15),QColor(dark?"#6846bf":controls::day().accent),QColor(dark?"#6846bf":controls::day().accent));
        row("已启用",width()-37,-1,36,10,Qt::white,true);
    }
    if(on&&width()>=186){
        capsule(p,QRectF(width()-55,midpoint-21,44,19),QColor(dark?"#6846bf":controls::day().accent),QColor(dark?"#6846bf":controls::day().accent));
        row("已启用",width()-50,midpoint-22,41,11,Qt::white,true);
    }
    const QColor caption = dark ? QColor(on ? "#ffffff" : "#d8dded") : QColor(on ? controls::day().onTint : controls::day().muted);
    if(lines.size()==2)row(lines.last(),dense?9:tx,midpoint+1,width()-(dense?16:tx+8),12,caption,false);
    else if(lines.size()>2){
        row(lines[1]+" "+lines[2],dense?9:tx,midpoint+1,width()-(dense?16:tx+8),12,caption,false);
    }
}
void TextSwitch::paintEvent(QPaintEvent *){
    const bool dark=controls::dark();
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    setFace(p,14);p.setPen(QColor(isEnabled()?(dark?"#ebecf6":controls::day().ink):(dark?"#a9b0c3":controls::day().disabledInk)));p.drawText(rect().adjusted(0,0,-48,0),Qt::AlignLeft|Qt::AlignVCenter,text());
    auto bar=QRectF(width()-41,(height()-20)*.5,39,20);auto active=isChecked();
    auto track=QColor(!isEnabled()?(dark?"#505978":controls::day().indicator):active?(dark?"#6c47c5":controls::day().accent):dark?"#4f5d78":controls::day().muted);
    if(isEnabled()&&(underMouse()||hasFocus()))track=dark?track.lighter(112):track.darker(112);
    p.setPen(Qt::NoPen);p.setBrush(track);p.drawRoundedRect(bar,10,10);
    p.setPen(Qt::NoPen);p.setBrush(QColor(dark?"#f4f5ff":"#ffffff"));p.drawEllipse(QPointF(bar.left()+(active?29:10),bar.center().y()),7.8,7.8);
}
bool DockDelegate::editorEvent(QEvent *event,QAbstractItemModel *model,const QStyleOptionViewItem &opt,const QModelIndex &idx){
    const auto type=event->type();
    if(idx.column()!=5||opt.rect.width()<=150||
       !idx.data().toString().contains("等待")||
       (type!=QEvent::MouseButtonPress&&type!=QEvent::MouseButtonRelease&&type!=QEvent::MouseButtonDblClick))
        return QStyledItemDelegate::editorEvent(event,model,opt,idx);
    const auto mouse=static_cast<QMouseEvent*>(event);
    if(mouse->button()!=Qt::LeftButton)return false;
    // Use the coordinates of the actual event in the viewport. A later global
    // cursor sample can already be on another row (touch or mixed-DPI screens).
    for(int k=0;k<2;++k){
        const auto zone=QRect(opt.rect.right()-65+32*k,opt.rect.center().y()-12,26,24);
        if(!zone.contains(mouse->position().toPoint()))continue;
        if(type==QEvent::MouseButtonRelease&&activate&&model->property("reorder").toBool()&&
           (k?idx.row()+1<model->rowCount():idx.row()>0))activate(idx.row(),k);
        return true;
    }
    return false;
}
void DockDelegate::paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &idx)const{
    const bool night=controls::dark();
    const auto r=o.rect;
    const int col=idx.column();
    const auto text=idx.data().toString();
    const bool on=(o.state&QStyle::State_Selected)||idx.data(Qt::BackgroundRole).value<QBrush>().style()!=Qt::NoBrush;
    const bool hover=o.state&QStyle::State_MouseOver;
    p->save();p->setClipRect(r);p->setRenderHint(QPainter::Antialiasing);
    if(on||hover){
        auto fill=r.adjusted(col==0?1:0,2,col==5?-1:0,-2);
        p->fillRect(fill,QColor(night?(on?"#393461":"#2a3049"):(on?controls::day().tint:controls::day().surface)));
        if(col==0)p->fillRect(QRect(fill.left(),fill.top(),3,fill.height()),QColor(night?"#a477ff":controls::day().accent));
    }
    const int cy=r.center().y();int x=r.left()+10;
    setFace(*p,13,col==1?600:400);
    p->setPen(QColor(night?(col==1?"#f2f3ff":"#cdd1e2"):(col==1?controls::day().ink:controls::day().muted)));
    if(col==0){
        p->setPen(Qt::NoPen);p->setBrush(QColor("#858baa"));
        for(int i=-1;i<2;++i)for(int j=0;j<2;++j)p->drawEllipse(QPointF(x+j*5,cy+i*5),1.15,1.15);
        x+=26;p->setPen(QColor(night?"#dfddf5":controls::day().ink));
    }
    if(col==2){
        auto ink=QColor(text=="高难副本"?"#c8a9ff":text=="日常"?"#a3f3d6":text=="脚本"?"#a6d7ff":text=="声骸合成"?"#ffe1a9":"#cbd5e9");
        if(!night)ink=ink.darker(250);
        setFace(*p,12,500);
        auto w=p->fontMetrics().horizontalAdvance(text)+17;
        capsule(*p,QRectF(x,cy-10,w,20),tone(ink,40),tone(ink,30));p->setPen(ink);
        p->drawText(QRect(x,cy-11,w,22),Qt::AlignCenter,text);
    } else if(col==5){
        auto c=idx.data(Qt::ForegroundRole).value<QBrush>().color();
        if(text.contains("等待"))c=QColor("#c6ccde");
        if(text.contains("停用"))c=QColor("#939ab0");
        if(!night&&c.lightness()>120)c=c.darker(245);
        const auto w=std::min(r.width()-15,p->fontMetrics().horizontalAdvance(text)+33);
        capsule(*p,QRectF(x,cy-10,w,21),tone(c,40),tone(c,25));
        p->setPen(Qt::NoPen);p->setBrush(c);p->drawEllipse(QPointF(x+11,cy),3.,3.);
        p->setPen(c);p->drawText(QRect(x+20,cy-11,w-20,22),Qt::AlignLeft|Qt::AlignVCenter,text);
        const auto model=idx.model();
        if(text.contains("等待")&&r.width()>150){
            for(int k=0;k<2;++k){
                const auto cell=QRectF(r.right()-65+32*k,cy-12,26,24);
                const auto enabled=model->property("reorder").toBool()&&(k?idx.row()+1<model->rowCount():idx.row()>0);
                p->setBrush(QColor(night?"#2c354d":controls::day().hover));p->setPen(Qt::NoPen);p->drawRoundedRect(cell,5,5);
                p->setPen(QPen(QColor(night?(enabled?"#d3d7e6":"#62667a"):(enabled?controls::day().ink:controls::day().disabledInk)),1.4,Qt::SolidLine,Qt::RoundCap));
                auto center=cell.center();
                const int s=k?-1:1;
                p->drawPolyline(QPolygonF{center+QPointF(-4,2*s),center+QPointF(0,-2*s),center+QPointF(4,2*s)});
            }
        }
        if(text.endsWith('%')&&r.width()>w+60) {
            bool ok=false;int pct=text.section(' ',-1).chopped(1).toInt(&ok);
            if(ok){
                auto bar=QRectF(x+w+11,cy-3,r.width()-w-36,6);p->setPen(Qt::NoPen);
                p->setBrush(QColor("#4b456d"));p->drawRoundedRect(bar,3,3);
                bar.setWidth(bar.width()*std::clamp(pct/100.,0.,1.));p->setBrush(QColor("#ae8aff"));p->drawRoundedRect(bar,3,3);
            }
        }
    }else {
        p->drawText(QRect(x,r.top(),r.right()-x-5,r.height()),Qt::AlignLeft|Qt::AlignVCenter,p->fontMetrics().elidedText(text,Qt::ElideRight,r.right()-x-5));
    }
    p->restore();
}
} // namespace okww::aurora
