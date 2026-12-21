#include "control_theme.hpp"
#include "aurora.hpp"
#include "pedestal.hpp"
#include "formation_drafts.hpp"
#include "matrix_rail.hpp"
#include "matrix_fields.hpp"
#include "raid_planner.hpp"
#include "seasonal/raid_recommend.hpp"
#include "runtime/endgame_plan.hpp"
#include "tower_floor_strip.hpp"
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QScroller>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QMouseEvent>
#include <QStackedLayout>
#include <algorithm>
#include <climits>

namespace okww {
namespace {
// Presentation metadata comes from the same packaged catalog used by the
// character runtime (role 0/1/2 and element 0..5). No level or rank is inferred.
const QStringList elementNames{"衍射","导电","热熔","冷凝","气动","湮灭"};
const QStringList jobNames{"主 C","副 C","辅助"};
class BattleModeCard final : public QRadioButton {
    QString description_;
    QString glyph_;
  public:
    BattleModeCard(const QString &title, const QString &description, const QString &glyph)
        : QRadioButton(title), description_(description), glyph_(glyph) {
        setAccessibleDescription(description);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumHeight(88);
    }
  protected:
    bool hitButton(const QPoint &position) const override { return rect().contains(position); }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool dark = palette().color(QPalette::Window).lightness() < 128;
        const QRectF box = rect().adjusted(1, 1, -1, -1);
        painter.setBrush(controls::plate(*this,isChecked()));
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(box, 9, 9);

        const qreal shift=height()>=84?8:0;
        const QRectF badge(box.left()+10, box.top()+14+shift, 17, 17);
        painter.setBrush(QColor(isChecked()?(dark?"#6948bd":controls::day().accent):dark?"#515e7b":controls::day().indicator));
        painter.drawEllipse(badge);
        QFont font = painter.font();
        font.setBold(true);
        font.setPixelSize(13);
        painter.setFont(font);
        painter.setPen(QColor(dark ? "#e2d8ff" : controls::day().onTint));
        if(isChecked()){
            auto center=badge.center();
            painter.setPen(QPen(Qt::white,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            painter.drawPolyline(QPolygonF{center+QPointF(-3,0),center+QPointF(-1,2),center+QPointF(3,-2)});
        }
        const QRectF title(box.left()+34, box.top()+10+shift, box.width()-38, 23);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(title, Qt::AlignVCenter, text());
        font.setBold(false);
        font.setPixelSize(11);
        painter.setFont(font);
        painter.setPen(QColor(dark ? "#cfd7ef" : controls::day().muted));
        painter.drawText(box.adjusted(10, 33+shift, -8, -4), Qt::TextWordWrap | Qt::AlignTop | Qt::AlignHCenter, description_);
        if(isChecked()&&box.width()>=139){
            auto marker=QRectF(box.right()-43,height()>=84?box.top()+2:box.bottom()-19,39,15);
            painter.setPen(Qt::NoPen);painter.setBrush(QColor(dark?"#7746c5":controls::day().accent));painter.drawRoundedRect(marker,5,5);
            font.setPixelSize(10);font.setBold(true);painter.setFont(font);painter.setPen(Qt::white);
            painter.drawText(marker,Qt::AlignCenter,"已启用");
        }
    }
};

// The compact selector and wide color keys intentionally share the same
// QComboBox model, including custom/unknown elements in imported catalogs.
class AffinityKey final : public QToolButton {
    int index_;
  public:
    explicit AffinityKey(int index,const QString &name):index_(index){
        setText(name);setCheckable(true);setCursor(Qt::PointingHandCursor);
        setAccessibleName("筛选属性："+name);setToolTip(accessibleName());
        setObjectName("rosterAffinity"+QString::number(index));
        setFixedSize(index>=1&&index<=6?46:38,29);
    }
  protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool dark=palette().window().color().lightness()<128;
        const QRectF r=QRectF(rect()).adjusted(1,1,-1,-1);
        p.setPen(Qt::NoPen);
        p.setBrush(controls::plate(*this,isChecked()));
        p.drawRoundedRect(r,6,6);
        auto area=r;
        if(index_>=1&&index_<=6){
            const QColor ink[]={"#f5d683","#c4a0ff","#ff8d84","#86d4ff","#77ead7","#da95e3"};
            p.save();p.translate(9.,r.center().y());p.rotate((index_-1)*15.);
            p.setPen(Qt::NoPen);p.setBrush(dark?ink[index_-1]:ink[index_-1].darker(140));
            p.drawPolygon(QPolygonF{{0.,-5.},{3.6,0.},{0.,5.},{-3.6,0.}});
            p.setBrush(dark?QColor("#2a2740"):QColor("#e7e9f2"));p.drawEllipse(QPointF(0,0),1.15,1.15);
            p.restore();area.adjust(11,0,0,0);
        }
        auto f=font();f.setPixelSize(12);f.setBold(isChecked());p.setFont(f);
        p.setPen(dark?QColor("#e8e8f9"):QColor(controls::day().ink));p.drawText(area,Qt::AlignCenter,text());
    }
};
class AffinityBar final : public QWidget {
    QComboBox *selector_;
    QWidget *keys_;
  public:
    explicit AffinityBar(QComboBox *selector):selector_(selector),keys_(new QWidget){
        auto row=aurora::row(0);setLayout(row);
        row->addWidget(selector_);row->addWidget(keys_);
        auto keys=aurora::row(3);keys_->setLayout(keys);
        for(int i=0;i<selector_->count();++i){
            auto key=new AffinityKey(i,i==0?"全部":selector_->itemText(i));keys->addWidget(key);
            key->setChecked(i==selector_->currentIndex());
            connect(key,&QToolButton::clicked,this,[this,i,key]{
                selector_->setCurrentIndex(selector_->currentIndex()==i?0:i);
                key->setChecked(selector_->currentIndex()==i);
            });
            connect(selector_,&QComboBox::currentIndexChanged,key,[key,i](int n){key->setChecked(i==n);});
        }
        keys_->hide();
        setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    }
    void adjustForRow(int width){
        const bool wide=width>=keys_->sizeHint().width()+343;
        keys_->setVisible(wide);selector_->setVisible(!wide);
    }
};
class AffinityRow final : public QWidget {
  public:
    AffinityBar *affinities=nullptr;
    QSize minimumSizeHint()const override{return {310,33};}
  protected:
    void resizeEvent(QResizeEvent *event)override{
        QWidget::resizeEvent(event);
        if(affinities)affinities->adjustForRow(width());
    }
};
class SharedFormation final : public QWidget {
    QPushButton *upper_ = nullptr, *lower_ = nullptr;
    int joint() const { return qBound(53,width()/3+3,62); }
    int gap() const { return qBound(18,height()/4,33); }
  public:
    explicit SharedFormation(std::function<void(int)> choose){
        setAccessibleName("上层、下层使用同一份队伍配置");setMinimumHeight(72);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        upper_=new QPushButton("上层",this);lower_=new QPushButton("下层",this);
        for(auto part:{upper_,lower_}){
            part->setProperty("chip",true);
            part->setObjectName(part==upper_?"sharedUpper":"sharedLower");
            part->setAccessibleName("分开配置"+part->text());
            part->setToolTip("当前使用共用队伍。点击启用精细分配，并编辑"+part->text()+"队伍。");
            part->setCursor(Qt::PointingHandCursor);
            connect(part,&QPushButton::clicked,this,[choose,index=part==upper_?1:0]{choose(index);});
        }
    }
  protected:
    void resizeEvent(QResizeEvent *e) override{
        QWidget::resizeEvent(e);
        upper_->setGeometry(2,height()/2-gap()-15,joint()-9,30);
        lower_->setGeometry(2,height()/2+gap()-15,joint()-9,30);
    }
    void paintEvent(QPaintEvent *)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool dark=palette().window().color().lightness()<128;
        const int y=height()/2,mid=joint(),d=gap();
        auto font=p.font();font.setPixelSize(12);p.setFont(font);
        p.setPen(QPen(dark?QColor("#ac82ff"):QColor("#7951be"),1.45));
        p.drawPolyline(QPolygon{{mid-6,y-d},{mid+3,y-d},{mid+3,y+d},{mid-6,y+d}});
        p.drawLine(mid+3,y,mid+11,y);
        p.drawText(QRect(mid+15,0,width()-mid-15,height()),Qt::AlignVCenter|Qt::TextWordWrap,
                   width()>=159?"默认共用队伍":"共用\n队伍");
    }
};

// A single, real grid inside a single viewport. Neither selector navigation nor
// scrolling ever rewrites a party or advances an invisible "page".
class RosterScroll final : public QScrollArea {
    QPropertyAnimation *motion;
  public:
    RosterScroll(){
        setObjectName("endgameRosterScroll");
        setAccessibleName("角色名册 · 上下滚动");
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        setWidgetResizable(true);
        verticalScrollBar()->setSingleStep(24);
        verticalScrollBar()->setAccessibleName("角色名册滚动条");
        motion=new QPropertyAnimation(verticalScrollBar(),"value",this);
        motion->setDuration(155);motion->setEasingCurve(QEasingCurve::OutCubic);
        connect(verticalScrollBar(),&QScrollBar::sliderPressed,motion,&QPropertyAnimation::stop);
        QScroller::grabGesture(viewport(),QScroller::TouchGesture);
    }
    void toTop(){
        motion->stop();QScroller::scroller(viewport())->stop();verticalScrollBar()->setValue(0);
    }
    void wheelEvent(QWheelEvent *e)override{
        auto bar=verticalScrollBar();
        if(!bar->maximum()){e->ignore();return;}
        const auto previous=motion->state()==QAbstractAnimation::Running?motion->endValue().toInt():bar->value();
        motion->stop();
        if(e->pixelDelta().y()){
            bar->setValue(bar->value()-e->pixelDelta().y());e->accept();return;
        }
        const int delta=qRound(e->angleDelta().y()*74.0/120.);
        if(!delta){e->ignore();return;}
        const int target=qBound(0,previous-delta,bar->maximum());
        motion->setStartValue(bar->value());motion->setEndValue(target);motion->start();
        e->accept();
    }
    void keyPressEvent(QKeyEvent *event)override{
        motion->stop();QScrollArea::keyPressEvent(event);
    }
};

class ResponsiveRoster final : public QWidget {
    int shown=-1,cols=0,rowHeight=0;
  public:
    QList<QToolButton*> members;
    std::function<void(QToolButton*)> pick;
    void reflow(int shownCount,int height){
        const int columns=width()>=490?4:3;
        if(shownCount==shown&&height==rowHeight&&columns==cols)return;
        shown=shownCount;rowHeight=height;cols=columns;
        setProperty("columns",cols);setProperty("count",shown);
        auto grid=static_cast<QGridLayout*>(layout());
        for(auto button:members)grid->removeWidget(button);
        for(int i=0;i<4;++i)grid->setColumnStretch(i,i<cols?1:0);
        for(int i=0;i<members.size();++i){
            auto card=members[i];card->setVisible(i<shown);
            if(i<shown){card->setFixedHeight(height);grid->addWidget(card,i/cols,i%cols);}
            else {card->setProperty("characterName",{});card->setProperty("characterId",{});card->setChecked(false);}
        }
        const auto rows=(shown+cols-1)/cols;
        setFixedHeight(qMax(1,(height+grid->verticalSpacing())*rows-grid->verticalSpacing()));
        grid->invalidate();grid->activate();
    }
  protected:
    void resizeEvent(QResizeEvent *e)override{
        QWidget::resizeEvent(e);
        if(shown>=0)reflow(shown,rowHeight);
    }
};

class CharacterChoice final : public QToolButton {
  public:
    using QToolButton::QToolButton;
  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const bool dark=palette().color(QPalette::Window).lightness()<128;
        const QRectF box=rect().adjusted(1,1,-1,-1);
        p.setBrush(controls::plate(*this,isChecked()));p.setPen(Qt::NoPen);
        p.drawRoundedRect(box,9,9);
        const bool locked=!property("usedBy").toString().isEmpty();
        const QRectF portrait(box.left()+2,box.top()+1,42,box.height()-2);
        const auto pix=icon().pixmap(QSize(120,120));
        if (!pix.isNull()) {
            QSizeF size=pix.size(); size.scale(portrait.size(),Qt::KeepAspectRatio);
            p.drawPixmap(QRectF(portrait.center().x()-size.width()/2,portrait.center().y()-size.height()/2,size.width(),size.height()),pix,QRectF(pix.rect()));
        }
        QFont font=p.font(); font.setPixelSize(13); font.setBold(true); p.setFont(font);
        p.setPen(palette().color(QPalette::Text));
        const auto tags=property("characterTags").toString();
        const bool twoLines=locked||!tags.isEmpty();
        if(property("matrixRoster").toBool()&&box.width()>=149){
            const auto owners=property("formationOwners").toStringList();
            QString state=isChecked()?"✓ 已选":locked?"已用尽":owners.isEmpty()?"可复用":"可用";
            if(!isChecked()&&owners.isEmpty())state=property("budgetLimit").toInt()>1?"可复用":"可用";
            if(locked&&owners.size()==1){
                state=owners.first().section(" · ",0,0).remove("第").remove(' ')+"已用";
            }
            if(locked&&owners.size()>1)state=QString("%1 队占用").arg(owners.size());
            const bool gold=locked;
            const int badgeWidth=gold?50:41;
            const QRectF badge(box.right()-badgeWidth-4,box.top()+4,badgeWidth,15);
            const QRectF tagLine(box.left()+46,box.center().y(),box.width()-51,box.height()/2-1);
            const QRectF name(box.left()+46,box.top()+1,qMax(1.,badge.left()-box.left()-47),box.height()/2);
            p.setPen(QColor(dark?(locked?"#b8c1d6":"#f1f3ff"):(locked?controls::day().muted:controls::day().ink)));
            p.drawText(name,Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(text(),Qt::ElideRight,int(name.width())));
            font.setPixelSize(11);font.setBold(false);p.setFont(font);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(dark?(gold?"#513c30":isChecked()?"#59419a":"#383758"):(gold?"#f8e6c5":isChecked()?controls::day().accent:controls::day().tint)));
            p.drawRoundedRect(badge,3,3);p.setPen(QColor(dark?(gold?"#f5cb8e":"#f2ebff"):(gold?"#764414":isChecked()?"#ffffff":controls::day().ink)));
            p.drawText(badge,Qt::AlignCenter,state);
            const auto pieces=tags.split(" · ");
            p.setPen(QColor(dark?"#d0d8ee":controls::day().muted));p.drawText(tagLine,Qt::AlignLeft|Qt::AlignVCenter,pieces.first());
            if(pieces.size()>1)p.drawText(tagLine,Qt::AlignRight|Qt::AlignVCenter,pieces.last());
            return;
        }
        const QRectF name(box.left()+46,box.top()+1,std::max(0.0,box.width()-(isChecked()&&!locked?67:50)),twoLines?box.height()/2:box.height()-2);
        p.drawText(name,Qt::AlignVCenter|Qt::AlignLeft, QFontMetrics(font).elidedText(text(),Qt::ElideRight,int(name.width())));
        if(locked){
            p.setPen(dark?QColor("#edc287"):QColor("#875611"));
            font.setPixelSize(11);font.setBold(false);p.setFont(font);
            const auto occupied=property("lockCaption").toString().isEmpty()?property("usedBy").toString():property("lockCaption").toString();
            const auto state=QRectF(name.left(),name.top()+box.height()/2,qMin(name.width(),double(p.fontMetrics().horizontalAdvance(occupied)+23)),name.height()-3);
            p.setPen(Qt::NoPen);p.setBrush(dark?QColor("#43372e"):QColor("#f8e8d3"));p.drawRoundedRect(state,4,4);
            p.setPen(QPen(dark?QColor("#ffd28a"):QColor("#855611"),1.25));
            const auto cx=state.left()+8,cy=state.center().y();p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(cx-3.5,cy,7,5),1,1);p.drawArc(QRectF(cx-2.5,cy-4,5,8),0,180*16);
            p.drawText(state.adjusted(16,0,-2,0),Qt::AlignLeft|Qt::AlignVCenter,p.fontMetrics().elidedText(occupied,Qt::ElideRight,int(state.width()-19)));
        }else if(!tags.isEmpty()){
            font.setPixelSize(11);font.setBold(false);p.setFont(font);
            const auto tagBox=QRectF(name.left(),name.top()+box.height()/2-2,box.width()-50,name.height());
            const std::array<QColor,6> ink{QColor("#ead294"),QColor("#bfadff"),QColor("#ffaba1"),QColor("#99dcfe"),QColor("#87ebda"),QColor("#e8a3e6")};
            const auto type=property("element").toInt();
            p.setPen(!dark?QColor(controls::day().muted):type>=0&&type<6?ink[type]:QColor("#adb5cc"));
            auto pieces=tags.split(" · ");
            if(pieces.size()>1&&box.width()>120&&dark){
                const auto corner=QRectF(box.right()-35,box.bottom()-19,31,16);
                auto accent=p.pen().color();const auto fill=QColor("#353953");
                p.setPen(Qt::NoPen);p.setBrush(fill);p.drawRoundedRect(corner,5,5);
                p.setPen(accent);p.drawText(corner,Qt::AlignCenter,pieces.last());
                p.setPen(QColor("#c0c9df"));p.drawText(tagBox,Qt::AlignLeft|Qt::AlignVCenter,pieces.first());
            }else p.drawText(tagBox,Qt::AlignLeft|Qt::AlignVCenter,QFontMetrics(font).elidedText(tags,Qt::ElideRight,int(tagBox.width())));
        }
        if (isChecked() && !locked) {
            const QPointF badge(box.right()-13,box.top()+13);
            p.setBrush(QColor(dark?"#7254d6":controls::day().accent)); p.setPen(Qt::NoPen); p.drawEllipse(badge,8,8);
            p.setPen(QPen(Qt::white,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{badge+QPointF(-3,0),badge+QPointF(-1,2),badge+QPointF(3,-2)});
        }
    }
};
class EndgameModeDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &o, const QModelIndex &) const override { return {200, std::clamp(o.widget?(o.widget->height()-8)/3:91,75,105)}; }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        p->save(); p->setRenderHint(QPainter::Antialiasing);
        const bool selected=option.state.testFlag(QStyle::State_Selected);
        const bool dark=controls::dark();
        const QRectF card=option.rect.adjusted(2,3,-2,-3);
        p->setPen(Qt::NoPen);
        p->setBrush(selected?(dark?QColor("#6746be"):QColor(controls::day().tint)):(dark?QColor("#283149"):QColor(controls::day().surface)));
        p->drawRoundedRect(card,10,10);
        const QRectF art(card.left()+10,card.center().y()-23,46,46);
        const auto id=index.data(Qt::UserRole).toString();
        const QString iconFile=id=="TowerTask"?"1f5fc":id=="WastesTask"?"1f30a":"1f537";
        const QPixmap glyph(":/classic-emoji/"+iconFile+"/40.png");
        if(!glyph.isNull()){
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            p->drawPixmap(art.adjusted(5,5,-5,-5),glyph,QRectF(glyph.rect()));
        }else{
            QFont iconFont("Segoe UI Emoji");iconFont.setPixelSize(28);p->setFont(iconFont);
            p->setPen(dark?QColor("#f0f4ff"):QColor(controls::day().ink));
            p->drawText(art,Qt::AlignCenter,id=="TowerTask"?"🗼":id=="WastesTask"?"🌊":"🔷");
        }
        const QRectF text(art.right()+12,card.top()+17,card.right()-art.right()-15,24);
        QFont font=option.font; font.setBold(true); font.setPixelSize(16); p->setFont(font);
        p->setPen(dark?QColor("#f0f4ff"):QColor(controls::day().ink)); p->drawText(text,Qt::AlignVCenter,index.data().toString());
        font.setBold(false); font.setPixelSize(12); p->setFont(font); p->setPen(dark?QColor(selected?"#f0eaff":"#b7bed2"):QColor(controls::day().muted));
        const int drafts=index.data(Qt::UserRole+2).toInt();
        if(drafts)p->setPen(dark?QColor("#f2ca8e"):QColor("#a05d0d"));
        p->drawText(text.translated(0,24),Qt::AlignVCenter,drafts?QString("未保存  ·  %1 队").arg(drafts):index.data(Qt::UserRole+1).toString());
        p->restore();
    }
};
class FormationChoice final : public QPushButton {
    bool matrix_,pending_;
    int count_;
  public:
    FormationChoice(const QString &name,bool matrix,bool pending,int count):QPushButton(name),
        matrix_(matrix),pending_(pending),count_(count){
        setCheckable(true);setCursor(Qt::PointingHandCursor);
        setMinimumWidth(matrix?35:103);setFixedHeight(matrix?39:58);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    }
  protected:
    void paintEvent(QPaintEvent *)override{
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        const bool dark=palette().window().color().lightness()<128;
        const QColor violet=dark?QColor("#b994ff"):QColor(controls::day().onTint);
        const auto r=QRectF(rect()).adjusted(2,2,-2,-2);
        p.setBrush(controls::plate(*this,isChecked()));p.setPen(Qt::NoPen);
        p.drawRoundedRect(r,7,7);
        auto f=p.font();f.setPixelSize(12);f.setBold(true);p.setFont(f);
        p.setPen(palette().text().color());
        const bool compact=matrix_&&width()<82;
        if(matrix_){
            p.drawText(r.adjusted(5,0,-5,0),Qt::AlignVCenter|(compact?Qt::AlignHCenter:Qt::AlignLeft),text());
        }else{
            const QRectF title(r.left()+8,r.top()+2,r.width()-15,qMin<qreal>(18,r.height()-3));
            const auto badge=pending_?QString("草稿"):isChecked()?QString("编辑中"):count_>0?QString("%1 人").arg(count_):QString{};
            const auto group=(text().endsWith("队")||text().endsWith("层"))?text():text()+"队伍";
            p.drawText(title.adjusted(0,0,badge.isEmpty()?0:-38,0),Qt::AlignVCenter,group);
            f.setBold(false);f.setPixelSize(10);p.setFont(f);
            p.setPen(pending_?(dark?QColor("#f1d395"):QColor("#86500b")):isChecked()?violet:dark?QColor("#80e7c0"):QColor("#248b5e"));
            p.drawText(title,Qt::AlignVCenter|Qt::AlignRight,badge);
        }
        if(!compact){
            const auto inner=matrix_?r.adjusted(28,4,-5,-4):r.adjusted(7,21,-6,-3);
            if(!icon().isNull()){
                const auto pic=icon().pixmap(136,52);auto sz=QSizeF(pic.size());sz.scale(inner.size(),Qt::KeepAspectRatio);
                p.drawPixmap(QRectF(inner.left(),inner.center().y()-sz.height()/2,sz.width(),sz.height()),pic,QRectF(pic.rect()));
            }else{
                p.setPen(dark?QColor("#cbc4e0"):QColor(controls::day().muted));f.setBold(false);f.setPixelSize(11);p.setFont(f);
                p.drawText(inner,Qt::AlignVCenter,matrix_?"待选人":"沿用当前编队");
            }
        }
        if(matrix_&&pending_){p.setBrush(QColor("#f1c477"));p.setPen(Qt::NoPen);p.drawEllipse(r.topRight()+QPointF(-6,6),3,3);}
    }
};
class TeamSlotDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override {
        const auto *view=qobject_cast<const QListView *>(parent());
        return view&&view->gridSize().isValid()?view->gridSize():QSize(126,168);
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        p->save(); p->setRenderHint(QPainter::Antialiasing);
        const bool selected=option.state.testFlag(QStyle::State_Selected);
        const bool dark=option.palette.color(QPalette::Window).lightness()<128;
        if(dark){p->restore();aurora::paintPedestal(p,option,index);return;}
        const QRectF box=art::stageCard(option.rect);
        if(box.isEmpty()){p->restore();return;}
        p->setBrush(QColor(selected?controls::day().tint:controls::day().surface));p->setPen(Qt::NoPen);
        p->drawRoundedRect(box,10,10);
        const QRectF portrait=box.adjusted(3,4,-3,-23);
        const auto selectedId=index.data(Qt::UserRole+1).toString();
        const auto pix=aurora::theatreArt(option.widget,selectedId);
        if(!pix.isNull()) {
            art::paintContained(*p,pix,portrait,true);
        } else {
            p->setPen(dark?QColor("#8e91a8"):QColor(controls::day().muted));
            p->drawText(portrait,Qt::AlignCenter,selectedId.isEmpty()?"选择角色":"立绘待同步");
        }
        QFont f=option.font; f.setBold(true); f.setPixelSize(12); p->setFont(f);
        p->setPen(option.palette.color(QPalette::Text));
        p->drawText(QRectF(box.left()+4,box.bottom()-22,box.width()-8,20),Qt::AlignCenter,
                    p->fontMetrics().elidedText(index.data().toString(),Qt::ElideRight,qMax(1,int(box.width()-8))));
        p->setPen(dark?QColor("#b3a3e9"):QColor(controls::day().onTint));
        f.setPixelSize(10); f.setBold(false); p->setFont(f);
        p->drawText(QRectF(box.left()+7,box.top()+5,48,16),Qt::AlignLeft,QString("%1 号位").arg(index.row()+1));
        p->restore();
    }
};
class TeamSlotList final : public QListWidget {
    QPoint pressPoint_;
    QPointer<QWidget> sizingWindow_;
    void fitStage(){
        if(!sizingWindow_)return;
        const int height=qBound(139,166+(sizingWindow_->height()-827)/5,250);
        if(minimumHeight()!=height||maximumHeight()!=height)setFixedHeight(height);
    }
    int pressedRow_ = -1;
    bool dragging_ = false;
  public:
    using QListWidget::QListWidget;
    std::function<void()> onReordered;
    std::function<void(int)> moveBy;
  protected:
    void showEvent(QShowEvent *event) override {
        QListWidget::showEvent(event);
        if(sizingWindow_!=window()){
            if(sizingWindow_)sizingWindow_->removeEventFilter(this);
            sizingWindow_=window();sizingWindow_->installEventFilter(this);
        }
        fitStage();
    }
    bool eventFilter(QObject *source,QEvent *event) override {
        if(source==sizingWindow_&&event->type()==QEvent::Resize)fitStage();
        return QListWidget::eventFilter(source,event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        if(event->modifiers()==Qt::AltModifier && moveBy &&
                (event->key()==Qt::Key_Left||event->key()==Qt::Key_Right)){
            moveBy(event->key()==Qt::Key_Left?-1:1);event->accept();return;
        }
        QListWidget::keyPressEvent(event);
    }
    void resizeEvent(QResizeEvent *event) override {
        QListWidget::resizeEvent(event);
        const QSize next(qMax(1,(viewport()->width()-2)/3),qMax(1,viewport()->height()-2));
        if(next!=gridSize())setGridSize(next);
    }
    void mousePressEvent(QMouseEvent *event) override {
        QListWidget::mousePressEvent(event);
        pressedRow_=event->button()==Qt::LeftButton ? indexAt(event->position().toPoint()).row() : -1;
        pressPoint_=event->position().toPoint(); dragging_=false;
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if(pressedRow_>=0 && (event->buttons() & Qt::LeftButton) &&
           (event->position().toPoint()-pressPoint_).manhattanLength() >= QApplication::startDragDistance()) {
            dragging_=true; viewport()->setCursor(Qt::ClosedHandCursor); event->accept(); return;
        }
        QListWidget::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        const int from=pressedRow_;
        const int target=indexAt(event->position().toPoint()).row();
        const bool moved=dragging_ && from>=0 && target>=0 && from!=target;
        dragging_=false; pressedRow_=-1; viewport()->setCursor(Qt::PointingHandCursor);
        QListWidget::mouseReleaseEvent(event);
        if(moved && from<count() && target<count()) {
            auto movedItem=takeItem(from); insertItem(target,movedItem); setCurrentRow(target);
            if(onReordered) onReordered();
        }
    }
    void dropEvent(QDropEvent *event) override {
        QStringList before;
        for(int i=0;i<count();++i) before.append(item(i)->data(Qt::UserRole).toString());
        QListWidget::dropEvent(event);
        QStringList after;
        for(int i=0;i<count();++i) after.append(item(i)->data(Qt::UserRole).toString());
        if(before!=after && onReordered) onReordered();
    }
};
}
QWidget *Window::endgamePage() {
    auto page = new QWidget;
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(16,0,16,2);root->setSpacing(8);
    auto banner=guideHeader("副本配置  /  讨伐与脚本策略","高难挑战 · 编队、战斗方式与任务执行","endgame");
    root->addWidget(banner);
    auto scroller = new QScrollArea; scroller->setObjectName("endgameScroller"); scroller->setWidgetResizable(true); scroller->setFrameShape(QFrame::NoFrame);
    scroller->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    auto content = new QWidget; content->setMinimumSize(900,464);
    auto body = new QHBoxLayout(content); body->setContentsMargins(0,0,0,0);body->setSpacing(14);
    scroller->setWidget(content); root->addWidget(scroller,1);

    auto left = new QFrame; left->setObjectName("classicCard");
    auto leftLayout = new QVBoxLayout(left);
    auto dungeonTitle = new QLabel("副本与脚本选择");
    dungeonTitle->setObjectName("detailTitle");
    leftLayout->addWidget(dungeonTitle);
    leftLayout->setContentsMargins(13,13,13,13);leftLayout->setSpacing(9);
    auto modes = new QListWidget; modes->setObjectName("endgameModes");
    modes->setToolTip("选择要配置的高难副本。");
    modes->setItemDelegate(new EndgameModeDelegate(modes));
    for (const auto &item : {qMakePair(QString("逆境深塔"), QString("TowerTask")),
                             qMakePair(QString("冥歌海墟"), QString("WastesTask")),
                             qMakePair(QString("终焉矩阵"), QString("MatrixTask"))}) {
        auto row = new QListWidgetItem(item.first, modes);
        row->setData(Qt::UserRole, item.second);
        row->setData(Qt::UserRole+1, item.second=="TowerTask" ? "多塔区 · 多层挑战" : item.second=="WastesTask" ? "上下半队 · 多阶段" : "多队伍 · 轮次挑战");
    }
    leftLayout->addWidget(modes, 1);
    left->setMinimumWidth(227); left->setMaximumWidth(390);
    left->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    body->addWidget(left,51);

    auto middle = new QFrame; middle->setObjectName("classicCard");
    middle->setMinimumWidth(334);middle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    auto mid = new QVBoxLayout(middle);
    mid->setSpacing(5);mid->setContentsMargins(12,9,12,9);
    auto midHead = new QHBoxLayout;
    auto teamTitle = new QLabel("队伍配置"); teamTitle->setObjectName("detailTitle");
    auto group = new classic::ComboBox; group->setObjectName("endgameTeamGroup");
    auto teamSelector = new QWidget;
    auto teamSelectorLayout = new QHBoxLayout(teamSelector);
    teamSelectorLayout->setContentsMargins(0,0,0,0);
    teamSelectorLayout->setSpacing(4);
    teamSelectorLayout->addWidget(group);
    auto towerPart = new classic::ComboBox; towerPart->setParent(teamSelector);towerPart->setObjectName("towerPart");
    towerPart->addItems({"第一层","第二层","第三层","第四层"});
    towerPart->hide();
    auto slotLeft = new QToolButton; slotLeft->setText("←"); slotLeft->setToolTip("将选中角色向前移动");
    auto slotRight = new QToolButton; slotRight->setText("→"); slotRight->setToolTip("将选中角色向后移动");
    slotLeft->setObjectName("endgameSlotLeft"); slotRight->setObjectName("endgameSlotRight");
    for(auto arrow:{slotLeft,slotRight}){arrow->setFixedSize(30,26);arrow->setCursor(Qt::PointingHandCursor);}
    midHead->addWidget(teamTitle); midHead->addStretch(); midHead->addWidget(teamSelector);
    auto formationHeader=new QWidget;
    formationHeader->setLayout(midHead);
    midHead->setContentsMargins(0,0,0,0);
    formationHeader->setFixedHeight(25);mid->addWidget(formationHeader);
    auto encounterPanel=new QFrame;encounterPanel->setObjectName("formationPresets");
    encounterPanel->setAttribute(Qt::WA_StyledBackground);
    auto encounterLayout=aurora::box(encounterPanel,6,2);
    auto encounterHead=aurora::row(6);
    auto encounterTitle=aurora::label("本期敌情","cardTitle");
    encounterTitle->setObjectName("raidEncounterTitle");
    encounterHead->addWidget(encounterTitle,1);
    auto seaLevel=new classic::ComboBox;seaLevel->setObjectName("raidEncounterSeaLevel");
    seaLevel->setAccessibleName("预览海墟关卡，不改变挑战配置");
    seaLevel->setToolTip("只切换敌情预览，不改变本次要挑战的楼层。");
    for(int stage=1;stage<=runtime::raid::sea::endless;++stage)
        seaLevel->addItem(runtime::raid::sea::title(stage),stage);
    seaLevel->setCurrentIndex(-1);
    encounterHead->addWidget(seaLevel);
    auto *towerBuff=new QPushButton("增益与配队");towerBuff->setObjectName("towerCurrentBuffs");
    towerBuff->setFixedHeight(26);towerBuff->setProperty("chip",true);encounterHead->addWidget(towerBuff);
    auto openAdvice=[page](QPushButton *button){
        QDialog box(page);box.setWindowTitle("当期增益与配队参考");box.resize(630,460);
        auto layout=aurora::box(&box,12,6);
        auto *details=new QPlainTextEdit;details->setReadOnly(true);
        details->setPlainText(button->property("raidAdviceText").toString());layout->addWidget(details,1);
        auto *close=new QDialogButtonBox(QDialogButtonBox::Close);layout->addWidget(close);
        QObject::connect(close,&QDialogButtonBox::rejected,&box,&QDialog::reject);
        box.exec();
    };
    connect(towerBuff,&QPushButton::clicked,page,[=]{openAdvice(towerBuff);});
    encounterLayout->addLayout(encounterHead);
    auto encounterResistance=aurora::label("","caption",true);
    auto encounterSuggestion=aurora::label("","caption",true);
    encounterResistance->setObjectName("raidEncounterResistance");
    encounterSuggestion->setObjectName("raidEncounterSuggestion");
    for(auto label:{encounterResistance,encounterSuggestion}){
        label->setTextFormat(Qt::PlainText);
        label->setMinimumWidth(0);
        encounterLayout->addWidget(label);
    }
    auto infoStack=new QStackedWidget;
    infoStack->setFixedHeight(72);infoStack->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    infoStack->addWidget(encounterPanel);
    auto matrixOverview=new QFrame;matrixOverview->setProperty("classicCard",true);
    auto matrixOverviewLayout=aurora::box(matrixOverview,5,3);
    infoStack->addWidget(matrixOverview);mid->addWidget(infoStack);
    auto matrixOrder=new matrix_ui::Rail;
    matrixOrder->setMatrixVisible(false);
    // The runtime provides the last cumulative settlement only. Keep it
    // labelled as such. Never invent a route, elapsed-time rate or team score.
    auto matrixScoreUpdate=[=,this]{
        if(!matrixOrder->isVisible()||!logs_)return;
        const auto doc=logs_->document();
        const int revision=doc->revision();
        if(matrixOrder->property("scoreLogRevision").isValid() &&
           matrixOrder->property("scoreLogRevision").toInt()==revision)return;
        matrixOrder->setProperty("scoreLogRevision",revision);
        static const QRegularExpression result(QStringLiteral(R"(矩阵累计积分\s*[:：]\s*([0-9]{1,10}|未完整识别)(?![0-9.,，]))"));
        QString total;
        for(auto block=doc->lastBlock();block.isValid();block=block.previous()){
            const auto match=result.match(block.text());
            if(match.hasMatch()){total=match.captured(1);break;}
        }
        matrixOrder->setRecentTotal(total);
    };
    auto scoreTimer=new QTimer(page);scoreTimer->setInterval(1600);
    connect(scoreTimer,&QTimer::timeout,page,matrixScoreUpdate);scoreTimer->start();
    auto presetsRow = new QHBoxLayout;presetsRow->setSpacing(4);
    auto presets = new classic::ComboBox; presets->setObjectName("endgamePresets"); presets->setMinimumWidth(130);
    presets->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    presets->setMinimumContentsLength(10);
    auto savePreset = new QPushButton("保存方案"); savePreset->setObjectName("endgameSavePreset");
    auto applyPreset = new QPushButton("应用方案"); applyPreset->setObjectName("endgameApplyPreset");
    auto removePreset = new QPushButton("删除方案"); removePreset->setObjectName("endgameDeletePreset");
    auto presetsPanel=new QWidget;presetsPanel->setObjectName("formationPresets");presetsPanel->setAttribute(Qt::WA_StyledBackground);
    auto presetLayout=new QHBoxLayout(presetsPanel);presetLayout->setContentsMargins(10,5,7,5);presetLayout->setSpacing(6);auto topLine=aurora::row(6);
    auto presetTitle=aurora::label("配置方案","caption");topLine->addWidget(presetTitle);presets->setPlaceholderText("选择已保存方案");presets->setFixedWidth(156);topLine->addWidget(presets,1);
    savePreset->setText("保存");applyPreset->setText("应用");removePreset->setText("删除");
    for(auto b:{savePreset,applyPreset,removePreset}){b->setProperty("chip",true);b->setCursor(Qt::PointingHandCursor);presetsRow->addWidget(b);}
    presetLayout->addLayout(topLine);presetLayout->addLayout(presetsRow);
    // Independent from the centered mode tabs: a long preset name must not offset the header.
    auto *presetRow=aurora::row(0);presetRow->addStretch();presetRow->addWidget(presetsPanel);
    root->insertLayout(1,presetRow);
    auto team = new TeamSlotList; team->setToolTip("点击角色位进行替换；拖动或 Alt + ← / → 调整顺序。");team->viewport()->setCursor(Qt::PointingHandCursor); team->setObjectName("endgameTeamSlots");
    auto gallery=aurora::button("角色图鉴",page,[=,this]{
        auto slot=team->currentItem();
        openRoleAtlas(slot&&roleAtlas_?roleAtlas_->idFor(slot->data(Qt::UserRole+1).toString()):0);
    });
    gallery->setObjectName("endgameAtlas");gallery->setProperty("chip",true);
    gallery->setToolTip("查看全部全身立绘、本机头像检索与自动更新状态");
    if(roleAtlas_)connect(roleAtlas_,&art::Archive::changed,team,[team]{team->viewport()->update();});
    team->setItemDelegate(new TeamSlotDelegate(team));
    team->setViewMode(QListView::IconMode); team->setFlow(QListView::LeftToRight);
    team->setWrapping(false); team->setMovement(QListView::Snap);
    team->setDragDropMode(QAbstractItemView::InternalMove);
    team->setDefaultDropAction(Qt::MoveAction); team->setIconSize({96, 96});
    team->setGridSize({138,169});team->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);team->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    team->setMouseTracking(true);team->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);team->setFixedHeight(175);
    auto stageLine=aurora::row(7);
    auto sideTeams=new QWidget;sideTeams->setObjectName("sideTeams");sideTeams->setMinimumWidth(116);sideTeams->setMaximumWidth(187);
    sideTeams->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto sideLayout=aurora::box(sideTeams,0,6);auto sideCaption=aurora::label("上下层共用","caption");sideLayout->addWidget(sideCaption);
    auto sideCards=aurora::box(new QWidget,0,5);auto cardsHost=sideCards->parentWidget();sideLayout->addWidget(cardsHost,1);
    sideLayout->addWidget(matrixOrder,1);
    stageLine->addWidget(sideTeams,3);
    auto deck=aurora::box(new QWidget,0,3);
    auto towerTabs=new QTabBar;towerTabs->setObjectName("towerTabs");
    towerTabs->setExpanding(true);towerTabs->setDrawBase(false);towerTabs->setUsesScrollButtons(false);
    towerTabs->setElideMode(Qt::ElideRight);towerTabs->setCursor(Qt::PointingHandCursor);
    towerTabs->setAccessibleName("逆境深塔 · 当前塔区");towerTabs->hide();
    for(int i=0;i<3;++i)towerTabs->addTab(QString{});
    connect(towerTabs,&QTabBar::currentChanged,page,[group,teamSelector,towerTabs](int n){
        if(!towerTabs->isVisible())return;
        if(teamSelector->isEnabled())group->setCurrentIndex(n);
        else { QSignalBlocker block(towerTabs);towerTabs->setCurrentIndex(group->currentIndex()); }
    });
    // Keep the new tabs in lock-step with the existing save/discard guard.
    auto syncTowerTabs=[=](bool tower){
        QSignalBlocker block(towerTabs);
        if(!tower)return;
        const QStringList directions{"左塔 · ","中塔 · ","右塔 · "};
        for(int i=0;i<3;++i)towerTabs->setTabText(i,directions[i]+group->itemText(i));
        towerTabs->setCurrentIndex(group->currentIndex());towerTabs->setEnabled(teamSelector->isEnabled());
    };
    auto band=new QStackedWidget;
    band->setFixedHeight(29);band->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    band->addWidget(towerTabs);towerTabs->show();
    auto seaBand=aurora::label("","caption");band->addWidget(seaBand);
    auto protocolBand=new QWidget;auto matrixModeRow=aurora::box(protocolBand,0,0);
    auto protocolButtons=aurora::row(4);matrixModeRow->addLayout(protocolButtons);
    matrixOrder->mountVertical(protocolButtons,matrixOverviewLayout);
    auto matrixInfo=aurora::row(4);
    if(auto old=matrixOverviewLayout->takeAt(1)){matrixInfo->addWidget(old->widget(),1);delete old;}
    auto matrixRound=new classic::ComboBox;matrixRound->setObjectName("raidMatrixPreviewRound");
    matrixRound->setAccessibleName("矩阵配队参考轮次，不决定出战次序");
    matrixRound->setMinimumWidth(82);matrixInfo->addWidget(matrixRound);
    auto matrixAdvice=new QPushButton("增益与配队");matrixAdvice->setObjectName("raidMatrixAdvice");
    matrixAdvice->setFixedHeight(26);matrixInfo->addWidget(matrixAdvice);
    matrixOverviewLayout->addLayout(matrixInfo);
    connect(matrixAdvice,&QPushButton::clicked,page,[=]{openAdvice(matrixAdvice);});
    band->addWidget(protocolBand);
    deck->addWidget(band);deck->addWidget(team);
    stageLine->addWidget(deck->parentWidget(),9,Qt::AlignTop);mid->addLayout(stageLine);
    auto teamActions = new QHBoxLayout;
    auto current = new QPushButton("沿用当前编队");
    auto addTeam = matrixOrder->addAction();
    auto discard = new QPushButton("放弃修改");
    auto save = new QPushButton("保存当前队伍"); save->setObjectName("primary");
    current->setObjectName("endgameUseCurrent"); addTeam->setObjectName("endgameAddTeam");
    discard->setObjectName("endgameDiscard");save->setProperty("auditId","endgameSaveTeam");
    save->setToolTip("只保存当前塔区、半场或矩阵队伍。其他草稿仍可继续编辑。");
    auto teamStatus = new QLabel("选择槽位后点击角色"); teamStatus->setObjectName("endgameTeamStatus"); teamStatus->setProperty("caption", true);
    for(auto b:{current,discard,save}){b->setProperty("chip",true);teamActions->addWidget(b);}
    teamActions->addStretch();teamActions->addWidget(teamStatus,1);
    auto filterRow=new AffinityRow;
    auto filter = new QHBoxLayout(filterRow);filter->setContentsMargins(0,0,0,0);
    QHash<QString,QJsonObject> info;
    QFile definitions(root_+"/native/resources/characters.json");
    if(definitions.open(QIODevice::ReadOnly)) {
        const auto rows=QJsonDocument::fromJson(definitions.readAll()).object().value("characters").toArray();
        for(auto v:rows){const auto c=v.toObject();info[c["class"].toString()]=c;}
    }
    auto elements=new classic::ComboBox;elements->setObjectName("rosterElement");elements->addItem("全部属性",-2);
    for(int i=0;i<elementNames.size();++i)elements->addItem(elementNames[i],i);
    elements->addItem("其他",-1);
    filterRow->affinities=new AffinityBar(elements);
    filterRow->affinities->setVisible(!info.isEmpty());filter->addWidget(filterRow->affinities);
    auto roles=new classic::ComboBox;roles->setObjectName("rosterRole");roles->addItem("全部定位",-1);
    for(int i=0;i<jobNames.size();++i)roles->addItem(jobNames[i],i);
    roles->setVisible(!info.isEmpty());filter->addWidget(roles);
    auto search = new QLineEdit; search->setObjectName("endgameCharacterSearch");
    search->setPlaceholderText("搜索角色…"); search->setClearButtonEnabled(true);
    auto sort = new classic::ComboBox; sort->setObjectName("endgameSort"); sort->addItems({"目录顺序", "最新在前", "A–Z", "本期配队参考"});
    sort->setCurrentIndex(std::clamp(uiPreferences_["endgame_sort"].toInt(1),0,3));
    sort->setToolTip("最新在前按最近选过的角色排序。A–Z 按英文标识，目录顺序不随选择改变。");
    // The selected sort is a frozen view, not a live recency query. Preserve
    // every cell and scroll anchor while team members, usage or locks change.
    auto recentOrder=std::make_shared<QStringList>();
    auto snapshotRecent=[this,recentOrder]{
        recentOrder->clear();
        for(auto value:uiPreferences_["endgame_recent_characters"].toArray())
            recentOrder->append(value.toString());
    };
    snapshotRecent();
    filter->addWidget(search, 1); filter->addWidget(sort); mid->addWidget(filterRow);filter->setSpacing(5);
    auto roster = new ResponsiveRoster; auto grid = new QGridLayout(roster); grid->setContentsMargins(0,0,0,0); grid->setSpacing(5);
    auto createCard=[=](int i) {
        auto button = new CharacterChoice(roster); button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIconSize({48,48});button->setMinimumWidth(94);button->setCursor(Qt::PointingHandCursor);
        button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);button->setCheckable(true);
        button->setProperty("characterCard",true);
        button->setObjectName(QString("endgameCharacter%1").arg(i));
        connect(button,&QToolButton::clicked,roster,[=]{if(roster->pick)roster->pick(button);});
        roster->members.append(button);
    };
    auto noCharacters = new QLabel("没有找到匹配的角色");
    noCharacters->setObjectName("endgameRosterEmpty");noCharacters->setAlignment(Qt::AlignCenter);noCharacters->setProperty("caption",true);
    auto rosterArea = new QWidget;rosterArea->setFixedHeight(154);
    auto rosterStack = new QStackedLayout(rosterArea);
    auto rosterScroll=new RosterScroll;rosterScroll->setWidget(roster);
    rosterStack->addWidget(rosterScroll);rosterStack->addWidget(noCharacters);mid->addWidget(rosterArea);
    auto footer = new QHBoxLayout;
    auto count=aurora::label("","caption");count->setObjectName("raidUsageSummary");
    teamStatus->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    footer->addLayout(teamActions,1);footer->addWidget(count);
    auto footerPanel=new QWidget;footerPanel->setLayout(footer);footer->setContentsMargins(0,0,0,0);
    mid->addWidget(footerPanel);mid->addStretch(1);body->addWidget(middle,104);
    auto right = new QFrame; right->setObjectName("classicCard");
    auto r = new QVBoxLayout(right); auto header = new QLabel("战斗配置"); header->setObjectName("detailTitle");
    auto strategyHeading=aurora::row();r->addLayout(strategyHeading);strategyHeading->addWidget(header);strategyHeading->addStretch();
    auto planButton=new QPushButton("体力与增益");planButton->setObjectName("raidPlanner");
    planButton->setProperty("chip",true);planButton->setCursor(Qt::PointingHandCursor);
    strategyHeading->addWidget(planButton);
    r->setContentsMargins(13,10,13,9);r->setSpacing(6);
    auto warning = new QLabel;
    warning->setObjectName("caption");warning->setWordWrap(false);
    warning->setFixedHeight(19);warning->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    warning->setTextFormat(Qt::PlainText);
    auto modeBox = new QFrame; modeBox->setObjectName("battleStart");
    auto modeLayout = new QVBoxLayout(modeBox);
    auto modeLegend=aurora::row();
    modeLegend->addWidget(aurora::label("战斗方式","cardTitle"));modeLegend->addStretch();
    auto inheritBattle=new QPushButton("继承全局");inheritBattle->setObjectName("endgameInheritMode");
    auto disableBattle=new QPushButton("关闭");disableBattle->setObjectName("endgameOffMode");
    inheritBattle->setToolTip("删除此副本的独立战斗方式，跟随实时触发的全局设置。已入队的快照不变。");
    disableBattle->setToolTip("仅关闭此副本的战斗，全局设置不受影响。");
    for(auto b:{inheritBattle,disableBattle}){
        b->setCheckable(true);b->setProperty("chip",true);b->setProperty("modeSelect",true);
        b->setCursor(Qt::PointingHandCursor);b->setFixedHeight(28);modeLegend->addWidget(b);
    }
    modeLayout->addLayout(modeLegend);
    modeLayout->setContentsMargins(0,4,0,3);modeLayout->setSpacing(5);
    auto modeChoices = new QHBoxLayout;
    auto automatic = new BattleModeCard("自动战斗", "识别到战斗后接管", {});
    auto forced = new BattleModeCard("按 F 开启战斗", "主动按 F，持续到结算", "F");
    automatic->setObjectName("endgameRecognitionMode"); forced->setObjectName("endgameForcedMode");
    automatic->setToolTip("识别到战斗后接管，不主动按 F。");
    forced->setToolTip("按 F 后保持战斗，直到确认结算、停止、异常或超时。");
    auto modeButtons = new QButtonGroup(modeBox); modeButtons->setExclusive(true);
    modeButtons->addButton(automatic, 1); modeButtons->addButton(forced, 2);
    modeButtons->addButton(inheritBattle, 3); modeButtons->addButton(disableBattle, 4);
    modeChoices->addWidget(automatic); modeChoices->addWidget(forced); modeLayout->addLayout(modeChoices);
    auto restoreLegacy = new QPushButton("恢复旧版战斗配置"); restoreLegacy->setObjectName("endgameRestoreLegacy");
    restoreLegacy->setToolTip("恢复使用保留的旧版 Start with F 和 Auto Combat 设置。");
    modeLayout->addWidget(warning);restoreLegacy->setProperty("chip",true);
    restoreLegacy->setText("恢复旧版战斗配置");modeLayout->addWidget(restoreLegacy);
    r->addWidget(modeBox);
    auto settingsScroll=new QScrollArea;
    settingsScroll->setObjectName("endgameInlineSettings");
    settingsScroll->setWidgetResizable(true);settingsScroll->setFrameShape(QFrame::NoFrame);
    auto settingsContent=new QWidget;
    auto settingsLayout=aurora::box(settingsContent,0,6);
    settingsScroll->setWidget(settingsContent);
    auto challengeLabel=aurora::label("挑战设置","cardTitle");settingsLayout->addWidget(challengeLabel);
    auto protocolPanel=new QWidget;
    auto protocolRow=aurora::row(7);protocolPanel->setLayout(protocolRow);
    protocolRow->addWidget(aurora::label("挑战协议","caption"),2);
    auto protocol=new classic::ComboBox;protocol->setObjectName("matrixProtocol");
    protocol->addItem("稳态协议",true);protocol->addItem("奇点扩张",false);protocol->setAccessibleName("挑战协议");
    protocolRow->addWidget(protocol,3);settingsLayout->addWidget(protocolPanel);
    protocolPanel->hide();
    auto matrixFields=new matrix_ui::Fields;matrixFields->hide();settingsLayout->addWidget(matrixFields);
    auto fieldsHost=new QWidget;fieldsHost->setObjectName("endgameFields");
    fieldsHost->setProperty("compactFields",true);new QVBoxLayout(fieldsHost);
    settingsLayout->addWidget(fieldsHost);
    auto advancedTitle=aurora::label("兼容与高级设置","cardTitle");settingsLayout->addWidget(advancedTitle);
    auto advancedHost=new QWidget;advancedHost->setObjectName("endgameAdvancedFields");
    advancedHost->setProperty("compactFields",true);new QVBoxLayout(advancedHost);
    settingsLayout->addWidget(advancedHost);
    settingsLayout->addStretch();r->addWidget(settingsScroll,1);
    // Keep the roster at three rows. The original edit controls move as
    // one fixed toolbar only when changing pages, never on a state change.
    auto matrixFooter=new QWidget;matrixFooter->setObjectName("matrixFooter");
    auto matrixFooterLayout=aurora::box(matrixFooter,0,4);
    auto matrixFeedback=aurora::row(5),matrixActions=aurora::row(4);
    matrixFooterLayout->addLayout(matrixFeedback);matrixFooterLayout->addLayout(matrixActions);
    matrixFooter->setFixedHeight(55);r->addWidget(matrixFooter);matrixFooter->hide();
    // Keep the atlas at the same spot in the right header on every raid.
    // No reparenting when the formation header is hidden in Matrix.
    strategyHeading->insertWidget(2,gallery);
    gallery->setFixedSize(85,29);
    matrixActions->addWidget(slotLeft);matrixActions->addWidget(slotRight);
    auto placeMatrixTools=[=](bool matrix){
        if(matrix==(current->parentWidget()==matrixFooter))return;
        if(matrix){
            matrixFeedback->addWidget(teamStatus,1);matrixFeedback->addWidget(count);
            matrixActions->addWidget(current,2);matrixActions->addWidget(discard,2);
            matrixActions->addWidget(save,3);
        }else{
            teamActions->insertWidget(0,current);teamActions->insertWidget(1,discard);
            teamActions->insertWidget(2,save);teamActions->addWidget(teamStatus,1);
            footer->addWidget(count);
        }
        footerPanel->setVisible(!matrix);
        for(auto card:{automatic,forced})card->setFixedHeight(matrix?86:74);
        // Empty basic content must not inherit advanced-page minimums. The
        // mode controls, summary and apply row always own their full space.
        r->setSpacing(matrix?4:6);
        settingsScroll->setMinimumHeight(matrix?78:96);
        modeBox->setMinimumHeight(matrix?145:0);
        protocolPanel->setFixedHeight(32);
        matrixFooter->setVisible(matrix);
        for(auto widget:QList<QWidget*>{current,discard,save,teamStatus,count})
            widget->show();

    };
    auto actionBar = new QHBoxLayout;
    auto enqueue = new QPushButton("加入队列"); enqueue->setObjectName("endgameEnqueue");
    enqueue->setFixedWidth(114);
    classic::setFluentIcon(enqueue,"Add");
    auto run = new QPushButton("开始副本任务"); run->setObjectName("primary");run->setProperty("auditId","endgameStart");
    actionBar->addWidget(enqueue); actionBar->addWidget(run,1);
    r->addLayout(actionBar);
    right->setMinimumWidth(315);right->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);body->addWidget(right,50);

    using Drafts=aurora::FormationDrafts;
    auto drafts=std::make_shared<Drafts>();
    auto modeId = [modes] { return modes->currentItem() ? modes->currentItem()->data(Qt::UserRole).toString() : QString{}; };
    auto task = [this, modeId] {
        for (const auto &value : catalog_["tasks"].toArray()) {
            auto obj = value.toObject(); if (obj["id"].toString() == modeId()) return obj;
        }
        return QJsonObject{};
    };
    auto runMessages=std::make_shared<QHash<QString,QString>>();
    auto runState=[=,this]{
        const auto id=modeId();
        if(id.isEmpty())return 0;
        if(endgameStoppingTask_==id)return 3;
        if((pendingStart_&&pendingStart_->task==id)||engineLaunchTask_==id)return 1;
        if(automation_&&confirmedTask_==id)return 2;
        if(taskRecoveryTimer_.isActive()&&recoveryRequest_&&recoveryRequest_->task==id)return 4;
        return 0;
    };
    refreshEndgameRun_=[=,this]{
        const auto id=modeId();
        const auto entry=task();
        const auto state=runState();
        const bool queued=taskQueue_.running()||!taskQueue_.activeId().isEmpty()||taskQueue_.waitingForIdle();
        const bool off=runtime::raid::values(entry).value("Battle Start Mode")=="off";
        const QString title=state==1?"启动中 · 点击取消":state==2?"停止任务":state==3?"正在停止…":state==4?"取消重试":"开始副本任务";
        run->setEnabled(!queued&&!closing_&&!stopRequested_&&!stoppingDevices_&&state!=3&&
            (state!=0||(engineReady_&&!entry.isEmpty()&&!off&&!pendingStart_&&!busy_)));
        run->setAccessibleName(title);
        if(run->text()!=title||!run->property("raidAction").isValid()){
            run->setText(title);
            run->setProperty("raidAction",state);
            classic::setFluentIcon(run,state==2?"Stop":state?"Cancel":"Play",true);
        }
        const QString action=queued?"当前由任务队列控制，请在任务队列停止。":
            state==1?"取消副本启动，保留设备连接。":state==2?"停止副本任务，保留设备连接。":
            state==3?"正在等待任务引擎确认停止。":state==4?"取消自动重试，不会再次启动副本。":
            off?"战斗已关闭，请先选择启动方式。":!engineReady_?"任务引擎尚未就绪。":
            busy_||pendingStart_?"正在准备设备，请稍候。":"启动此副本；有其他脚本运行时先切换。";
        run->setToolTip(action);
        QString status=state==1?"正在准备副本任务…":state==2?"副本接管操作，结束后恢复已启用的实时触发。":
                       state==3?"正在等待任务释放操作…":state==4?"异常暂停 · 等待自动重试":runMessages->value(id);
        if((state==0||state==4)&&retryTaskId_==id&&!executionError_.isEmpty())
            status=(state==4?"等待重试：":"任务暂停：")+executionError_;
        if(status.isEmpty())status=warning->property("battleSummary").toString();
        warning->setText(warning->fontMetrics().elidedText(status,Qt::ElideRight,qMax(160,warning->width()-4)));
        warning->setToolTip(status);
    };
    auto fieldValue = [task](const QString &key) {
        for (const auto &value : task()["fields"].toArray()) {
            const auto f = value.toObject(); if (f["key"].toString() == key) return f["value"].toString();
        }
        return QString{};
    };
    auto activeKey=[=] {
        const auto key=group->currentData().toString();
        return modeId()=="TowerTask" ? runtime::raid::floorKey(group->currentIndex(),towerPart->currentIndex()) : key;
    };
    auto draftKey=[=]{return Drafts::id(modeId(),activeKey(),group->currentIndex());};
    auto modeDirty=[=]{return drafts->count(modeId())>0;};
    auto isDirty=[=]{return drafts->pending.contains(draftKey());};
    auto writeSlots = [this,team,info](QStringList names) {
        QSignalBlocker block(team);
        team->clear();
        while (names.size() < 3) names.append(QString{});
        for (int i=0; i<3; ++i) {
            const auto name = names.value(i);
            auto row = new QListWidgetItem(name.isEmpty() ? "空槽位" : name, team);
            row->setData(Qt::UserRole, name);
            bool found=name.isEmpty();
            for (auto v : catalog_["characters"].toArray()) {
                const auto c = v.toObject();
                if (c["name"].toString() == name) {
                    const auto id=c["id"].toString(); row->setData(Qt::UserRole+1,id);
                    row->setData(Qt::UserRole+2,jobNames.value(info.value(id)["role"].toInt(-1)));
                    row->setIcon(QIcon(classic::characterPortrait(root_,id))); found=true; break;
                }
            }
            if(!found) { row->setText(name+" · 未识别"); row->setToolTip("角色不在当前目录中，请重新选择。"); }
        }
        const int empty=names.indexOf(QString{});
        team->setCurrentRow(empty>=0&&empty<team->count()?empty:0);
    };
    auto readSlots = [team] {
        QStringList names;
        for (int i=0;i<team->count();++i) {
            auto name=team->item(i)->data(Qt::UserRole).toString();
            if (!name.isEmpty()) names.append(name);
        }
        return names;
    };
    auto savedSlots=std::make_shared<QHash<QString,QStringList>>();
    auto slotFocus=std::make_shared<QHash<QString,int>>();
    auto refreshOrder=std::make_shared<std::function<void()>>();
    auto updateArrows=[=]{
        slotLeft->setEnabled(team->currentRow()>0);
        slotRight->setEnabled(team->currentRow()>=0&&team->currentRow()+1<team->count());
        slotLeft->setToolTip(slotLeft->isEnabled()?"将选中角色向前移动":"当前已是第 1 位");
        slotRight->setToolTip(slotRight->isEnabled()?"将选中角色向后移动":"当前已是最后一位");
    };
    auto updateGuards=[=]{
        const bool dirty=modeDirty();
        const auto id=modeId();
        page->setProperty("pendingFormations",drafts->pending.size()+drafts->inactiveMatrix.size());
        const int matrixPending=drafts->count("MatrixTask"),otherPending=int(drafts->inactiveMatrix.size());
        modes->setProperty("matrixDrafts",matrixPending);
        modes->setProperty("matrixStableDrafts",drafts->matrixStable?matrixPending:otherPending);
        modes->setProperty("matrixExpandDrafts",drafts->matrixStable?otherPending:matrixPending);
        modeBox->setEnabled(!dirty);
        modeBox->setToolTip(dirty?"请先保存或放弃本副本的队伍草稿，再修改战斗启动方式。":"");
        discard->setEnabled(isDirty());
        discard->setToolTip(isDirty()?"放弃这支队伍尚未保存的修改":"当前队伍没有未保存的修改");
        addTeam->setEnabled(group->count()<Drafts::capacity);
        addTeam->setToolTip(addTeam->isEnabled()?"创建下一支轮战队伍":"最多配置 8 支队伍");
        updateArrows();
        if(id=="TowerTask"){
            for(int i=0;i<3;++i){
                int pending=0;
                for(int floor=0;floor<4;++floor)
                    pending+=drafts->pending.contains(Drafts::id(id,runtime::raid::floorKey(i,floor)));
                towerTabs->setTabText(i,QStringList{"左塔 · ","中塔 · ","右塔 · "}.value(i)+group->itemText(i)+(pending?" *":""));
                towerTabs->setTabToolTip(i,group->itemText(i)+(pending?QString(" · %1 层队伍未完整保存").arg(pending):QString{}));
            }
        }
        for(int row=0;row<modes->count();++row){
            const auto mode=modes->item(row)->data(Qt::UserRole).toString();
            const auto count=drafts->count(mode)+(mode=="MatrixTask"?otherPending:0);
            modes->item(row)->setData(Qt::UserRole+2,count);
            modes->item(row)->setToolTip(count?QString("有 %1 队未保存，切换副本不会丢失草稿。").arg(count):modes->item(row)->text());
        }
        modes->viewport()->update();
    };
    auto markDraft=[=](const QString &hint){
        QStringList members;
        for(int i=0;i<team->count();++i)members<<team->item(i)->data(Qt::UserRole).toString();
        drafts->pending[draftKey()]={members,team->currentRow()};
        if(*refreshOrder)(*refreshOrder)();
        updateGuards();teamStatus->setText(hint);
        {
            const auto captured=draftKey();
            QTimer::singleShot(0,page,[=]{
                if(draftKey()==captured&&isDirty()&&save->isEnabled())save->click();
            });
        }
    };
    team->onReordered=[=]{markDraft("顺序已更改，尚未保存");};
    connect(team,&QListWidget::currentRowChanged,page,[=](int row){
        updateArrows();
        if(row<0)return;
        (*slotFocus)[draftKey()]=row;
        if(isDirty())drafts->pending[draftKey()].focus=row;
    });
    auto shiftSlot = [=](int offset) {
        const int from=team->currentRow(), to=from+offset;
        if(from<0 || to<0 || to>=team->count()) return;
        auto item=team->takeItem(from);team->insertItem(to,item);team->setCurrentRow(to);
        markDraft("顺序已更改，尚未保存");
    };
    team->moveBy=shiftSlot;
    connect(slotLeft,&QToolButton::clicked,page,[=] { shiftSlot(-1); });
    connect(slotRight,&QToolButton::clicked,page,[=] { shiftSlot(1); });
    auto renderRoster = std::make_shared<std::function<void()>>();
    auto presetScope=[=]{
        const auto id=modeId();
        return id=="MatrixTask" ? id+(aurora::value(task(),"Run Stable Protocol").toBool()?"/stable":"/expansion") : id;
    };
    auto rememberTeamPreset=[=,this](const QString &name){
        auto next=uiPreferences_;auto active=next["endgame_team_active_presets"].toObject();
        active[presetScope()]=name;next["endgame_team_active_presets"]=active;
        try{writeJson(data_+"/native-ui.json",next);uiPreferences_=next;return true;}
        catch(const std::exception &e){teamStatus->setText("方案选择未保存："+errorText(e));return false;}
    };
    auto updatePresets = [=,this] {
        const auto selected=uiPreferences_["endgame_team_active_presets"].toObject().value(presetScope()).toString("默认方案");
        QSignalBlocker blocker(presets); presets->clear();presets->addItem("默认方案");
        for(const auto &value:uiPreferences_["endgame_team_presets"].toArray()) {
            const auto preset=value.toObject();
            if(preset["scope"].toString()==presetScope()&&!preset["name"].toString().isEmpty()&&preset["members"].isArray())
                presets->addItem(preset["name"].toString(),preset);
        }
        const int index=presets->findText(selected);
        presets->setCurrentIndex(index>=0?index:0);
        const bool custom=presets->currentIndex()>0;
        applyPreset->setEnabled(custom);removePreset->setEnabled(custom);
        applyPreset->setToolTip(custom?"将方案载入当前队伍":"默认使用当前副本已保存的配置");
        removePreset->setToolTip(custom?"删除选中的本机方案":"默认方案不可删除");
    };
    auto storePresets = [=,this](const QJsonArray &items) {
        const auto before=uiPreferences_["endgame_team_presets"];
        uiPreferences_["endgame_team_presets"]=items;
        try { writeJson(data_ + "/native-ui.json",uiPreferences_); updatePresets(); return true; }
        catch(const std::exception &error) { uiPreferences_["endgame_team_presets"]=before; teamStatus->setText("方案保存失败："+errorText(error)); return false; }
    };
    connect(savePreset,&QPushButton::clicked,page,[=,this] {
        const auto members=readSlots();
        if(members.isEmpty()) { teamStatus->setText("请先选择至少一名角色再保存方案"); return; }
        QSet<QString> unique;
        for(const auto &name:members) {
            bool found=false;
            for(const auto &value:catalog_["characters"].toArray()) if(value.toObject()["name"].toString()==name) { found=true; break; }
            if(!found || unique.contains(name)) { teamStatus->setText("角色缺失或重复，请先修正队伍"); return; }
            unique.insert(name);
        }
        bool accepted=false;
        const auto name=QInputDialog::getText(page,"保存队伍方案","方案名称",QLineEdit::Normal,{},&accepted).trimmed();
        if(!accepted || name.isEmpty()||name=="默认方案") return;
        auto items=uiPreferences_["endgame_team_presets"].toArray();
        int existing=-1;
        for(int i=0;i<items.size();++i)
            if(items[i].toObject()["scope"].toString()==presetScope()&&items[i].toObject()["name"].toString().compare(name,Qt::CaseInsensitive)==0) { existing=i; break; }
        if(existing>=0 && QMessageBox::question(page,"替换方案","已有同名方案，替换它？")!=QMessageBox::Yes) return;
        const QJsonObject item{{"scope",presetScope()},{"name",name},{"members",QJsonArray::fromStringList(members)}};
        if(existing>=0) items[existing]=item; else items.append(item);
        if(storePresets(items)&&rememberTeamPreset(name)) { updatePresets(); teamStatus->setText("队伍方案已另存"); }
    });
    connect(presets,&QComboBox::activated,page,[=](int index){
        if(index>=0)rememberTeamPreset(presets->itemText(index));
        applyPreset->setEnabled(index>0);removePreset->setEnabled(index>0);
    });
    connect(applyPreset,&QPushButton::clicked,page,[=] {
        const auto preset=presets->currentData().toJsonObject(); QStringList members;
        for(auto value:preset["members"].toArray()) members.append(value.toString());
        if(members.isEmpty()) { teamStatus->setText("方案不完整，无法应用"); return; }
        writeSlots(members);markDraft("已载入队伍方案 · 自动保存");
        if(*renderRoster) (*renderRoster)();
    });
    connect(removePreset,&QPushButton::clicked,page,[=,this] {
        const auto name=presets->currentText(); if(name.isEmpty()||name=="默认方案") return;
        if(QMessageBox::question(page,"删除方案","删除队伍方案“"+name+"”？")!=QMessageBox::Yes) return;
        QJsonArray result;
        for(const auto &value:uiPreferences_["endgame_team_presets"].toArray())
            if(value.toObject()["scope"].toString()!=presetScope()||value.toObject()["name"].toString()!=name) result.append(value);
        if(storePresets(result)) teamStatus->setText("队伍方案已删除");
    });
    auto directory=[this] {return runtime::raid::Directory(catalog_["characters"].toArray());};
    auto activePlan=[=]{return runtime::raid::Plan::read(modeId(),fieldValue(runtime::raid::planKey));};
    auto floorsByTower=std::make_shared<std::array<int,3>>(std::array<int,3>{-1,-1,-1});
    auto followFloor=[=]{
        const int tower=group->currentIndex();
        if(modeId()!="TowerTask"||tower<0||tower>=3)return;
        QSignalBlocker guard(towerPart);
        auto &floor=floorsByTower->at(tower);
        if(floor<0){
            const auto plan=activePlan();
            for(int f=0;f<4;++f)if(plan.towerRun(tower,f)){floor=f;break;}
            if(floor<0)floor=0;
        }
        towerPart->setCurrentIndex(floor);
    };
    auto charges=[=]{
        QHash<QString,QStringList> reserved;
        const auto prefix=modeId()+"/";
        for(auto i=drafts->pending.cbegin();i!=drafts->pending.cend();++i)
            if(i.key().startsWith(prefix))reserved.insert(i.key().mid(prefix.size()),i->members);
        return runtime::raid::account(activePlan(),directory(),runtime::raid::values(task()),
                draftKey().mid(prefix.size()),reserved,drafts->matrixRows);
    };
    auto usedElsewhere=[=] {
        const auto dir=directory();const auto plan=activePlan();const auto usage=charges();
        QHash<QString,QString> locks;
        for(const auto &id:dir.ids){
            const auto why=usage.chargeText(plan,dir,id);
            if(!why.isEmpty())locks[dir.display.value(id)]=why;
        }
        return locks;
    };
    auto checkPlan=[=]{
        const auto issue=runtime::raid::preflight(modeId(),directory(),runtime::raid::values(task()));
        if(issue.isEmpty())return true;
        teamStatus->setText(issue);teamStatus->setToolTip(issue);return false;
    };
    // Rebuild the selector from the very same per-field data used by the
    // editable deck. No selection is disabled simply because a draft exists.
    auto showOrder=[=,this] {
        {
            while(auto item=sideCards->takeAt(0)){
                if(auto widget=item->widget()){
                    widget->setObjectName({});
                    for(auto child:widget->findChildren<QWidget*>())child->setObjectName({});
                    widget->hide();widget->deleteLater();
                }
                delete item;
            }
        }
        const bool matrix=modeId()=="MatrixTask",tower=modeId()=="TowerTask";
        teamTitle->show();
        if(auto sub=banner->findChild<QLabel*>("pageSub")){
            sub->setText(tower?activePlan().sidePolicy.summary()+" · 三塔共用 10 点 / 人":
                matrix?"终焉矩阵 · 奇点扩张与稳态协议的队伍、角色体力、增幅回路分别配置":
                       "冥歌海墟：上半和下半使用独立队伍，已占用的角色自动锁定");
            sub->setToolTip(sub->text());
        }
        aurora::fitPage(page,width(),height());
        if(auto shell=centralWidget()){shell->setProperty("quietHeader",tower);if(workspaceId_=="endgame")shell->update();}
        matrixOrder->setMatrixVisible(matrix);placeMatrixTools(matrix);
        current->setVisible(!tower&&!matrix);save->hide();
        discard->show();
        save->setText("保存当前队伍");
        protocolPanel->setVisible(matrix);
        matrixFields->setVisible(matrix);
        cardsHost->setVisible(!matrix);syncTowerTabs(tower);
        band->setCurrentWidget(tower?static_cast<QWidget*>(towerTabs):matrix?protocolBand:seaBand);
        seaBand->setText(group->currentIndex()==0?"当前编辑：上半队":"当前编辑：下半队");
        sideCaption->setText(tower?"逐层配队 · 自动保存":matrix?"出战顺序":"队伍互斥 · 依次挑战");
        QStringList rows,names;
        if(matrix) {
            rows=fieldValue("Team List").split(QRegularExpression("[;；\\n]"),Qt::SkipEmptyParts);
            while(rows.size()<group->count())rows<<QString{};
            for(int i=0;i<rows.size();++i)names<<QString("#%1").arg(i+1);
        } else if (tower) {
            const auto plan=activePlan(); const auto cfg=runtime::raid::values(task());
            for(int i=0;i<4;++i) {
                rows<<plan.towerCrew(cfg,group->currentIndex(),i);
                names<<towerPart->itemText(i);
            }
        } else { rows<<fieldValue("Upper Half Team")<<fieldValue("Lower Half Team");names<<"上半"<<"下半"; }
        const int selected=tower?towerPart->currentIndex():group->currentIndex();
        if(matrix)current->setVisible(selected>=0&&!rows.value(selected).trimmed().isEmpty());
        QHash<QString,QString> id;
        for(auto v:catalog_["characters"].toArray()){
            const auto c=v.toObject();id[c["name"].toString()]=c["id"].toString();
        }
        matrix_ui::Summary matrixSummary;
        const auto matrixPlan=matrix?activePlan():runtime::raid::Plan{};
        if(matrix){
            matrixSummary.active=selected;
            matrixSummary.canAdd=group->count()<Drafts::capacity;
            matrixSummary.canReorder=!modeDirty();
            matrixSummary.stableProtocol=aurora::value(task(),"Run Stable Protocol").toBool();
            matrixSummary.canChangeProtocol=engineReady_;
            matrixSummary.total=matrixOrder->recentTotal();
            matrixSummary.circuit=matrixPlan.error.isEmpty()&&selected>=0&&selected<Drafts::capacity ?
                matrixPlan.circuitAt(selected):0;
            matrixSummary.circuitName=matrixPlan.circuitName(selected,selected);
            QSignalBlocker guard(protocol);
            protocol->setCurrentIndex(protocol->findData(matrixSummary.stableProtocol));
            protocol->setEnabled(matrixSummary.canChangeProtocol);
            protocol->setToolTip("两种协议独立计算体力，切换后保留各自的配队草稿。");
        }
        for(int i=0;i<rows.size();++i) {
            const auto field=tower?runtime::raid::floorKey(group->currentIndex(),i)
                                   :matrix?QStringLiteral("Team List"):group->itemData(i).toString();
            const auto key=Drafts::id(modeId(),field,i);
            const bool pending=drafts->pending.contains(key);
            auto members=pending?drafts->pending.value(key).members:rows[i].split(QRegularExpression("[\\s,，、/|]+"),Qt::SkipEmptyParts);
            members.removeAll(QString{});
            if(matrix) {
                matrix_ui::TeamCard card;
                card.pending=pending;
                card.created=!rows[i].trimmed().isEmpty();
                card.roleNames=members;
                card.name=members.isEmpty()?QStringLiteral("待选人"):members.first()+"队";
                if(pending)card.status="草稿";
                if(card.created)++matrixSummary.completeTeams;
                for(int k=0;k<qMin(3,int(members.size()));++k)
                    card.portraits[k]=classic::characterPortrait(root_,id.value(members[k]));
                matrixSummary.teams.append(std::move(card));
                continue;
            }
            auto pick=new FormationChoice(names[i],false,pending,int(members.size()));
            if(tower){pick->setMinimumHeight(33);pick->setMaximumHeight(48);pick->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);}
            pick->setObjectName("formationPreview"+QString::number(i));
            pick->setChecked(selected==i);pick->setProperty("planTile",true);
            pick->setProperty("pending",pending);
            auto summary=members.isEmpty()?QString("沿用当前编队"):members.join(" · ");
            if(tower){
                const auto plan=activePlan();
                const int t=group->currentIndex();
                auto action=plan.sidePolicy.action(t,i);
                using Action=decltype(action);
                summary=(action==Action::Excluded?QString("跳过 · 每人 −%1").arg(runtime::raid::cost(t,i)):
                    QString("每人 −%1").arg(runtime::raid::cost(t,i)))+" · "+
                    (members.isEmpty()?QString("未配置"):members.join(" · "));
            }
            pick->setAccessibleName(names[i]+" "+summary+(pending?" · 草稿":""));pick->setToolTip(pick->accessibleName());
            if(!members.isEmpty()){
                QPixmap strip(136,52);strip.fill(Qt::transparent);
                QPainter paint(&strip);paint.setRenderHint(QPainter::SmoothPixmapTransform);
                for(int j=0;j<std::min(3,int(members.size()));++j){
                    const auto pix=classic::characterPortrait(root_,id.value(members[j]));
                    art::paintContained(paint,pix,QRectF(j*42,1,50,50));
                }
                paint.end();pick->setIcon(QIcon(strip));pick->setIconSize(QSize(82,32));
            }
            connect(pick,&QPushButton::clicked,page,[=]{
                if(!teamSelector->isEnabled()||selected==i){pick->setChecked(selected==i);return;}
                if(tower)towerPart->setCurrentIndex(i);else group->setCurrentIndex(i);
            });
            sideCards->addWidget(pick,1);
        }
        if(matrix){
            matrixOrder->setState(std::move(matrixSummary));
            matrixScoreUpdate();
        }
    };
    *refreshOrder=showOrder;
    namespace intel=runtime::raid::intel;
    using EncounterCache=QHash<QString,QPair<QDateTime,intel::Data>>;
    const auto encounterCache=std::make_shared<EncounterCache>();
    const auto advice=std::make_shared<seasonal::recommend::Advice>();
    auto updateEncounter=[=,this]{
        const auto id=modeId();
        const bool tower=id=="TowerTask",sea=id=="WastesTask";
        infoStack->setCurrentWidget(tower||sea?static_cast<QWidget*>(encounterPanel):matrixOverview);
        seaLevel->setVisible(sea);
        const bool matrix=id=="MatrixTask";
        if(!tower&&!sea&&!matrix)return;
        const QString feed=tower?"toa":sea?"whiwa":"dpmatrix";
        if(sea&&seaLevel->currentIndex()<0){
            const auto entry=activePlan().wastes;
            const int level=entry&&entry->enabled?entry->selectedLevels().value(0,9):
                fieldValue("Target Zone")=="Regen"?7:1;
            QSignalBlocker block(seaLevel);
            seaLevel->setCurrentIndex(seaLevel->findData(level));
        }
        const auto stamp=QFileInfo(intel::path(data_,feed)).lastModified();
        auto &cache=(*encounterCache)[feed];
        if(cache.first!=stamp){cache={stamp,intel::read(data_,feed)};}
        const auto &data=cache.second;
        const bool stable=aurora::value(task(),"Run Stable Protocol").toBool();
        const int protocol=stable?1:2;
        if(matrix){
            const auto wanted=matrixRound->currentData().toInt();
            QSignalBlocker block(matrixRound);matrixRound->clear();
            for(int n=1;n<=24;++n)if(!data.enemies(intel::key(protocol,n)).isEmpty())
                matrixRound->addItem(QString("第 %1 轮").arg(n),n);
            if(!matrixRound->count())matrixRound->addItem("轮次待核实",1);
            matrixRound->setCurrentIndex(qMax(0,matrixRound->findData(wanted)));
        }
        const int level=tower?towerPart->currentIndex()+1:seaLevel->currentData().toInt();
        const int a=tower?group->currentIndex()+1:sea?level:protocol;
        const int b=tower?level:sea?group->currentIndex()+1:matrixRound->currentData().toInt();
        const auto key=intel::key(a,b);
        QString title=tower?runtime::raid::towerNames.value(a-1)+QString(" · 第 %1 层").arg(level):
           sea?group->currentIndex()==0?"本期敌情 · 上半":"本期敌情 · 下半":
           QString("%1 · 第 %2 轮 · 第 %3 队").arg(stable?"稳态":"奇点").arg(b).arg(group->currentIndex()+1);
        if(!matrix)encounterTitle->setText(title);
        QStringList effects, options;
        QString source;
        const auto plan=activePlan();
        if(sea||matrix){
            const auto game=sea?seasonal::Challenge::Sea:seasonal::Challenge::Matrix;
            const auto &catalog=seasonal::CatalogSync::shared(game,data_)->catalog();
            if(matrix){
                const bool roundOverride=b>=1&&b<=int(plan.byRound.size())&&plan.byRound[b-1];
                effects=seasonal::recommend::matrixEffects(catalog,roundOverride?QJsonObject{}:plan.seasonal,stable,group->currentIndex(),options,plan.circuitName(group->currentIndex(),b-1));
                source=effects.isEmpty()?"暂无已核对的选中回路；未选回路仅作可选参考。":"参考已配置回路，实际生效以游戏选中为准";
            }else{
                source="未确认会携带哪件信物；未配置或已用完的信物不计入。";
                if(plan.wastes&&level>=1&&level<=runtime::raid::sea::endless&&b>=1&&b<=2&&
                   seasonal::recommend::current(catalog)&&catalog.cycle==data.cycle){
                    namespace seaData=runtime::raid::sea;
                    const auto half=plan.wastes->effective(level)[b-1];
                    const auto keys=half.ranks()?half.priority:QStringList{half.token};
                    for(const auto &tokenKey:keys){
                        bool found=false;
                        for(const auto &t:plan.wastes->inventory.tokens())if(t.key==tokenKey&&!t.name.isEmpty()&&t.remaining!=0){
                            for(const auto &p:catalog.protocols)for(const auto &card:p.cards)
                                if(seaData::normalized(card.name)==seaData::normalized(t.name)){
                                    const auto plain=seasonal::recommend::plain(card.effect);
                                    if(plain.isEmpty())continue;
                                    source="按本层、本半场信物优先级参考："+card.name+"（实际携带以游戏为准）";
                                    effects<<plain;found=true;break;
                                }
                        }
                        if(found)break;
                    }
                }
            }
        }
        *advice=seasonal::recommend::build(data,key,effects);
        advice->options=options;
        const auto foes=data.enemies(key);
        const auto high=advice->high;
        const auto stretch=advice->preferred();
        QString resistance=high.isEmpty()?(advice->full?"未见明显高抗":"抗性资料不全"):intel::names(high);
        if(!advice->raised.isEmpty())resistance+=" · 额外增抗："+intel::names(advice->raised);
        QString recommendation=stretch.isEmpty()?"暂无可确认的主 C 属性优先项":
            QString("主 C：%1%2").arg(stretch.join("、"),advice->full?"":"（抗性未核全）");
        if(!advice->tags.isEmpty())recommendation+=" · "+advice->tags.mid(0,2).join(" / ");
        QString detail=title+"\n\n配队："+recommendation+"\n抗性："+resistance;
        if(!foes.isEmpty())detail+="\n"+intel::describe(foes);
        if(!source.isEmpty())detail+="\n\n"+source;
        if(!advice->effects.isEmpty())detail+="\n\n本期作用："+QString("\n• ")+advice->effects.join("\n• ");
        if(!options.isEmpty())detail+="\n\n未选回路（不参与排序）：\n• "+options.join("\n• ");
        detail+="\n\n先避已确认的高抗，再看主 C 能否吃到属性增益；条件增益按技能机制配副 C 或辅助。仅供编队参考，不会改已有队伍或出战顺序。";
        auto *button=matrix?matrixAdvice:towerBuff;
        button->setProperty("raidAdviceText",detail);
        button->setToolTip(recommendation.toHtmlEscaped());
        encounterResistance->setText("抗性："+resistance);
        encounterResistance->setAccessibleDescription(detail);
        encounterSuggestion->setText("配队："+recommendation);
        encounterSuggestion->setToolTip(detail.toHtmlEscaped());
    };
    auto updateAdviceRoster=[=]{updateEncounter();if(*renderRoster&&sort->currentIndex()==3)(*renderRoster)();};
    connect(seaLevel,&QComboBox::currentIndexChanged,page,[=]{updateAdviceRoster();});
    connect(matrixRound,&QComboBox::currentIndexChanged,page,[=]{updateAdviceRoster();});
    if(!seasonal::CatalogSync::offlineOnly())for(auto challenge:{seasonal::Challenge::Tower,seasonal::Challenge::Sea,seasonal::Challenge::Matrix}){
        auto *source=seasonal::CatalogSync::shared(challenge,data_);
        connect(source,&seasonal::CatalogSync::changed,page,[=]{updateAdviceRoster();});
    }
    auto reloadTeam = [=] {
        updateEncounter();
        const auto key = activeKey();
        const auto id=modeId();
        const auto n=group->currentIndex();
        drafts->lastGroup[id]=n;
        auto value=id=="TowerTask"?activePlan().towerCrew(runtime::raid::values(task()),n,towerPart->currentIndex()):fieldValue(key);
        if(key=="Team List")value=value.split(QRegularExpression("[;；\\n]"),Qt::SkipEmptyParts).value(n);
        if(isDirty()){
            const auto edit=drafts->pending.value(draftKey());
            writeSlots(edit.members);team->setCurrentRow(qBound(0,edit.focus,2));
            teamStatus->setText("草稿 · 尚未保存");
        }else{
            const auto ordered=value.split(QRegularExpression("[\\s,，、/|]+"),Qt::SkipEmptyParts);
            const auto remembered=savedSlots->value(draftKey());auto present=remembered;present.removeAll(QString{});
            const bool same=!remembered.isEmpty()&&present==ordered;
            writeSlots(same?remembered:ordered);
            if(same&&slotFocus->contains(draftKey()))
                team->setCurrentRow(qBound(0,slotFocus->value(draftKey()),2));
            teamStatus->setText(modeDirty()?QString("另有 %1 队草稿").arg(drafts->count(id)):
                value.isEmpty()?id=="TowerTask"?"为本层选择 1～3 名角色":id=="MatrixTask"?"点击角色组队":"沿用当前编队":"队伍已保存");
        }
        const auto other=usedElsewhere();
        for(const auto &name:readSlots())if(other.contains(name)){teamStatus->setText("冲突："+name+" · "+other[name]);break;}
        showOrder();updateGuards();
    };
    *renderRoster = [=, this] {
        const auto used=usedElsewhere();
        QVector<QJsonObject> candidates;
        const auto query = search->text().trimmed();
        for (auto value : catalog_["characters"].toArray()) {
            auto c=value.toObject();
            const auto meta=info.value(c["id"].toString());
            const int element=meta["element"].toInt(-1),role=meta["role"].toInt(-1);
            if(elements->currentIndex()>0&&elements->currentData().toInt()!=element)continue;
            if(roles->currentIndex()>0&&roles->currentData().toInt()!=role)continue;
            if (query.isEmpty() || c["name"].toString().contains(query, Qt::CaseInsensitive) || c["id"].toString().contains(query, Qt::CaseInsensitive)
                ||(roleAtlas_&&roleAtlas_->searchMatch(c["id"].toString(),query))) candidates.append(c);
        }
        if (sort->currentIndex() == 1) {
            const auto &recent=*recentOrder;
            std::stable_sort(candidates.begin(), candidates.end(), [&recent](const auto &a,const auto &b) {
                const int ai=recent.indexOf(a["id"].toString()), bi=recent.indexOf(b["id"].toString());
                return (ai<0 ? INT_MAX : ai) < (bi<0 ? INT_MAX : bi);
            });
        } else if (sort->currentIndex() == 2)
            std::sort(candidates.begin(), candidates.end(), [](const auto &a,const auto &b) { return QString::compare(a["id"].toString(), b["id"].toString(), Qt::CaseInsensitive) < 0; });
        else if(sort->currentIndex()==3){
            // Only known main-output roles are ranked by elemental matchup.
            // Do not pretend shared element alone predicts a support's synergy.
            const auto rank=[&](const QJsonObject &row){
                const auto m=info.value(row["id"].toString());
                const auto role=m["role"].toInt(-1);
                return role==0?std::pair{0,-advice->rank(m["element"].toInt(-1))}:
                    std::pair{role<0?3:role,0};
            };
            std::stable_sort(candidates.begin(),candidates.end(),[&](const auto &a,const auto &b){return rank(a)<rank(b);});
        }
        const auto dir=directory();const auto plan=activePlan();const auto usage=charges();
        const auto chosen=readSlots();
        const auto mode=modeId();const bool tower=mode=="TowerTask",matrix=mode=="MatrixTask";
        const int cardHeight=matrix?45:48;
        rosterArea->setFixedHeight(154);
        while(roster->members.size()<candidates.size())createCard(int(roster->members.size()));
        roster->reflow(int(candidates.size()),cardHeight);
        const auto suffix=tower?(usage.activeCost?QString("本队每人 −%1").arg(usage.activeCost):QString("本次不出战")):
            matrix?(drafts->matrixStable?"稳态 · 每队 −1":"奇点 · 每队 −1"):"上下互斥";
        count->setText(QString("%1 人 · %2").arg(candidates.size()).arg(suffix));
        count->setToolTip(tower?"左 / 右按层扣 1、2、3、4；中塔每层扣 5。每名角色三塔共用 10 点，其他队草稿也会占用。":
            matrix?"奇点与稳态分开计数。主 / 副 C 1 次，辅助 2 次。每队扣一次，和槽位无关；可按本期实际规则设置个别例外。":"另一半已选的角色不能重复使用。");
        for(int n=0;n<candidates.size();++n) {
            auto button=roster->members[n];
            const auto c=candidates[n];const auto id=c["id"].toString();
            button->setText(c["name"].toString());
            const auto name=c["name"].toString();const auto where=used.value(name);
            const auto meta=info.value(id);
            const int element=meta["element"].toInt(-1),role=meta["role"].toInt(-1);
            const auto limit=plan.limit(dir,id),spent=usage.spent.value(id);
            const int remaining=qMax(0,limit-spent-(chosen.contains(name)?usage.activeCost:0));
            button->setProperty("budgetLimit",limit);button->setProperty("budgetUsedElsewhere",spent);
            button->setProperty("budgetCost",usage.activeCost);button->setProperty("budgetRemaining",remaining);
            QStringList tags;
            if(tower||matrix)tags<<QString("余 %1/%2").arg(remaining).arg(limit);
            else if(element>=0)tags<<elementNames.value(element);
            if(role>=0)tags<<jobNames.value(role);
            button->setProperty("characterTags",tags.join(" · "));button->setProperty("element",element);
            button->setProperty("usedBy",where);button->setEnabled(where.isEmpty()||chosen.contains(name));
            const QString compact=tower?QString("余%1 需%2").arg(qMax(0,limit-spent)).arg(usage.activeCost)
                :matrix?QString("已用 %1/%2").arg(spent).arg(limit):where;
            button->setProperty("lockCaption",compact);
            button->setProperty("matrixRoster",matrix);
            button->setProperty("formationOwners",usage.owners.value(id));
            QString hint=name;
            if(element>=0)hint+=" · "+elementNames.value(element);
            if(role>=0)hint+=" · "+jobNames.value(role);
            if(!where.isEmpty())hint+="\n"+where;
            if(tower||matrix){
                hint+=QString("\n其他队已用 %1 / %2 · 本队消耗 %3 · %4剩余 %5").arg(spent).arg(limit).arg(usage.activeCost)
                    .arg(chosen.contains(name)?"本队计入后":"当前").arg(remaining);
                if(spent)hint+="\n"+usage.owners.value(id).join("、");
            }
            button->setToolTip(hint);button->setAccessibleName(hint);button->update();
            button->setProperty("characterName",name);
            if(button->property("sourceRole").toString()!=id){
                button->setProperty("sourceRole",id);
                button->setIcon(QIcon(classic::characterPortrait(root_,id)));
            }
            button->setProperty("characterId",id);button->setChecked(chosen.contains(name));
        }
        rosterStack->setCurrentWidget(candidates.isEmpty()?static_cast<QWidget*>(noCharacters):rosterScroll);
    };
    roster->pick=[=,this](QToolButton *button){
        const auto name=button->property("characterName").toString();
        if (name.isEmpty() || !team->currentItem()) return;
        for(int i=0;i<team->count();++i){
            auto slot=team->item(i);
            if(slot->data(Qt::UserRole).toString()!=name)continue;
            slot->setText("空槽位");slot->setIcon({});slot->setToolTip({});
            for(int role=Qt::UserRole;role<=Qt::UserRole+2;++role)slot->setData(role,{});
            team->setCurrentRow(i);
            (*renderRoster)();markDraft("已移出 · 正在自动保存");return;
        }
        auto item=team->currentItem();
        item->setToolTip({});item->setText(name); item->setData(Qt::UserRole,name); item->setIcon(button->icon());
        const auto characterId=button->property("characterId").toString();item->setData(Qt::UserRole+1,characterId);item->setData(Qt::UserRole+2,jobNames.value(info.value(characterId)["role"].toInt(-1)));
        QStringList recent;
        const auto selectedId=button->property("characterId").toString();
        if(!selectedId.isEmpty()) recent.append(selectedId);
        for(auto value:uiPreferences_["endgame_recent_characters"].toArray())
            if(!recent.contains(value.toString()) && recent.size()<catalog_["characters"].toArray().size()) recent.append(value.toString());
        uiPreferences_["endgame_recent_characters"]=QJsonArray::fromStringList(recent);
        try { writeJson(data_ + "/native-ui.json", uiPreferences_); } catch(const std::exception &error) { log(errorText(error)); }
        if(sort->currentIndex()==1){snapshotRecent();rosterScroll->toTop();}
        (*renderRoster)();
        const int row=team->currentRow();
        for(int offset=1;offset<team->count();++offset){
            const int target=(row+offset)%team->count();
            if(team->item(target)->data(Qt::UserRole).toString().isEmpty()){team->setCurrentRow(target);break;}
        }
        markDraft(QString("已选 %1 人 · 自动保存").arg(readSlots().size()));
    };
    connect(team->model(),&QAbstractItemModel::rowsMoved,page,[=]{markDraft("顺序已更改，尚未保存");});
    connect(current,&QPushButton::clicked,page,[=]{
        if(modeId()=="MatrixTask"&&QMessageBox::question(page,"移除此队","移除当前队伍，并更新队伍关联的回路配置？",
             QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        writeSlots({});markDraft(modeId()=="MatrixTask"?"正在移除此队…":"正在清空已保存队伍…");
        save->click();
        (*renderRoster)();
    });
    connect(discard,&QPushButton::clicked,page,[=]{
        const int row=group->currentIndex();
        if(modeId()=="MatrixTask"&&row>=Drafts::matrixPreviewSlots&&row>=fieldValue("Team List").split(QRegularExpression("[;；\\n]"),Qt::SkipEmptyParts).size()){
            drafts->eraseMatrix(row);
            QSignalBlocker block(group);
            if(group->count()>1)group->removeItem(row);
            for(int i=0;i<group->count();++i){
                group->setItemText(i,QString("第 %1 队").arg(i+1));group->setItemData(i,i,Qt::UserRole+1);
            }
            group->setCurrentIndex(drafts->lastGroup.value("MatrixTask"));
        }else drafts->pending.remove(draftKey());
        reloadTeam();(*renderRoster)();
    });
    connect(addTeam,&QPushButton::clicked,page,[=]{
        if(modeId()!="MatrixTask")return;
        const int n=group->count();
        if(n>=Drafts::capacity){teamStatus->setText("最多配置 8 支队伍");return;}
        drafts->matrixRows=n+1;
        group->addItem(QString("第 %1 队").arg(n+1),"Team List");group->setItemData(n,n,Qt::UserRole+1);
        group->setCurrentIndex(n);
        teamStatus->setText(QString("第 %1 队 · 请选择角色").arg(n+1));
    });
    connect(save, &QPushButton::clicked, page, [=, this] {
        const auto id=modeId(), key=activeKey();
        if(pendingFieldWrites_)return;
        if (id.isEmpty() || key.isEmpty() || !engineReady_) { teamStatus->setText("任务引擎尚未就绪"); return; }
        auto members=readSlots();
        if(!activePlan().error.isEmpty()){teamStatus->setText(activePlan().error);return;}
        QSet<QString> unique;
        const auto used=usedElsewhere();
        for(const auto &name:members) {
            if(used.contains(name)){const auto issue=name+" · "+used.value(name);teamStatus->setText(issue);teamStatus->setToolTip(issue);return;}
            bool found=false;
            for(const auto &value:catalog_["characters"].toArray())
                if(value.toObject()["name"].toString()==name) { found=true; break; }
            if(!found || unique.contains(name)) { teamStatus->setText("角色未识别或重复："+name+"，请重新选择"); return; }
            unique.insert(name);
        }
        QString result=members.join(',');
        const auto savedDraft=draftKey();
        const auto savedRow=group->currentIndex();
        const bool removeMatrix=key=="Team List"&&members.isEmpty();
        int matrixWriteRow=savedRow;
        if (key == "Team List") {
            auto teams=fieldValue(key).split(QRegularExpression("[;；\\n]"), Qt::SkipEmptyParts);
            const int n=group->currentData(Qt::UserRole+1).toInt();
            if(result.isEmpty()) {
                if(n<teams.size())teams.removeAt(n);
                else if(isDirty()){discard->click();teamStatus->setText("已移除未保存的队伍");return;}
                else{teamStatus->setText("请至少选择一名角色");return;}
            } else if(n>=teams.size()) {
                // Empty previews are not stored as teams. Append to the dense
                // execution order even if the user entered through preview slot 4.
                matrixWriteRow=int(teams.size());teams.append(result);
            }else teams[n]=result;
            result=teams.join(';');
        }
        auto setEditing = [=,this](bool enabled) {
            // Lock only during the actual write. An idle draft never locks
            // navigation; the callback refers to the originating field.
            for(auto w:QList<QWidget*>{middle,modes,presetsPanel,modeBox,enqueue})w->setEnabled(enabled);
            if(enabled){
                updatePresets();updateGuards();
                if(runtime::raid::values(task()).value("Battle Start Mode")=="off")enqueue->setEnabled(property("queueEditingTask").toString()==id);
            }
            refreshEndgameRun_();
        };
        setEditing(false);
        teamStatus->setText("正在保存…"); ++pendingFieldWrites_;
        QJsonObject writeRequest{{"op","task_config"},{"task",id},{"key",key},{"value",result}};
        if(id=="TowerTask") {
            auto plan=activePlan();
            if(!plan.setTowerCrew(runtime::raid::values(task()),savedRow,towerPart->currentIndex(),result)){
                --pendingFieldWrites_;setEditing(true);teamStatus->setText("无法保存该层队伍");return;
            }
            writeRequest["key"]=runtime::raid::planKey;
            writeRequest["value"]=plan.encode();
        }
        if(key=="Team List")writeRequest["matrix_edit"]=QJsonObject{{"op",removeMatrix?"remove":"edit"},
                                               {"from",matrixWriteRow},{"expected",fieldValue(key)}};
        send(writeRequest,[=,this](auto c) {
            --pendingFieldWrites_;
            if(removeMatrix){drafts->eraseMatrix(savedRow);savedSlots->clear();slotFocus->clear();}
            else {
                const auto edit=drafts->pending.take(savedDraft);
                auto savedKey=savedDraft;
                if(key=="Team List"&&matrixWriteRow!=savedRow){
                    savedKey=Drafts::matrix(matrixWriteRow);
                    if(drafts->pending.contains(savedKey))
                        drafts->pending[savedDraft]=drafts->pending.take(savedKey);
                    drafts->lastGroup[id]=matrixWriteRow;
                }
                (*savedSlots)[savedKey]=edit.members;
                (*slotFocus)[savedKey]=edit.focus;
            }
            setCatalog(c);setEditing(true);
            if(refreshEndgame_)refreshEndgame_();
            teamStatus->setText(modeDirty()?QString("另有 %1 队未保存").arg(drafts->count(id)):
                removeMatrix?"已移除此队":result.isEmpty()?(id=="TowerTask"?"已清空本层队伍":"已沿用当前编队"):"已保存当前队伍");
        },[=,this](const QString &error){
            --pendingFieldWrites_;setEditing(true);teamStatus->setText("保存失败："+error);
            save->setText("重试保存");save->show();
        });
    });
    connect(group, &QComboBox::currentIndexChanged, page, [=](int) {
        followFloor(); reloadTeam(); (*renderRoster)();
    });
    connect(towerPart,&QComboBox::currentIndexChanged,page,[=](int floor){
        if(modeId()!="TowerTask"||group->currentIndex()<0||group->currentIndex()>=3)return;
        floorsByTower->at(group->currentIndex())=floor;
        reloadTeam();(*renderRoster)();
    });
    connect(elements,&QComboBox::currentIndexChanged,page,[=]{rosterScroll->toTop();(*renderRoster)();});
    connect(roles,&QComboBox::currentIndexChanged,page,[=]{rosterScroll->toTop();(*renderRoster)();});
    connect(search, &QLineEdit::textChanged, page, [=] { rosterScroll->toTop(); (*renderRoster)(); });
    connect(sort, &QComboBox::currentIndexChanged, page, [=](int n) { if(n==1)snapshotRecent();rosterScroll->toTop(); (*renderRoster)(); });
    connect(sort, &QComboBox::activated, page, [=,this](int selected) {
        uiPreferences_["endgame_sort"]=selected;
        try { writeJson(data_ + "/native-ui.json",uiPreferences_); } catch(const std::exception &error) { log(errorText(error)); }
    });
    connect(run, &QPushButton::clicked, page, [=, this] {
        const auto id=modeId();
        const auto state=runState();
        auto message=[&](const QString &msg){(*runMessages)[id]=msg;refreshEndgameRun_();};
        if(state==3||taskQueue_.running()||!taskQueue_.activeId().isEmpty()||taskQueue_.waitingForIdle())return;
        if(state!=0){
            const bool beforeDispatch=pendingStart_&&pendingStart_->task==id;
            if(state==4){stopTask();message("已取消自动重试");return;}
            if(!beforeDispatch){
                endgameStoppingTask_=id;
                QTimer::singleShot(5000,run,[=,this]{
                    if(endgameStoppingTask_!=id)return;
                    endgameStoppingTask_.clear();
                    (*runMessages)[id]="尚未确认停止；如仍在运行，可再次点击停止。";
                    refreshEndgameRun_();
                });
            }
            message(state==1?"已取消副本启动":"副本任务已停止");
            stopTask();refreshEndgameRun_();
            return;
        }
        if(pendingFieldWrites_>0){message("正在自动保存设置，请稍候再启动。");return;}
        if(modeDirty()){message("请先保存本副本的队伍");return;}
        if(!checkPlan()){message(teamStatus->text());return;}
        if(teamOperation_){message("正在切换工坊队伍代码，请稍候。");return;}
        runMessages->remove(id);
        startTask(id);
        refreshEndgameRun_();
    });
    connect(enqueue, &QPushButton::clicked, page, [=,this] {
        if(property("queueEditingTask").toString()==modeId()){
            if(pendingFieldWrites_>0){teamStatus->setText("请等待配置同步完成");return;}
            navigate("queue");return;
        }
        if (modeDirty() || pendingFieldWrites_>0) {
            teamStatus->setText("请先保存当前配置，再加入队列");
            return;
        }
        if(!checkPlan())return;
        if (enqueueTask(modeId())) navigate("queue");
        else teamStatus->setText("当前副本无法加入队列");
    });
    auto load = [=, this] {
        const auto id=modeId(); const auto entry=task();
        const bool returning=property("queueEditingTask").toString()==id;
        enqueue->setText(returning?"返回队列":"加入队列");
        classic::setFluentIcon(enqueue,returning?"BookShelf":"Add");
        planButton->setText(id=="TowerTask"?"楼层与体力":id=="WastesTask"?"信物与增益":"次数与增益");
        planButton->setToolTip(activePlan().describe());
        if(id=="WastesTask")planButton->setText("分层与信物");
        const auto startMode=fieldValue("Battle Start Mode");
        const bool legacyMode=startMode=="legacy";
        const bool inherited=startMode=="inherit";
        const auto effective=runtime::raid::values(entry).value("Battle Start Mode").toString();
        const bool off=effective=="off";
        {
            QSignalBlocker block(modeButtons);
            modeButtons->setExclusive(false);
            automatic->setChecked(startMode == "recognition");
            forced->setChecked(startMode == "forced_f");
            inheritBattle->setChecked(inherited);
            disableBattle->setChecked(startMode=="off");
            modeButtons->setExclusive(true);
        }
        warning->setProperty("battleSummary",inherited
            ? (off?"全局：已关闭":effective=="forced_f"?"全局：按 F 开启战斗":"全局：自动战斗")
            : off?"本副本已关闭 · 不影响其他副本":legacyMode?"本副本沿用旧版开关":
              startMode=="forced_f"?"本副本：按 F 开启战斗":"本副本：自动战斗");
        refreshEndgameRun_();
        if(id=="MatrixTask")matrixFields->sync(entry);
        restoreLegacy->setVisible(!legacyMode||id=="MatrixTask");
        restoreLegacy->setEnabled(!legacyMode);
        restoreLegacy->setText(id=="MatrixTask"&&legacyMode?"当前沿用旧版设置":"恢复旧版战斗配置");
        {           QSignalBlocker block(group); group->clear();
          if (id=="TowerTask") {
              group->addItem("残响之塔", "Echo Tower Team"); group->addItem("深境之塔", "Resonance Tower Team"); group->addItem("回音之塔", "Overdrive Tower Team");
          } else if (id=="WastesTask") {
              group->addItem("上半队", "Upper Half Team"); group->addItem("下半队", "Lower Half Team");
          } else {
              auto teams=fieldValue("Team List").split(QRegularExpression("[;；\\n]"), Qt::SkipEmptyParts);
              drafts->activateMatrix(aurora::value(entry,runtime::raid::matrixProtocolKey).toBool(),int(teams.size()));
              for (int i=0;i<drafts->matrixRows;++i) { group->addItem(QString("第 %1 队").arg(i+1), "Team List"); group->setItemData(i,i,Qt::UserRole+1); }
          }
          group->setCurrentIndex(qBound(0,drafts->lastGroup.value(id),group->count()-1));
        }
        const bool hasHalves=id=="WastesTask";
        const auto seaPlan=hasHalves?activePlan().wastes:std::nullopt;
        const bool byLevel=seaPlan&&seaPlan->enabled;
        teamTitle->setText(id=="TowerTask"?"队伍配置 · 逆境深塔":hasHalves?"队伍配置 · 冥歌海墟":"队伍配置 · 终焉矩阵");
        if(byLevel)teamTitle->setText("冥歌海墟 · 默认队伍");
        const QString prefix=id=="TowerTask"?"逆境深塔":id=="WastesTask"?"冥歌海墟":
             aurora::value(task(),"Run Stable Protocol").toBool()?"终焉矩阵 · 稳态":"终焉矩阵 · 奇点";
        presetTitle->setText(prefix+"配置方案");
        followFloor();
        current->setText(id=="MatrixTask"?"移除此队":"沿用当前编队");
        group->hide(); // Internal model; team cards are the actual selector.
        addTeam->setVisible(id == "MatrixTask");
        reloadTeam();
        QJsonArray fields, advancedFields;
        for (auto value : entry["fields"].toArray()) {
            const auto key=value.toObject()["key"].toString();
            if (key==runtime::raid::planKey || key.endsWith(" Team") || key=="Team List" || key=="Battle Start Mode" || key=="Split Tower Teams") continue;
            if (byLevel&&key=="Target Zone")continue;
            if (id=="MatrixTask" && (key=="Run Stable Protocol"||matrixFields->handles(key)))continue;
            if (key=="Start with F" || key=="Auto Combat") {
                if (legacyMode) advancedFields.append(value);
            } else if (key=="Auto Close Abyss Character Intro") advancedFields.append(value);
            else fields.append(value);
        }
        advancedTitle->setVisible(!advancedFields.isEmpty());
        advancedHost->setVisible(!advancedFields.isEmpty());
        auto saveField = [=,this](QString key,QJsonValue value) {
            ++pendingFieldWrites_;
            send({{"op","task_config"},{"task",id},{"key",key},{"value",value}}, [=,this](auto c) { --pendingFieldWrites_; setCatalog(c); },
                 [=,this](const QString &error) { --pendingFieldWrites_; teamStatus->setText("设置保存失败："+error); });
        };
        for (const auto &pair : {qMakePair(fieldsHost, fields), qMakePair(advancedHost, advancedFields)}) {
            buildFields(pair.first, pair.second, saveField);
            // The generic slider editor is 232 px wide before its label. Here
            // the *whole* row can be 250 px. Reserve the input's real width,
            // let the slider use the remainder, and keep the original ranges,
            // step values, field keys, precision and callbacks untouched.
            for (int i=0;i<pair.first->layout()->count();++i){
                auto row=pair.first->layout()->itemAt(i)->widget();
                if(!row)continue;
                if(auto slider=row->findChild<QSlider*>()){
                    auto editor=slider->parentWidget();
                    if(auto number=editor->findChild<QAbstractSpinBox*>()){
                        editor->layout()->setSpacing(6);
                        slider->setMinimumWidth(34);
                        number->setFixedWidth(122);
                        number->setStyleSheet("QAbstractSpinBox { padding:5px 5px; }");
                        editor->setMinimumWidth(162);
                        if(auto caption=row->findChild<QLabel*>()){
                            if(number->objectName()=="field-F Start Delay")caption->setText("F 后等待");
                            if(number->objectName()=="field-F Grace Timeout")caption->setText("未锁定保护");
                            if(number->objectName()=="field-Retry Count")caption->setText("失败重试");
                        }
                    }
                }
                row->show();
            }
        }
        updatePresets(); (*renderRoster)();
        enqueue->setEnabled(returning||(!entry.isEmpty()&&!off));
        enqueue->setToolTip(returning?"返回原队列；不会重复添加任务或自动改写快照。":off?"战斗已关闭，请先选择启动方式":"");
        refreshEndgameRun_();
    };
    auto openPlanner=[=,this]{
        if(!engineReady_||pendingFieldWrites_){teamStatus->setText("请等待配置同步完成");return;}
        const auto mode=modeId();
        auto store=[this](const QJsonArray &items,QString &error){
            auto next=uiPreferences_;next["raid_stage_presets"]=items;
            try{writeJson(data_+"/native-ui.json",next);uiPreferences_=next;return true;}
            catch(const std::exception &e){error=errorText(e);return false;}
        };
        aurora::RaidPlanner editor(this,mode,directory(),runtime::raid::values(task()),
            uiPreferences_["raid_stage_presets"].toArray(),store,data_,group->currentIndex());
        if(activePlan().error.isEmpty()){
            editor.enableAutoSave([=,this](const QString &raw,std::function<void(QString)> done){
                ++pendingFieldWrites_;
                send({{"op","task_config"},{"task",mode},{"key",runtime::raid::planKey},{"value",raw}},
                    [this,done](auto catalog){--pendingFieldWrites_;setCatalog(catalog);done({});},
                    [this,done](const QString &error){--pendingFieldWrites_;done(error);});
            });
            editor.exec();
            load();
            planButton->setToolTip(activePlan().describe());
            return;
        }
        if(editor.exec()!=QDialog::Accepted)return;
        const auto raw=editor.resultData();
        // Do not let a new selection race the profile write.
        page->setEnabled(false);++pendingFieldWrites_;
        send({{"op","task_config"},{"task",mode},{"key",runtime::raid::planKey},{"value",raw}},
             [=,this](auto catalog){
                 --pendingFieldWrites_;setCatalog(catalog);page->setEnabled(true);load();
                 const auto hint=activePlan().describe();planButton->setToolTip(hint);
                 teamStatus->setText("规划已保存");teamStatus->setToolTip(hint);
             },[=,this](const QString &error){
                 --pendingFieldWrites_;page->setEnabled(true);teamStatus->setText("规划保存失败："+error);teamStatus->setToolTip(error);
             });
    };
    connect(planButton,&QPushButton::clicked,page,[=]{openPlanner();});
    matrixOrder->selectTeam=[=](int n){
        if(modeId()=="MatrixTask"&&teamSelector->isEnabled()&&n>=0&&n<group->count())group->setCurrentIndex(n);
    };
    matrixOrder->editTeam=[=](int n){
        if(modeId()!="MatrixTask"||n!=group->currentIndex())return;
        for (int i=0;i<team->count();++i)
            if(team->item(i)->data(Qt::UserRole).toString().isEmpty()){team->setCurrentRow(i);break;}
        team->setFocus(Qt::OtherFocusReason);
        teamStatus->setText(QString("第 %1 队 · 点击角色位替换，拖动调序").arg(n+1));
    };
    matrixOrder->editRoute=[=]{planButton->click();};
    matrixOrder->showScore=[=,this]{navigate("logs");};
    auto selectProtocol=[=,this](bool stable){
        if(modeId()!="MatrixTask")return;
        const bool currentProtocol=aurora::value(task(),"Run Stable Protocol").toBool();
        if(currentProtocol==stable)return;
        if(!engineReady_||pendingFieldWrites_>0){
            QSignalBlocker guard(protocol);protocol->setCurrentIndex(protocol->findData(currentProtocol));
            teamStatus->setText("请等待配置同步完成");return;
        }
        ++pendingFieldWrites_;page->setEnabled(false);
        send({{"op","task_config"},{"task","MatrixTask"},{"key","Run Stable Protocol"},{"value",stable}},
             [=,this](auto catalog){
                 --pendingFieldWrites_;setCatalog(catalog);page->setEnabled(true);
                 load();
                 if(!modeDirty())teamStatus->setText(stable?"稳态 · 独立配队":"奇点 · 独立配队");
             },[=,this](const QString &error){
                 --pendingFieldWrites_;page->setEnabled(true);showOrder();
                 teamStatus->setText("协议保存失败："+error);teamStatus->setToolTip(error);
             });
    };
    matrixFields->save=[=,this](const QString &key,QJsonValue value){
        if(modeId()!="MatrixTask"||!matrixFields->handles(key))return;
        if(aurora::value(task(),key)==value)return;
        if(!engineReady_||pendingFieldWrites_>0){
            matrixFields->sync(task());teamStatus->setText("请等待配置同步完成");return;
        }
        ++pendingFieldWrites_;matrixFields->setEnabled(false);
        send({{"op","task_config"},{"task","MatrixTask"},{"key",key},{"value",value}},
             [=,this](auto catalog){
                 --pendingFieldWrites_;setCatalog(catalog);matrixFields->setEnabled(true);
                 if(modeId()=="MatrixTask"){matrixFields->sync(task());teamStatus->setText("挑战参数已保存");}
             },[=,this](const QString &error){
                 --pendingFieldWrites_;matrixFields->setEnabled(true);
                 if(modeId()=="MatrixTask"){
                     matrixFields->sync(task());teamStatus->setText("参数保存失败："+error);teamStatus->setToolTip(error);
                 }
             });
    };
    matrixOrder->chooseStable=selectProtocol;
    connect(protocol,&QComboBox::activated,page,[=](int index){if(index>=0)selectProtocol(protocol->itemData(index).toBool());});
    matrixOrder->moveTeam=[=,this](int from,int to){
        if(modeDirty()||pendingFieldWrites_>0||modeId()!="MatrixTask"){teamStatus->setText("请先保存当前队伍");return;}
        auto rows=fieldValue("Team List").split(QRegularExpression("[;；\\n]"),Qt::SkipEmptyParts);
        if(from<0||from>=rows.size()||to<0||to>=rows.size())return;
        rows.move(from,to);middle->setEnabled(false);modes->setEnabled(false);++pendingFieldWrites_;
        const QJsonObject edit{{"op","move"},{"from",from},{"to",to},{"expected",fieldValue("Team List")}};
        send({{"op","task_config"},{"task","MatrixTask"},{"key","Team List"},{"value",rows.join(';')},{"matrix_edit",edit}},
        [=,this](auto c){--pendingFieldWrites_;setCatalog(c);middle->setEnabled(true);modes->setEnabled(true);load();group->setCurrentIndex(to);},
        [=,this](const QString &e){--pendingFieldWrites_;middle->setEnabled(true);modes->setEnabled(true);teamStatus->setText(e);});
    };
    connect(modes, &QListWidget::currentRowChanged, page, [=](int) { rosterScroll->toTop();load(); });
    auto saveMode = [=,this](const QString &value) {
        const auto id=modeId();
        if (id.isEmpty() || !engineReady_) { warning->setText("任务引擎尚未就绪，无法保存启动方式。"); load(); return; }
        modeBox->setEnabled(false);enqueue->setEnabled(false); ++pendingFieldWrites_;
        send({{"op","task_config"},{"task",id},{"key","Battle Start Mode"},
              {"value", value}},
             [=,this](auto c) { --pendingFieldWrites_; setCatalog(c); modeBox->setEnabled(true); load(); },
             [=,this](const QString &error) { --pendingFieldWrites_; modeBox->setEnabled(true); load(); warning->setText("保存失败："+error); });
    };
    connect(modeButtons, &QButtonGroup::idClicked, page, [=](int selected) {
        const auto raw=fieldValue("Battle Start Mode");
        const auto target=selected==3?QStringLiteral("inherit"):selected==4?QStringLiteral("off")
            :runtime::selectedBattleMode(raw,selected==1?"recognition":"forced_f");
        if(target!=raw)saveMode(target);
    });
    connect(restoreLegacy, &QPushButton::clicked, page, [=] { saveMode("legacy"); });
    refreshEndgame_ = [=] { load(); };
    modes->setCurrentRow(0);
    return page;
}
} // namespace okww
