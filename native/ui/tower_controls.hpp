#pragma once
#include "aurora_layout.hpp"
#include "classic_ui.hpp"
#include "runtime/endgame_plan.hpp"
#include <functional>

namespace okww::aurora {
class TowerControls {
    using Policy=runtime::raid::TowerPolicy;
    QComboBox *scope_=nullptr;
    std::array<QLabel*,12> amount_{};
    std::array<classic::Switch*,12> switch_{};
    std::function<void()> refresh_;
    int customMask_=-1;
    int lastPreset_=0;
    QPushButton *redo_=nullptr;
    QLabel *help_=nullptr;
    static QLabel *caption(const QString &str,const char *tone="hint"){
        auto t=label(str,"");t->setProperty("tone",tone);return t;
    }
public:
    template<class Select,class Refresh>
    void header(QVBoxLayout *layout,Select select,Refresh refresh){
        refresh_=refresh;
        auto line=row(10);
        line->addWidget(caption("挑战范围"));
        scope_=select("raidTowerSkipScope",{"不跳过","跳过左右塔前 2 层","跳过左右塔前 3 层","自定义"});
        scope_->setAccessibleName("深塔挑战范围");
        scope_->setToolTip("左右塔共用此设置：跳过前 2 层时打第 3–4 层，跳过前 3 层时只打第 4 层。中塔不变；跳过层仍按配置队伍计入体力。");
        line->addWidget(scope_,1);
        redo_=new QPushButton("重打满星层");redo_->setObjectName("raidTowerRedo");
        redo_->setCheckable(true);redo_->setAutoDefault(false);
        redo_->setToolTip("仅对挑战范围内的楼层生效。已跳过的层不会重打。");
        QObject::connect(redo_,&QPushButton::toggled,redo_,refresh);
        line->addWidget(redo_);layout->addLayout(line);
    }
    void trackAmount(int tower,int floor,QLabel *amount){
        amount_[4*tower+floor]=amount;
    }
    void addSwitch(int tower,int floor,QHBoxLayout *line){
        const int n=4*tower+floor;
        auto *sw=new classic::Switch;
        sw->setFixedSize(42,28);sw->setProperty("compactSwitch",true);
        sw->setObjectName("raidTowerFloorSwitch"+QString::number(n));
        sw->setAccessibleName(runtime::raid::towerNames[tower]+QString("第 %1 层 · 是否挑战").arg(floor+1));
        switch_[n]=sw;line->addWidget(sw);
        QObject::connect(sw,&QAbstractButton::toggled,sw,[this,n](bool on){
            if(scope_->currentIndex()!=3)return;
            if(on)customMask_|=1<<n;else customMask_&=~(1<<n);
            if(refresh_)refresh_();
        });
    }
    void hint(QVBoxLayout *layout){
        help_=caption("");help_->setObjectName("raidTowerHint");
        help_->setWordWrap(true);layout->addWidget(help_);
    }
    void load(const Policy &p){
        const int skips=qMax(p.skipCount(0),p.skipCount(2));
        lastPreset_=skips==3?2:skips==2?1:0;customMask_=p.customMask;
        scope_->setCurrentIndex(p.customMask>=0?3:lastPreset_);
        redo_->setChecked(p.replayCleared);
    }
    Policy value(){
        Policy p;
        const int selected=scope_->currentIndex();
        if(selected==3){
            if(customMask_<0){
                customMask_=Policy::allFloors;
                const int n=lastPreset_==2?3:lastPreset_==1?2:0;
                for(int tower:{0,2})for(int floor=0;floor<n;++floor)customMask_&=~Policy::floorBit(tower,floor);
            }
            p.customMask=customMask_;
        }else{
            lastPreset_=selected;
            p.lateOnly={selected>=1,selected>=1};p.skipThird={selected==2,selected==2};
        }
        p.replayCleared=redo_->isChecked();return p;
    }
    void render(const Policy &p,bool){
        for(int t=0;t<3;++t)for(int f=0;f<4;++f){
            auto point=amount_[4*t+f];
            const bool skipped=p.action(t,f)==Policy::Action::Excluded;
            if(auto *sw=switch_[4*t+f]){
                QSignalBlocker block(sw);
                sw->setChecked(!skipped);sw->setEnabled(p.customMask>=0);
                sw->setToolTip(p.customMask>=0?(skipped?"本次不挑战此层":"本次挑战此层"):"选择「自定义」后可单独开关");
            }
            point->setText(QString("%1 点 / 人").arg(runtime::raid::cost(t,f)));
            point->setToolTip(skipped?"本次跳过，仍计入体力":"每名角色的体力");
        }
 help_->setText(p.customMask>=0?"开关只控制本次是否挑战；已配置的队伍仍计入体力预留。":"跳过的楼层不执行挑战，仍按该层配置队伍计算体力。");
    }
};
} // namespace okww::aurora
