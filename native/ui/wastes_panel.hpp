#pragma once
#include "aurora_layout.hpp"
#include "control_theme.hpp"
#include "popup_combo.hpp"
#include "runtime/endgame_plan.hpp"
#include "runtime/seasonal_intel.hpp"
#include "seasonal/wastes_priority.hpp"
#include <QtWidgets>
#include <functional>

namespace okww::aurora {
namespace sea = runtime::raid::sea;

// Floor selection and the currently inspected floor are deliberately distinct:
// looking at a team must not enable a challenge. All edits stay in this dialog.
class WastesPanel final : public QWidget {
    using Combo=classic::PopupComboBox;
    struct Side {
        Combo *axis=nullptr,*enemy=nullptr;
        QLabel *crew=nullptr,*pick=nullptr;
        QPushButton *priority=nullptr;
    };
    runtime::raid::Directory directory_;
    QJsonObject cfg_;
    sea::Stages state_;
    QString profileDir_;
    bool autoRefresh_=true;
    seasonal::CatalogSync *source_=nullptr;
    std::function<void()> changed_;
    std::array<QPushButton*,sea::endless> checks_{};
    std::array<Side,2> panes_;
    QLabel *scope_=nullptr,*stats_=nullptr;
    Combo *level_=nullptr;
    QCheckBox *floorMode_=nullptr;
    QLabel *priorityScope_=nullptr;
    bool writing_=false;
    int active_=9;
    static QLabel *note(const QString &value,const char *tone="hint"){
        auto *out=label(value,"");out->setProperty("tone",tone);return out;
    }
    static QPushButton *button(const QString &id,const QString &text){
        auto *p=new QPushButton(text);p->setObjectName(id);p->setDefault(false);p->setAutoDefault(false);
        p->setCursor(Qt::PointingHandCursor);return p;
    }
    Combo *combo(const QString &key,QStringList choices={}){
        auto *out=new Combo;
        out->setObjectName(key);out->setFocusPolicy(Qt::StrongFocus);
        out->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        out->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        out->setMinimumContentsLength(3);out->addItems(choices);out->installEventFilter(this);
        return out;
    }
    bool eventFilter(QObject *watched,QEvent *event)override{
        if(event->type()==QEvent::Wheel&&(qobject_cast<QComboBox*>(watched)||qobject_cast<QAbstractSpinBox*>(watched))){
            event->ignore();return true;
        }
        return QWidget::eventFilter(watched,event);
    }
    QString describe(QStringList ids)const{
        if(ids.isEmpty())return "未配置 · 请返回副本配置先保存本半队伍";
        for(auto &id:ids)id=directory_.display.value(id,id);
        return ids.join(" / ");
    }
    static QString labelFor(const sea::Token &token){
        const auto name=token.name.isEmpty()?QString("第 %1 张 · 待填写").arg(token.key.right(1)):token.name;
        return sea::categories.value(token.tier)+" · "+name;
    }
    void inventory(){
        syncGolden(state_,source_->catalog());
        QDialog d(this);d.setWindowTitle("本期信物库存");d.setObjectName("wastesInventoryDialog");
        auto *layout=box(&d,18,9);layout->addWidget(note("常规层共享库存 · 无尽湍渊不限次数","heading"));
        layout->addWidget(note("当期黄金信物名称和可辨认属性从目录带入；次数是本地记录，以游戏内为准。"));
        auto *content=new QWidget;
        auto *grid=new QGridLayout(content);grid->setVerticalSpacing(6);
        const auto bank=state_.inventory.tokens();
        std::array<QLineEdit*,3> gold{};std::array<Combo*,3> attrs{};std::array<QSpinBox*,11> left{};
        for(int i=0;i<11;++i){
            const auto ix=QString::number(i);
            if(i<3){
                grid->addWidget(note("黄金 "+QString::number(i+1),"accent"),i,0);
                gold[i]=new QLineEdit(bank[i].name);gold[i]->setObjectName("wastesGold"+ix);
                gold[i]->setMaxLength(40);gold[i]->setPlaceholderText("本期全名");grid->addWidget(gold[i],i,1);
                attrs[i]=combo("wastesGoldElement"+ix,QStringList{"待核对"}+sea::elements);
                attrs[i]->setMinimumWidth(106);attrs[i]->setCurrentIndex(bank[i].element+1);grid->addWidget(attrs[i],i,2);
            }else grid->addWidget(note(labelFor(bank[i]),"body"),i,0,1,3);
            left[i]=new QSpinBox;left[i]->setRange(0,2);left[i]->setValue(bank[i].remaining);left[i]->setSuffix(" 次");
            left[i]->setAccessibleName(labelFor(bank[i])+"剩余");left[i]->setObjectName("wastesLeft"+ix);
            left[i]->installEventFilter(this);left[i]->setMinimumWidth(85);grid->addWidget(left[i],i,3);
        }
        grid->setColumnStretch(1,1);layout->addWidget(aurora::scroll(content),1);
        auto *message=note("眷属需自行解锁，不参与自动选择。蓝色与斑驳信物不占库存。");message->setWordWrap(true);
        layout->addWidget(message);
        auto *actions=row();
        auto *restore=button("wastesNewCycle","新周期清空金色并重置次数");
        connect(restore,&QPushButton::clicked,&d,[&]{
            for(int i=0;i<3;++i){gold[i]->clear();attrs[i]->setCurrentIndex(0);}
            for(auto *spin:left)spin->setValue(2);
        });
        auto *sync=button("wastesRefreshStock","更新本期资料");actions->addWidget(sync);
        sync->setEnabled(!seasonal::CatalogSync::offlineOnly()&&!source_->busy());
        connect(sync,&QPushButton::clicked,&d,[&]{sync->setEnabled(false);message->setText("正在后台更新…");source_->refresh();});
        connect(source_,&seasonal::CatalogSync::changed,&d,[&]{
            if(source_->busy())return;
            sync->setEnabled(!seasonal::CatalogSync::offlineOnly());
            sea::Stages draft;
            for(int i=0;i<3;++i){
                draft.inventory.golden[i]=gold[i]->text().trimmed();
                draft.inventory.affinity[i]=attrs[i]->currentIndex()-1;
                draft.inventory.remaining[i]=left[i]->value();
            }
            if(syncGolden(draft,source_->catalog())){
                for(int i=0;i<3;++i){gold[i]->setText(draft.inventory.golden[i]);attrs[i]->setCurrentIndex(draft.inventory.affinity[i]+1);left[i]->setValue(draft.inventory.remaining[i]);}
                message->setText("已同步黄金信物；剩余次数仍以游戏为准。");
            }else if(!source_->message().isEmpty())message->setText(source_->message());
        });
        actions->addWidget(restore);actions->addStretch();
        auto *cancel=button("wastesCancelStock","取消");connect(cancel,&QPushButton::clicked,&d,&QDialog::reject);actions->addWidget(cancel);
        auto *done=button("wastesApplyStock","应用库存");actions->addWidget(done);done->setProperty("primary",true);
        connect(done,&QPushButton::clicked,&d,[&]{
            sea::Stages check;
            for(int i=0;i<3;++i){
                check.inventory.golden[i]=gold[i]->text().trimmed();
                check.inventory.affinity[i]=attrs[i]->currentIndex()-1;
            }
            for(int i=0;i<11;++i)check.inventory.remaining[i]=left[i]->value();
            if(!sea::Stages::read(check.encode())){message->setText("名称重复或格式有误，请填写不同的本期全名。");return;}
            QStringList removed;
            for(int i=0;i<3;++i)if(!state_.inventory.golden[i].isEmpty()&&
                sea::normalized(state_.inventory.golden[i])!=sea::normalized(check.inventory.golden[i]))
                removed<<"gold"+QString::number(i+1);
            auto references=[&](const sea::Pair &pair){
                for(const auto &h:pair)for(const auto &key:removed)
                    if(h.token==key||h.priority.contains(key))return true;
                return false;
            };
            bool affected=references(state_.sharedTokens);
            for(const auto &pair:state_.rows)affected=affected||references(pair);
            if(affected){
                if(QMessageBox::question(&d,"本期信物变更","更名或重置将移除各队中引用旧黄金信物的选项，保留其他优先级。继续？",
                    QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
                const auto prune=[&](sea::Pair &pair){
                    for(auto &h:pair){
                        for(const auto &key:removed)h.priority.removeAll(key);
                        if(removed.contains(h.token)||(h.ranks()&&h.priority.isEmpty()))h.token.clear();
                    }
                };
                prune(state_.sharedTokens);
                for(auto &pair:state_.rows)prune(pair);
            }
            state_.inventory=check.inventory;d.accept();
        });
        layout->addLayout(actions);
        d.resize(QSize(640,605).boundedTo(screen()->availableGeometry().size()-QSize(30,64)));
        if(d.exec()==QDialog::Accepted){loadSide();notify();}
    }
    void priorities(int i){
        syncGolden(state_,source_->catalog());
        auto &h=state_.editPriority(active_,i);
        WastesPriority editor(this,profileDir_,state_.floorPriority(active_)?active_:0,i,state_.inventory,h.priority,autoRefresh_);
        if(editor.exec()!=QDialog::Accepted)return;
        const auto order=editor.priorities();
        if(order.isEmpty()&&!h.ranks()&&h.priority.isEmpty())return;
        state_.inventory=editor.inventory();h.priority=order;
        if(!order.isEmpty())h.token="priority";
        else if(h.ranks())h.token.clear();
        loadSide();notify();
    }
    void buildSide(QBoxLayout *pair,int i){
        const auto suffix=QString::number(i);
        auto *frame=new QFrame;frame->setObjectName("raidCard");pair->addWidget(frame,1);auto *layout=box(frame,14,8);
        auto &side=panes_[i];
        auto *head=row();head->addWidget(note(i?"下半 · 二队":"上半 · 一队","heading"));head->addStretch();
        layout->addLayout(head);
        side.crew=note("","accent");side.crew->setObjectName("wastesSquad"+suffix);
        side.crew->setWordWrap(true);
        layout->addWidget(side.crew);
        auto *grid=new QGridLayout;grid->setVerticalSpacing(7);grid->setHorizontalSpacing(10);
        side.axis=combo("wastesAxis"+suffix,{"内置角色代码","使用本队设置（可用工坊轴）"});
        side.enemy=combo("wastesResistance"+suffix,QStringList{"未知 · 优先读屏"}+sea::elements);
        const QStringList captions{"战斗轴","敌人抗性"};
        int r=0;
        for(auto *field:{side.axis,side.enemy}){
            grid->addWidget(note(captions[r]),r,0);grid->addWidget(field,r,1);
            field->setAccessibleName(sea::halves[i]+captions[r]);++r;
            connect(field,&QComboBox::currentIndexChanged,this,[this,i]{capture(i);});
        }
        grid->setColumnStretch(1,1);layout->addLayout(grid);
        side.pick=note("","accent");side.pick->setObjectName("wastesTokenPreview"+suffix);
        side.pick->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto *preview=row(6);preview->addWidget(side.pick,1);
        side.priority=button("wastesPriority"+suffix,"按优先级配置");
        side.priority->setAccessibleName(sea::halves[i]+"全部信物与优先级");
        side.priority->setToolTip("查看常驻和轮换信物，给本层本队设置匹配顺序。");
        side.priority->setProperty("seasonal",true);side.priority->setMinimumWidth(145);
        connect(side.priority,&QPushButton::clicked,this,[this,i]{priorities(i);});
        preview->addWidget(side.priority);layout->addLayout(preview);
        layout->addStretch();
    }
    void capture(int i){
        if(writing_)return;
        auto &h=state_.rows.at(active_-1)[i];auto &side=panes_[i];
        h.configuredAxis=side.axis->currentIndex()==1;
        h.resistance=side.enemy->currentIndex()-1;
        notify();
    }
    static void showName(QLabel *widget,const QString &name){
        widget->setText(name);widget->setToolTip(name.toHtmlEscaped());
    }
    void loadSide(){
        QScopedValueRollback<bool> guard(writing_,true);
        const auto &p=state_.rows.at(active_-1);
        for(int i=0;i<2;++i){
            auto &s=panes_[i];const auto &h=p[i];
            s.axis->setCurrentIndex(h.configuredAxis?1:0);s.enemy->setCurrentIndex(h.resistance+1);

        }
    }
    void notify(){
        if(writing_)return;
        refresh();
        if(changed_)changed_();
    }
    void refresh(){
        QScopedValueRollback<bool> guard(writing_,true);
        namespace intel=runtime::raid::intel;
        const auto data=intel::read(profileDir_,"whiwa");
        sea::Enemies fallback;
        for(int level:state_.selectedLevels())for(int side=0;side<2;++side)
            fallback[level][side]=data.confirmedHigh(intel::key(level,side+1));
        const auto route=sea::plan(state_,directory_,cfg_,{},fallback);
        const auto home=sea::baseSquads(directory_,cfg_);
        const auto p=state_.effective(active_);
        const auto d=route.stages.value(active_);
        const bool floorMode=state_.floorPriority(active_);
        floorMode_->setChecked(floorMode);
        priorityScope_->setText(floorMode?sea::title(active_)+"使用独立信物优先级":"上下半的全局信物优先级适用于未单独编辑的所有层");
        scope_->setText(QString("已选 %1 关  ·  %2").arg(state_.selectedLevels().size())
            .arg(state_.selected(active_)?sea::zone(active_):QString("本关不执行")));
        int total=0;for(int n:route.reserved)total+=n;
        stats_->setText(QString("计划占用 %1 次有限信物 · 同层角色互斥，跨层可复用 · 设置和试算不扣次数").arg(total));
        for(int i=0;i<2;++i){
            auto &s=panes_[i];const auto &h=p[i];
            const bool ready=!home[i].isEmpty();
            showName(s.crew,describe(home[i]));
            const auto enemies=data.enemies(intel::key(active_,i+1));
            const auto tip=intel::describe(enemies);
            const auto high=data.high(intel::key(active_,i+1));
            s.enemy->setToolTip(tip.isEmpty()?"没有可核实的网站资料，优先读屏。":"Encore 敌人资料（读屏优先）\n"+tip);
            if(!high.isEmpty()&&high.contains(sea::affinity(directory_,home[i])))
                showName(s.crew,describe(home[i])+" · 属性高抗提示");
            s.axis->setEnabled(ready);s.enemy->setEnabled(ready);
            s.priority->setEnabled(ready);
            s.priority->setToolTip(ready?(floorMode?"只修改本层的信物顺序。":"修改所有沿用全局配置的楼层。"):
                "请返回副本配置，先保存这半场的队伍。");
            auto key=d.tokens[i].isEmpty()?h.token:d.tokens[i];
            QString caption=key.isEmpty()?QString("未设置优先级"):QString("按优先级待匹配");
            for(const auto &t:state_.inventory.tokens())if(t.key==key){
                caption=t.name.isEmpty()?QString("请先核对本期黄金信物"):t.name;
                if(active_==sea::endless||!t.finite())caption+=" · 不限次数";
                else caption+=QString(" · 计划 %1 / 可用 %2").arg(route.reserved.value(key)).arg(t.remaining);
            }
            const auto title=QString(floorMode?"本层优先级":"全局优先级");
            s.priority->setText(h.priority.isEmpty()?title:title+QString(" · %1").arg(h.priority.size()));
            showName(s.pick,caption);
            if(h.ranks()){
                QStringList summary;
                for(const auto &id:h.priority)for(const auto &t:state_.inventory.tokens())if(t.key==id)summary<<t.name;
                s.pick->setToolTip((summary.join(" → ")+"\n"+caption).toHtmlEscaped());
            }
        }
    }
  public:
    explicit WastesPanel(const runtime::raid::Directory &d,QJsonObject cfg,std::function<void()> changed,QString profileDir={})
        :directory_(d),cfg_(std::move(cfg)),profileDir_(std::move(profileDir)),changed_(std::move(changed)){
        source_=seasonal::CatalogSync::shared(seasonal::Challenge::Sea,profileDir_);
        setObjectName("wastesPanel");
        auto *layout=box(this,0,8);
        auto *checks=row(5);
        for(int n=1;n<=sea::endless;++n){
            if(n==1||n==7)checks->addWidget(note(sea::zone(n)));

            auto *b=button("wastesFloor"+QString::number(n),n==sea::endless?QString("无尽湍渊"):QString::number(n));
            b->setCheckable(true);b->setAccessibleName("挑战"+sea::title(n));b->setToolTip("勾选或取消："+sea::title(n));
            b->setStyleSheet("QPushButton { padding:4px 3px; }");b->setMinimumWidth(n==sea::endless?89:34);
            checks->addWidget(b,n==sea::endless?2:1);checks_[n-1]=b;
            if(n==6||n==11)checks->addSpacing(8);
            connect(b,&QPushButton::toggled,this,[this,n](bool yes){
                if(writing_)return;
                if(yes)state_.mask|=1<<(n-1);else state_.mask&=~(1<<(n-1));
                if(yes)level_->setCurrentIndex(n-1);
                notify();
            });
        }
        layout->addLayout(checks);
        auto *top=row(9);top->addWidget(note("正在编辑","body"));
        level_=combo("wastesEditingLevel");level_->setMinimumWidth(120);
        for(int n=1;n<=sea::endless;++n)level_->addItem(sea::title(n),n);
        connect(level_,&QComboBox::currentIndexChanged,this,[this](int index){
            if(writing_||index<0)return;
            active_=index+1;loadSide();refresh();
        });
        top->addWidget(level_);scope_=note("","accent");top->addWidget(scope_);top->addStretch();
        auto *stock=button("wastesInventory","本期信物库存");top->addWidget(stock);
        connect(stock,&QPushButton::clicked,this,&WastesPanel::inventory);
        layout->addLayout(top);
        auto *prioritySettings=row(9);
        floorMode_=new QCheckBox("按层编辑信物优先级");
        floorMode_->setObjectName("wastesPriorityPerFloor");
        floorMode_->setToolTip("关闭时沿用全局优先级；本层单独配置仍会保留。");
        floorMode_->setFocusPolicy(Qt::StrongFocus);
        prioritySettings->addWidget(floorMode_);
        priorityScope_=note("");priorityScope_->setWordWrap(true);prioritySettings->addWidget(priorityScope_,1);
        layout->addLayout(prioritySettings);
        connect(floorMode_,&QCheckBox::toggled,this,[this](bool on){
            if(writing_)return;
            state_.setFloorPriority(active_,on);
            notify();
        });
        auto *pair=row(10);buildSide(pair,0);buildSide(pair,1);layout->addLayout(pair,1);
        stats_=note("");layout->addWidget(stats_);
        load({});
        connect(source_,&seasonal::CatalogSync::changed,this,[this]{if(!source_->busy())refresh();});
    }
    void setAutoRefresh(bool on){autoRefresh_=on;}
    void load(const sea::Stages &stages){
        QScopedValueRollback<bool> guard(writing_,true);
        state_=stages;
        state_.useBaseLineupsAndPriority();
        syncGolden(state_,source_->catalog());
        active_=state_.selected(9)?9:state_.selectedLevels().value(0,9);
        for(int n=1;n<=sea::endless;++n)checks_[n-1]->setChecked(state_.selected(n));
        level_->setCurrentIndex(active_-1);
        loadSide();refresh();
    }
    sea::Stages result()const{return state_;}
};
} // namespace okww::aurora
