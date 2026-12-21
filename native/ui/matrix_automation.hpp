#pragma once
#include "aurora_layout.hpp"
#include "classic_ui.hpp"
#include "runtime/matrix_options.hpp"
#include <QtWidgets>
#include <functional>

namespace okww::matrix_ui {

// Kept in the planning dialog, not the already dense battle sidebar.
// Nothing in this editor can open the device, read the game, or start a run.
class Automation final:public QWidget {
    QSpinBox *maximum_=nullptr,*level_=nullptr;
    QComboBox *policy_=nullptr;
    QCheckBox *avoid_=nullptr,*prepare_=nullptr,*screens_=nullptr,*fallback_=nullptr,*fill_=nullptr;
    std::function<void()> notify_;

    bool eventFilter(QObject *o,QEvent *event)override{
        if(event->type()==QEvent::Wheel){event->ignore();return true;}
        return QWidget::eventFilter(o,event);
    }
  public:
    explicit Automation(std::function<void()> update):notify_(std::move(update)){
        setObjectName("matrixAutomation");
        using namespace aurora;
        auto body=box(this,4,10);
        auto heading=[&](const QString &s){
            auto l=label(s);l->setProperty("tone","heading");body->addWidget(l);
        };
        auto entry=[&](QString name,QWidget *editor){
            auto line=row(8);
            line->addWidget(label(name),1);
            editor->setAccessibleName(name);editor->setMinimumWidth(142);
            editor->installEventFilter(this);line->addWidget(editor);
            body->addLayout(line);
        };
        auto checkbox=[&](QString id,QString name,QString help){
            auto c=new QCheckBox(name);c->setObjectName(id);c->setToolTip(help);
            c->setAccessibleDescription(help);body->addWidget(c);
            connect(c,&QCheckBox::toggled,this,[this]{notify_();});
            return c;
        };
        heading("挑战与选队");
        maximum_=new QSpinBox;maximum_->setObjectName("raidMaxTeams");
        maximum_->setRange(0,99);maximum_->setSpecialValueText("0 · 不限");maximum_->setSuffix(" 队");
        entry("最多挑战",maximum_);
        avoid_=checkbox("raidAvoidResist","优先避开敌人抗性","根据本轮读到的抗性优先挑选不受克制的主 C。");
        fill_=checkbox("raidAutoFill","预设队用完后自动补队","仅使用已确认等级和剩余次数的角色；未开启时只从已保存队伍挑选。");
        prepare_=checkbox("raidPrepareOnly","只编下一队，不开打","编队与回路确认后停止，不进入挑战，不扣本地次数。");
        fallback_=checkbox("raidCircuitFallback","目标回路不可用时自动回退","完整读取四张卡且原卡已换期时改用默认位置；确认点选失败后顺延，读不清时停止。");
        screens_=checkbox("raidMatrixCapture","保存编队和结算截图","只存本机 screenshots/matrix，可能包含游戏昵称与 UID；不上传。");
        heading("角色培养");
        level_=new QSpinBox;level_->setObjectName("raidLevelThreshold");
        level_->setRange(1,90);level_->setSuffix(" 级");entry("低于此等级算未练",level_);
        policy_=new classic::ComboBox;policy_->setObjectName("raidLowPolicy");
        policy_->addItems({"使用模板角色","不上场"});entry("未练角色",policy_);
        body->addWidget(label("到「角色次数」勾选指定模板。模板为 90 级，与本体共用次数。","caption",true));
        for(auto *v:{maximum_,level_})connect(v,&QSpinBox::valueChanged,this,[this]{notify_();});
        connect(policy_,&QComboBox::currentIndexChanged,this,[this]{notify_();});
        body->addStretch();
    }
    void load(const runtime::raid::MatrixOptions &opt){
        maximum_->setValue(opt.maxTeams);level_->setValue(opt.threshold);
        avoid_->setChecked(opt.avoidResist);prepare_->setChecked(opt.prepareOnly);
        screens_->setChecked(opt.capture);fallback_->setChecked(opt.fallback);
        fill_->setChecked(opt.autoFill);policy_->setCurrentIndex(opt.useTemplate?0:1);
    }
    void apply(runtime::raid::MatrixOptions &opt)const{
        opt.maxTeams=maximum_->value();opt.threshold=level_->value();
        opt.avoidResist=avoid_->isChecked();opt.prepareOnly=prepare_->isChecked();
        opt.capture=screens_->isChecked();opt.fallback=fallback_->isChecked();
        opt.autoFill=fill_->isChecked();opt.useTemplate=policy_->currentIndex()==0;
    }
};
} // namespace okww::matrix_ui
