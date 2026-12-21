#pragma once
#include "control_theme.hpp"
#include <QtWidgets>
#include <algorithm>
#include <array>
#include <functional>
#include <utility>

namespace okww::matrix_ui {

// Only the planning surface is represented here. The caller owns the teams,
// limits, scoring, active strategy and persisted snapshots.
struct TeamCard {
    QString name;
    QStringList roleNames;
    std::array<QPixmap, 3> portraits;
    QString status; // Actual draft or settlement state; never simulated.
    bool pending=false;
    bool created=true;
};
struct Summary {
    QList<TeamCard> teams;
    int active = 0; // zero-based
    bool stableProtocol = false;
    QString total;
    QStringList bosses;
    QString circuitName;
    int circuit = 0; // 1–4 as resolved by Plan::circuitAt.
    int completeTeams = 0;
    bool canAdd = true;
    bool canReorder = true;
    bool canChangeProtocol = true;
};

// Positions are based on the approved 770 x 510 centre pane. Keep the
// header independent of sizeHint, status text and the number of teams.
struct Geometry {
    QRect title, subtitle, score, sequence, add, route;
    std::array<QRect, 2> protocol;
    std::array<QRect, 4> cards;
    int px = 14;

    explicit Geometry(const QSize &size) {
        const double sx = size.width() / 770.0, sy = size.height() / 192.0;
        auto box = [&](int x, int y, int width, int height) {
            return QRect(qRound(x*sx), qRound(y*sy),
                         qRound((x+width)*sx)-qRound(x*sx),
                         qRound((y+height)*sy)-qRound(y*sy));
        };
        title = box(16, 0, 83, 53);
        subtitle = box(99, 0, 83, 53);
        protocol[0] = box(185, 14, 78, 27);
        protocol[1] = box(263, 14, 78, 27);
        score = box(413, 13, 341, 28);
        sequence = box(16, 55, 738, 39);
        for (int i=0; i<4; ++i)
            cards[i] = box(16 + i*166, 96, 141, 54);
        add = box(664, 96, 90, 54);
        route = box(16, 159, 738, 32);
        px = qBound(11, qRound(qMin(sx,sy)*14), 18);
    }
};

class Rail final : public QWidget {
  public:
    std::function<void(int)> selectTeam, editTeam;
    std::function<void(int,int)> moveTeam;
    std::function<void(bool)> chooseStable;
    std::function<void()> editRoute, showScore;
    QPushButton *addAction() const { return add_; }
    void mountVertical(QHBoxLayout *protocolRow,QVBoxLayout *info){
        vertical_=true;
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        for(const int index:{1,0}){auto *choice=choices_[index];choice->setFixedHeight(26);protocolRow->addWidget(choice,1);}
        for(auto action:{score_,route_}){action->setFixedHeight(28);info->addWidget(action);}
        setToolTip("矩阵出战顺序。滚轮或 PgUp / PgDn 切组；拖动、Alt + ↑ / ↓ 调序。");
        positionControls();
    }
    void setMatrixVisible(bool show){
        matrixVisible_=show;
        setVisible(show);
        refreshCards();
    }
    void setRecentTotal(QString total){
        if (total==state_.total) return;
        state_.total=std::move(total);
        refreshScore();
    }
    QString recentTotal() const {return state_.total;}

    explicit Rail(QWidget *parent=nullptr): QWidget(parent) {
        setObjectName("matrixPlanRail");
        // The surrounding Qt theme assigns padding/minimum heights to every
        // QPushButton. This rail paints its own contents in measured slots.
        setStyleSheet(QStringLiteral(
            "QWidget#matrixPlanRail QPushButton { min-height:0; min-width:0; "
            "padding:0; border:0; margin:0; }"));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        for (int i=0;i<4;++i) {
            buttons_[i] = control(QString("matrixTeamCard%1").arg(i+1), [this,i](QPainter &p) { drawCard(p,i); });
            buttons_[i]->installEventFilter(this);
            buttons_[i]->setCheckable(true);
            buttons_[i]->setProperty("planTile",true);
            buttons_[i]->setProperty("matrixSlot",i);
            connect(buttons_[i], &QAbstractButton::clicked, this,[this,i] {
                const int index = page_+i;
                if (index >= state_.teams.size())
                    return;
                auto fn = state_.active == index ? editTeam : selectTeam;
                if (fn)
                    fn(index);
            });
        }
        for (int i=0;i<2;++i) {
            choices_[i] = control(i ? "matrixProtocolStable" : "matrixProtocolExpand", [this,i](QPainter &p) {
                const bool current = int(state_.stableProtocol)==i;
                auto btn = choices_[i];
                plate(p,btn,current,12);
                label(p,btn->rect(),btn->text(),metrics().px,current ? ink("#ffffff",controls::day().onTint) : ink("#ced4e7",controls::day().ink),current);
            });
            choices_[i]->setCheckable(true);
            choices_[i]->setText(i ? "稳态协议" : "奇点扩张");
            choices_[i]->setAccessibleName(choices_[i]->text());
            choices_[i]->setToolTip("切换至"+choices_[i]->text()+"。队伍、剩余体力与回路按协议独立保存。");
            connect(choices_[i], &QAbstractButton::clicked,this,[this,i] {
                auto fn=chooseStable;
                if (fn && state_.stableProtocol != bool(i))
                    fn(bool(i));
            });
        }
        add_ = control("endgameAddTeam",[this](QPainter &p) {
            plate(p,add_,false,8);
            label(p,add_->rect(),"＋ 添加队伍",metrics().px,ink("#d7def4",controls::day().ink));
        });
        add_->setText("添加队伍");
        add_->setAccessibleName("添加队伍");
        add_->setToolTip("在末尾添加一支队伍（最多 8 队）");
        route_ = control("matrixBossRoute",[this](QPainter &p) {
            plate(p,route_,false,7);
            const QRect r=route_->rect().adjusted(10,0,-10,0);
            const bool actionable=bool(editRoute);
            label(p,r.adjusted(0,0,actionable?-95:0,0),route_->text(),metrics().px,ink("#d6dff6",controls::day().ink),false,Qt::AlignLeft);
            if (actionable) label(p,r,"次数与增益  ›",metrics().px-1,ink("#cebbff",controls::day().onTint),false,Qt::AlignRight);
        });
        connect(route_,&QAbstractButton::clicked,this,[this] { auto fn=editRoute; if(fn) fn(); });
        score_ = control("matrixTotalScore",[this](QPainter &p) {
            const QRectF r = QRectF(score_->rect()).adjusted(.75,.75,-.75,-.75);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(controls::dark()?(score_->underMouse()?"#255065":"#173a53"):
                                                 (score_->underMouse()?controls::day().tintHover:controls::day().tint)));
            p.drawRoundedRect(r,r.height()/2,r.height()/2);
            auto area=score_->rect().adjusted(6,0,-6,0);
            int px=metrics().px;
            auto font=p.font();font.setWeight(QFont::DemiBold);font.setPixelSize(px);
            while(px>10 && QFontMetrics(font).horizontalAdvance(score_->text())>area.width())
                font.setPixelSize(--px);
            label(p,area,score_->text(),px,ink("#9cdef0",controls::day().onTint),true);
        });
        connect(score_,&QAbstractButton::clicked,this,[this] { auto fn=showScore; if(fn) fn(); });
        positionControls();
        setState({});
    }

    QSize sizeHint() const override {return {770,192};}
    QSize minimumSizeHint() const override {return {0,0};}
    Geometry metrics() const { auto g=Geometry(size());if(vertical_)g.px=13;return g; }

    void setState(Summary state) {
        if (state.teams.size()>8)
            state.teams.resize(8);
        state.active=qBound(0,state.active,qMax(0,int(state.teams.size())-1));
        const bool resetPage = state.stableProtocol!=state_.stableProtocol || state.active!=state_.active || state.teams.size()!=state_.teams.size();
        // If a snapshot is replaced mid-press, never route the subsequent
        // mouse release to a different team now occupying the same slot.
        if (dragFrom_>=0 && (resetPage || (dragging_ && !state.canReorder) ||
            !sameRoster(state.teams,state_.teams)))
            cancelDrag();
        if (resetPage)
            page_=(state.active/4)*4;
        state_=std::move(state);
        add_->setEnabled(state_.canAdd && state_.teams.size()<8);
        refreshScore();
        auto route=QStringLiteral("连续 Boss：  ")+(state_.bosses.isEmpty() ?
            QStringLiteral("按游戏本期顺序") : state_.bosses.join("  →  "));
        if(!state_.circuitName.isEmpty())route+="    ·    增幅回路 "+state_.circuitName;
        else if(state_.circuit>=1&&state_.circuit<=4)
            route+=QString("    ·    当前队伍增幅回路 #%1").arg(state_.circuit);
        route_->setText(route);
        for (auto btn:{score_,route_}) {
            btn->setAccessibleName(btn->text());
            btn->setToolTip(btn->text());
            const bool interactive=btn==score_ ? bool(showScore) : bool(editRoute);
            btn->setFocusPolicy(interactive ? Qt::StrongFocus : Qt::NoFocus);
            btn->setEnabled(interactive);
            btn->setCursor(btn->focusPolicy()==Qt::NoFocus ? Qt::ArrowCursor : Qt::PointingHandCursor);
            btn->update();
        }
        for (int i=0;i<2;++i) {
            choices_[i]->setEnabled(state_.canChangeProtocol);
            choices_[i]->setChecked(int(state_.stableProtocol)==i);
            choices_[i]->setAccessibleDescription(int(state_.stableProtocol)==i?"已选中":"");
            choices_[i]->update();
        }
        refreshCards();
    }

  protected:
    void resizeEvent(QResizeEvent *e) override {
        QWidget::resizeEvent(e);
        positionControls();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        if(vertical_)return;
        const auto m=metrics();
        p.setBrush(QColor(ink("#0d1327",controls::day().field)));p.setPen(Qt::NoPen);
        p.drawRoundedRect(rect(),10,10);p.fillRect(0,12,width(),height()-12,QColor(ink("#0d1327",controls::day().field)));
        p.setBrush(QColor(ink("#171e3b",controls::day().surface)));p.drawRoundedRect(0,0,width(),m.title.height(),10,10);
        p.fillRect(0,12,width(),m.title.height()-12,QColor(ink("#171e3b",controls::day().surface)));
        p.setPen(QColor(ink("#424b65",controls::day().line)));
        p.drawLine(0,m.title.bottom(),width(),m.title.bottom());
        label(p,m.title,"队伍配置",m.px+4,ink("#f4f5ff",controls::day().ink),true,Qt::AlignLeft);
        label(p,m.subtitle,"· 终焉矩阵",m.px,ink("#b6bdd7",controls::day().muted),true,Qt::AlignLeft);
        const int nameW=m.px*6+14;
        label(p,m.sequence.adjusted(0,0,-m.sequence.width()+nameW,0),"出战顺序队列",
               m.px,ink("#eef1fb",controls::day().ink),true,Qt::AlignLeft);
        label(p,m.sequence.adjusted(nameW,0,-4,0),
              state_.teams.size()>4 ?
              QString("第 %1–%2 队 / 共 %3 队  ·  滚轮或 PgUp / PgDn 切组，拖动或 Alt + ← / → 调序")
                 .arg(page_+1).arg(qMin(int(state_.teams.size()),page_+4)).arg(state_.teams.size())
               : QStringLiteral("（可拖拽调序 · 每队上场 1 次）"),
              m.px-1,ink("#b8c2d9",controls::day().muted),false,Qt::AlignLeft);
        for (int i=1;i<4 && page_+i<state_.teams.size();++i) {
            const auto &a=m.cards[i-1], &b=m.cards[i];
            const int x1=a.right()+4, x2=b.left()-4, y=a.center().y();
            p.setPen(QPen(QColor(ink("#a2adcc",controls::day().muted)),1.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawLine(x1,y,x2,y);
            p.drawLine(x2-4,y-4,x2,y); p.drawLine(x2-4,y+4,x2,y);
        }
    }

    void wheelEvent(QWheelEvent *e) override {
        if (state_.teams.size()<=4 || dragFrom_>=0 || e->modifiers()!=Qt::NoModifier) {
            e->ignore(); return;
        }
        const auto d=e->pixelDelta().isNull()?e->angleDelta():e->pixelDelta();
        const int amount=qAbs(d.y())>qAbs(d.x())?d.y():d.x();
        if (!amount) { e->ignore();return; }
        page_=amount<0?4:0;
        refreshCards();
        e->accept();
    }

    bool eventFilter(QObject *obj,QEvent *e) override {
        const auto it=std::find(buttons_.cbegin(),buttons_.cend(),obj);
        if (it==buttons_.cend())
            return QWidget::eventFilter(obj,e);
        const int slot=int(it-buttons_.cbegin());
        const int index=page_+slot;
        auto btn=*it;
        if (e->type()==QEvent::KeyPress) {
            const auto ev=static_cast<QKeyEvent *>(e);
            if (!btn->isEnabled() || dragFrom_>=0)
                return QWidget::eventFilter(obj,e);
            if (ev->modifiers()==Qt::NoModifier && (ev->key()==Qt::Key_PageUp || ev->key()==Qt::Key_PageDown)
                    && state_.teams.size()>4) {
                page_=ev->key()==Qt::Key_PageDown?4:0;
                refreshCards();
                buttons_[qMin(slot,int(state_.teams.size())-page_-1)]->setFocus(Qt::TabFocusReason);
                return true;
            }
            if (ev->modifiers()==Qt::AltModifier && (ev->key()==Qt::Key_Left || ev->key()==Qt::Key_Right ||
                    (vertical_&&(ev->key()==Qt::Key_Up||ev->key()==Qt::Key_Down)))) {
                const int to = index+((ev->key()==Qt::Key_Left||ev->key()==Qt::Key_Up)?-1:1);
                dispatchMove(index,to);
                return true;
            }
            if (ev->key()==Qt::Key_Return || ev->key()==Qt::Key_Enter) {
                btn->click(); return true;
            }
        }
        if (e->type()==QEvent::MouseButtonPress) {
            auto ev=static_cast<QMouseEvent *>(e);
            if (ev->button()==Qt::LeftButton && btn->isEnabled() && index<state_.teams.size() && state_.teams[index].created) {
                dragFrom_=index;
                down_=btn->mapTo(this,ev->position().toPoint());
                dragging_=false;
            }
        } else if (e->type()==QEvent::MouseMove && dragFrom_>=0 && state_.canReorder) {
            const auto ev=static_cast<QMouseEvent *>(e);
            const QPoint pos=btn->mapTo(this,ev->position().toPoint());
            if (!dragging_ && (pos-down_).manhattanLength()>=QApplication::startDragDistance()) {
                dragging_=true;
                btn->setDown(false);
            }
            if (dragging_) {
                drop_=cardAt(pos);
                for(auto b:buttons_) b->update();
                return true;
            }
        } else if (e->type()==QEvent::MouseButtonRelease && dragFrom_>=0) {
            const auto ev=static_cast<QMouseEvent *>(e);
            if (ev->button()==Qt::LeftButton) {
                const int from=dragFrom_, to=cardAt(btn->mapTo(this,ev->position().toPoint()));
                const bool moved=dragging_;
                // Let QPushButton process the normal release and emit clicked.
                cancelDrag(moved);
                if (moved) {
                    dispatchMove(from,to); return true;
                }
            }
        } else if(e->type()==QEvent::Hide || e->type()==QEvent::UngrabMouse || e->type()==QEvent::WindowDeactivate)
            cancelDrag();
        return QWidget::eventFilter(obj,e);
    }

  private:
    class Button final : public QPushButton {
      public:
        std::function<void(QPainter&)> paint;
        using QPushButton::QPushButton;
        // Checked state belongs to the real selection/profile, not the press.
        void nextCheckState() override {}
        QSize sizeHint() const override {return {10,10};}
        QSize minimumSizeHint() const override {return {0,0};}
        void paintEvent(QPaintEvent*) override {
            QPainter p(this);
            p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing|QPainter::SmoothPixmapTransform);
            paint(p);
        }
    };
    Summary state_;
    int page_=0,dragFrom_=-1,drop_=-1;
    bool dragging_=false,matrixVisible_=false,vertical_=false;
    QPoint down_;
    std::array<Button*,4> buttons_{};
    std::array<Button*,2> choices_{};
    Button *add_=nullptr,*score_=nullptr,*route_=nullptr;

    Button *control(QString name,std::function<void(QPainter&)> paint) {
        auto b=new Button(this);
        b->setObjectName(name);
        b->setAutoDefault(false);
        b->setAttribute(Qt::WA_Hover);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::StrongFocus);
        b->paint=std::move(paint);
        b->setMinimumSize(0,0);
        return b;
    }
    static bool sameRoster(const QList<TeamCard>& a,const QList<TeamCard>& b) {
        for(int i=0;i<a.size();++i)
            if(a[i].roleNames!=b[i].roleNames || a[i].name!=b[i].name || a[i].created!=b[i].created) return false;
        return true;
    }
    void positionControls() {
        if(vertical_){
            constexpr int gap=4,addHeight=27;
            const int teamSpace=qMax(0,height()-addHeight-4*gap);
            for(int i=0;i<4;++i){
                const int begin=teamSpace*i/4,end=teamSpace*(i+1)/4;
                buttons_[i]->setGeometry(0,begin+i*gap,width(),qMax(1,end-begin));
            }
            add_->setGeometry(0,qMax(0,height()-addHeight),width(),addHeight);
            return;
        }
        const auto m=metrics();
        for(int i=0;i<4;++i)buttons_[i]->setGeometry(m.cards[i]);
        for(int i=0;i<2;++i)choices_[i]->setGeometry(m.protocol[i]);
        add_->setGeometry(m.add); route_->setGeometry(m.route); score_->setGeometry(m.score);
    }
    void refreshScore() {
        // The engine exposes cumulative points, not a DPS rate.
        const QString text=QString("已编排 %1 队（依次上场 1 次）  ·  %2")
            .arg(state_.completeTeams)
            .arg(state_.total.isEmpty()?QStringLiteral("累计积分：待结算"):QStringLiteral("最近积分：")+state_.total);
        score_->setText(text);
        score_->setAccessibleName(text);
        score_->setToolTip(text+"\n只显示结算日志中的最近积分，不推算每队伤害。");
        score_->update();
    }
    void refreshCards() {
        for(int i=0;i<4;++i) {
            auto btn=buttons_[i];
            const int index=page_+i;
            const bool occupied=index<state_.teams.size();
            btn->setObjectName(matrixVisible_&&occupied ? QString("formationPreview%1").arg(index)
                : QString("matrixTeamCard%1").arg(i+1));
            btn->setEnabled(occupied);
            btn->setChecked(occupied&&index==state_.active);
            btn->setProperty("pending",occupied&&state_.teams[index].pending);
            btn->setProperty("matrixTeamCreated",occupied&&state_.teams[index].created);
            const QString name=occupied ?
                (state_.teams[index].created?QString("第 %1 队 · %2").arg(index+1).arg(state_.teams.at(index).name):
                    QString("配置位 %1 · 尚未创建队伍").arg(index+1))
                : QString("未启用配置位 %1").arg(index+1);
            btn->setText(name);
            btn->setAccessibleName(occupied ? name+" · "+state_.teams.at(index).roleNames.join(" / ")+(state_.teams.at(index).pending?" · 草稿":"") : name);
            btn->setAccessibleDescription(!occupied ? "暂无队伍" :
                (index==state_.active ? "正在编辑；再次点击定位角色位":"点击切换"));
            btn->setToolTip(index>=state_.teams.size() ? name :
                name+"\n"+state_.teams.at(index).roleNames.join(" / ")+
                (!state_.teams[index].created?"\n点击选人，保存后才加入出战顺序":
                   state_.canReorder?"\n拖动或 Alt + ← / → 调序":"\n请先保存或放弃各队草稿，再调整轮战顺序")+
                "\n点击切换，再次点击定位角色位 · 滚轮或 PgUp / PgDn 翻组");
            btn->update();
        }
        update();
    }
    void cancelDrag(bool releaseButton = true) {
        if (releaseButton && dragFrom_>=page_ && dragFrom_<page_+4)
            buttons_[dragFrom_-page_]->setDown(false);
        dragFrom_=drop_=-1;
        dragging_=false;
        for(auto b:buttons_) if(b)b->update();
    }
    int cardAt(QPoint pos) const {
        for(int i=0;i<4;++i)
            if(buttons_[i]->geometry().contains(pos) && buttons_[i]->isEnabled() && state_.teams.value(page_+i).created)return page_+i;
        return -1;
    }
    void dispatchMove(int from,int to) {
        if(!state_.canReorder || !moveTeam || from<0 || to<0 || from==to ||
           from>=state_.teams.size() || to>=state_.teams.size() || !state_.teams[from].created || !state_.teams[to].created)return;
        QPointer<Rail> self(this);
        auto fn=moveTeam;
        fn(from,to);
        if(self && to>=page_ && to<page_+4) {
            auto target=buttons_[to-page_];
            if(target->isEnabled())target->setFocus(Qt::OtherFocusReason);
        }
    }
    static const char *ink(const char *night,const char *day) {
        return controls::dark()?night:day;
    }
    static void label(QPainter &p,QRect r,const QString &text,int px,const char *color,bool bold=false,
                      Qt::Alignment align=Qt::AlignHCenter) {
        if (r.isEmpty())return;
        auto font=p.font();
        font.setPixelSize(qMax(9,px));font.setWeight(bold?QFont::DemiBold:QFont::Normal);
        p.setFont(font);
        p.setPen(QColor(color));
        p.drawText(r,align|Qt::AlignVCenter|Qt::TextSingleLine,p.fontMetrics().elidedText(text,Qt::ElideRight,r.width()));
    }
    static void plate(QPainter &p, Button *b,bool selected,int radius=8,bool drop=false) {
        QRectF rect=QRectF(b->rect()).adjusted(1,1,-1,-1);
        p.setBrush(drop?QColor(controls::dark()?"#225563":"#c2eeea"):controls::plate(*b,selected));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(rect,radius,radius);
    }
    void drawCard(QPainter &p,int slot) const {
        const int index=page_+slot;
        const auto m=metrics();
        auto b=buttons_[slot];
        const bool empty=index>=state_.teams.size();
        const bool active=!empty&&index==state_.active;
        plate(p,b,active,8,drop_==index && dragFrom_!=index);
        const int unit=m.px;
        if(empty) {
            label(p,b->rect(),b->text(),unit-1,ink("#a2adc5",controls::day().muted));
            return;
        }
        const auto &card=state_.teams.at(index);
        QRect r=b->rect().adjusted(6,4,-6,-4);
        if(!card.created&&!card.pending){
            label(p,r,QString("+ 配置位 %1").arg(index+1),unit-1,
                ink(active?"#ffffff":"#acb8d1",active?controls::day().onTint:controls::day().muted),active,Qt::AlignLeft);
            return;
        }
        const int half=r.height()/2;
        if(vertical_&&b->height()<34){
            label(p,r,QString("第 %1 队%2").arg(index+1).arg(active?" · 编辑中":""),unit-1,
                  ink("#edf0ff",controls::day().ink),active,Qt::AlignLeft);
            return;
        }
        const int markerW=qRound(unit*3.25);
        label(p,QRect(r.x(),r.y(),r.width()-(active?markerW+3:0),half),
              !card.created?QString("配置位 %1").arg(index+1):vertical_?QString("第 %1 队").arg(index+1):QString("#%1 %2").arg(index+1).arg(card.name),unit,ink("#f4f6ff",controls::day().ink),true,Qt::AlignLeft);
        if(active) {
            const QRect chip(r.right()-markerW+1,r.y()+1,markerW,half-2);
            p.setPen(Qt::NoPen);p.setBrush(QColor(controls::dark()?"#7044c0":controls::day().accent));p.drawRoundedRect(chip,4,4);
            label(p,chip,"编辑中",unit-3,"#ffffff",true);
        }
        const int d=qMin(half-1,unit+3);
        const int y=r.top()+half+(half-d)/2;
        for(int j=0;j<3;++j){
            const QRect circle(r.left()+j*(d+2),y,d,d);
            p.setPen(QPen(QColor("#606988"),.8));
            p.setBrush(QColor("#27314a"));p.drawEllipse(circle);
            if(!card.portraits[j].isNull()) {
                p.save();
                QPainterPath clip;clip.addEllipse(circle);p.setClipPath(clip);
                p.drawPixmap(circle,card.portraits[j]);
                p.restore();
            }
        }
        int scoreX=r.x()+3*(d+2);
        label(p,QRect(scoreX,r.top()+half,r.right()-scoreX+1,half),
              card.status.isEmpty()?QStringLiteral("待结算"):card.status,unit-2,card.pending?ink("#ffd28a","#865208"):ink("#d8ddf5",controls::day().muted),false,Qt::AlignRight);
    }
};
} // namespace okww::matrix_ui
