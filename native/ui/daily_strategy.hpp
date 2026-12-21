#pragma once
#include "classic_ui.hpp"
#include "aurora.hpp"
#include <QButtonGroup>
#include <QGridLayout>
#include <QSpinBox>
#include <QSlider>
#include <QSignalBlocker>

namespace okww::aurora {
// An editor for DailyTask2 only. The other daily tasks own entirely different
// keys, even when the translation or the F2 label looks identical.
class DailyStrategy final : public QWidget {
    const QString priority_="Run Tacet or Forgery First";
    const QString reward_="Reward Claim Mode";
    const QString material_="Material Selection";
    const QString extras_="Additional Tasks to Run After Daily Task";
    const QString cubes_="Use Stamina Cubes for Daily";
    const QString cap_="Daily Stamina Cube Limit";
    const QStringList values_{"Check Weekly Garden","Auto Farm all Nightmare Nest","Merge Echo If discarded > 1000",
                              "Teleport and Farm 4C Echo","4C Echo and Advanced Skill Material"};
    const QStringList targets_{"Which Tacet Suppression to Farm","Which Forgery Challenge to Farm"};
    const QStringList counts_{"Tacet Suppression Count","Forgery Challenge Count","Simulation Challenge Count"};
    QHash<QString,QSpinBox*> spin_;
    QHash<QString,classic::Switch*> toggles_;
    QHash<QString,QButtonGroup*> choices_;
    QVector<classic::Switch*> extrasButtons_;
    QComboBox *materialBox_=nullptr;
    QWidget *capHost_=nullptr;
    QLabel *budget_=nullptr;
    QHash<QString,QWidget*> rows_;
    QVBoxLayout *fields_=nullptr;
    QJsonObject baseline_,edits_,definitions_;
    bool filling_=false;

    // The catalog is the order of record. All settings share a single scroll
    // surface; the scheme picker and run actions stay outside that surface.
    void addRow(const QString &key,const QString &title,QWidget *editor,bool compact=false){
        auto line=new QWidget;line->setObjectName("configRow");line->setProperty("dailyField",key);
        auto lane=row(14);lane->setContentsMargins(8,5,8,5);line->setLayout(lane);
        auto text=label(title,"dailyFieldLabel",true);text->setBuddy(editor);
        text->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        lane->addWidget(text,9);
        if(key==extras_){text->setContentsMargins(0,5,0,0);lane->setAlignment(text,Qt::AlignTop);}
        if(compact){
            auto slot=new QWidget;auto cell=row();slot->setLayout(cell);cell->addStretch();cell->addWidget(editor);
            lane->addWidget(slot,11);
        }else lane->addWidget(editor,11);
        fields_->addWidget(line);rows_[key]=line;
    }
    void pulse(){
        const bool enabled=toggles_.value(cubes_)->isChecked();
        capHost_->setEnabled(enabled);
        capHost_->setToolTip(enabled?"游戏日上限为 4 个，不会购买体力。":"打开「体力不足用魔方」后可设定上限。");
        for(auto w:capHost_->findChildren<QWidget*>()){
            if(!qobject_cast<QSpinBox*>(w)&&!qobject_cast<QToolButton*>(w))continue;
            if(!enabled){
                if(!w->property("capTip").isValid())w->setProperty("capTip",w->toolTip());
                w->setToolTip(capHost_->toolTip());
            }else if(w->property("capTip").isValid()){
                w->setToolTip(w->property("capTip").toString());w->setProperty("capTip",QVariant{});
            }
        }
        const auto cost=60LL*spin_.value(counts_[0])->value()+40LL*spin_.value(counts_[1])->value()+40LL*spin_.value(counts_[2])->value();
        budget_->setText(cost?QString("最多 %1 体力").arg(cost):"不额外刷取");
        budget_->setToolTip("按本页三项领取额度估算，不代表实时体力。补每日目标已经领取的份数计入额度。");
        restore->setEnabled(!edits_.isEmpty()||presets->currentIndex()>0);
        restore->setToolTip(restore->isEnabled()?"放弃本页草稿，重新读取已应用配置":"当前与已应用的配置一致");
        removePreset->setEnabled(presets->currentIndex()>0);
        removePreset->setToolTip(removePreset->isEnabled()?"删除此本地方案，不影响已应用的配置":"选择自存方案后可以删除");
        if(changed)changed();
    }
    void stage(const QString &key,const QJsonValue &v){
        if(filling_||!definitions_.contains(key))return;
        if(v==baseline_.value(key))edits_.remove(key);else edits_[key]=v;
        pulse();
        if(edited)edited();
    }
    void put(const QJsonObject &o){
        filling_=true;
        for(auto it=spin_.cbegin();it!=spin_.cend();++it){
            const auto saved=o.value(it.key()).toInt(it.value()->minimum());
            if(saved>it.value()->maximum()&&it.key()!=cap_)it.value()->setMaximum(saved);
            it.value()->setValue(saved);
        }
        for(auto it=toggles_.cbegin();it!=toggles_.cend();++it)it.value()->setChecked(o.value(it.key()).toBool());
        for(auto it=choices_.cbegin();it!=choices_.cend();++it){
            it.value()->setExclusive(false);
            for(auto b:it.value()->buttons())b->setChecked(b->property("storedValue").toString()==o.value(it.key()).toString());
            it.value()->setExclusive(true);
        }
        materialBox_->setCurrentIndex(materialBox_->findData(o.value(material_).toString()));
        for(int i=0;i<extrasButtons_.size();++i)extrasButtons_[i]->setChecked(o.value(extras_).toArray().contains(values_[i]));
        filling_=false;pulse();
    }
    QWidget *pair(const QString &id,const QString &key,QStringList captions,QStringList values){
        auto host=new QWidget;auto lane=row(4);host->setLayout(lane);auto choices=new QButtonGroup(this);choices_[key]=choices;
        for(int i=0;i<captions.size();++i){
            auto c=segment(captions[i],this,[this,key,val=values[i]]{stage(key,val);});
            c->setObjectName(id+QString::number(i));c->setProperty("storedValue",values[i]);
            c->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);c->setFixedHeight(29);
            c->setCursor(Qt::PointingHandCursor);choices->addButton(c,i);lane->addWidget(c,1);
        }
        return host;
    }
    QWidget *stepper(const QString &title,const QString &key,const QString &id,int min=0,int max=1000000){
        auto host=new QWidget;host->setObjectName("dailyStep");auto lane=row(3);host->setLayout(lane);
        auto box=new QSpinBox;spin_[key]=box;box->setObjectName(id);box->setAccessibleName(title);
        box->setButtonSymbols(QAbstractSpinBox::NoButtons);box->setAlignment(Qt::AlignCenter);
        box->setRange(min,max);box->setMinimumWidth(36);box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        box->setMinimumHeight(31);box->setFocusPolicy(Qt::StrongFocus);box->setKeyboardTracking(false);lane->addWidget(box,1);
        if(targets_.contains(key)){
            auto slider=new QSlider(Qt::Horizontal);
            slider->setObjectName(id+"Slider");slider->setAccessibleName(title+" · 滑动范围 1 至 30");
            slider->setRange(1,30);slider->setPageStep(5);slider->setMinimumWidth(64);
            lane->insertWidget(0,slider,2);box->setMinimumWidth(82);box->setMaximumWidth(100);
            box->setKeyboardTracking(false);
            connect(slider,&QSlider::valueChanged,box,&QSpinBox::setValue);
            connect(box,&QSpinBox::valueChanged,this,[=,this](int n){
                QSignalBlocker block(slider);slider->setValue(n);stage(key,n);
            });
            return host;
        }
        auto dec=new QToolButton;auto inc=new QToolButton;
        for(auto b:{dec,inc}){
            const bool more=b==inc;b->setText(more?"＋":"−");b->setObjectName(id+(more?"Plus":"Minus"));
            b->setAccessibleName((more?"增加":"减少")+title);b->setFixedSize(31,31);
            b->setCursor(Qt::PointingHandCursor);b->setAutoRepeat(true);lane->addWidget(b);
            connect(b,&QToolButton::clicked,this,[=]{if(more)box->stepUp();else box->stepDown();});
        }
        lane->removeWidget(dec);lane->insertWidget(0,dec);
        auto boundaries=[=]{
            dec->setEnabled(box->value()>box->minimum());inc->setEnabled(box->value()<box->maximum());
            dec->setToolTip(dec->isEnabled()?dec->accessibleName():QString("最小值为 %1").arg(box->minimum()));
            inc->setToolTip(inc->isEnabled()?inc->accessibleName():QString("最大值为 %1").arg(box->maximum()));
        };
        connect(box,&QSpinBox::valueChanged,this,[=,this](int n){boundaries();stage(key,n);});boundaries();
        return host;
    }
    classic::Switch *toggle(const QString &text,const QString &key,const QString &id){
        auto b=new classic::Switch;toggles_[key]=b;b->setObjectName(id);b->setAccessibleName(text);
        connect(b,&QAbstractButton::toggled,this,[=,this](bool v){stage(key,v);});return b;
    }
  public:
    QWidget *toolbar=new QWidget;
    QComboBox *presets=new classic::ComboBox;
    QPushButton *savePreset=new QPushButton("另存"),*removePreset=new QPushButton("删除"),*restore=new QPushButton("还原");
    QPushButton *accounts=new QPushButton("多账号日常设置  ›");
    std::function<void()> changed,edited;
    std::function<void(const QString&,const QJsonObject&)> presetChosen;
    DailyStrategy(){
        setObjectName("dailyPlan");setProperty("compactFields",true);toolbar->setObjectName("dailyPlanToolbar");
        auto tools=row(5);toolbar->setLayout(tools);tools->addWidget(label("·  配置方案"));
        presets->setObjectName("dailyPresets");presets->setMinimumWidth(104);presets->setMaximumWidth(163);
        presets->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        presets->setMinimumContentsLength(5);tools->addWidget(presets);
        savePreset->setObjectName("dailyPresetStore");removePreset->setObjectName("dailyPresetDelete");restore->setObjectName("dailyRestore");
        for(auto b:{savePreset,removePreset,restore}){b->setProperty("chip",true);tools->addWidget(b);}
        savePreset->setToolTip("将当前选择另存为本地方案，不启动任务。");
        connect(restore,&QPushButton::clicked,this,[this]{presets->setCurrentIndex(0);edits_={};put(baseline_);});
        connect(presets,&QComboBox::activated,this,[this](int index){
            const auto chosen=presets->itemData(index).toJsonObject();
            if(presetChosen)presetChosen(presets->itemText(index),snapshot());
            edits_={};
            for(auto it=chosen.constBegin();it!=chosen.constEnd();++it){
                if(!definitions_.contains(it.key())||baseline_.value(it.key())==it.value())continue;
                if(auto spin=spin_.value(it.key())){
                    if(!it.value().isDouble()||it.value().toInt()<spin->minimum()||it.value().toInt()>spin->maximum())continue;
                }else if(toggles_.contains(it.key())){if(!it.value().isBool())continue;}
                else if(it.key()==extras_){
                    if(!it.value().isArray())continue;
                    bool valid=true;
                    for(const auto &entry:it.value().toArray())if(!values_.contains(entry.toString()))valid=false;
                    if(!valid)continue;
                }else if(!definitions_.value(it.key()).toObject()["options"].toArray().contains(it.value()))continue;
                edits_[it.key()]=it.value();
            }
            put(snapshot());
            if(edited)edited();
        });
        fields_=box(this,0,1);fields_->setContentsMargins(0,0,9,0);
        addRow(reward_,"副本奖励领取",pair("dailyReward",reward_,{"优先双倍","仅单倍"},{"Prefer Double","Single"}));
        addRow(priority_,"优先运行无音区或凝素领域",pair("dailyPriority",priority_,{"无音区优先","凝素领域优先"},{"Tacet First","Forgery First"}));
        const QStringList names{"无音区","凝素领域","模拟领域"};
        const QStringList codes{"dailyTacet","dailyForgery","dailySimulation"};
        for(int i=0;i<3;++i){
            if(i<2){
                const auto title=names[i]+" · F2 行号";
                addRow(targets_[i],title,stepper(title,targets_[i],codes[i]+"F2",1));
            }else{
                materialBox_=new classic::ComboBox;materialBox_->setAccessibleName("模拟领域材料");
                materialBox_->setObjectName("dailyMaterial");materialBox_->setMinimumHeight(31);
                materialBox_->addItem("共鸣者经验","Resonator EXP");materialBox_->addItem("武器经验","Weapon EXP");
                materialBox_->addItem("贝币","Shell Credit");
                materialBox_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                connect(materialBox_,&QComboBox::currentIndexChanged,this,[this](int n){
                    if(n>=0)stage(material_,materialBox_->itemData(n).toString());
                });
                addRow(material_,"模拟领域 · 材料选择",materialBox_);
            }
            const auto title=names[i]+" · 刷取次数";
            addRow(counts_[i],title,stepper(title,counts_[i],codes[i]+"Count"));
        }
        auto addSwitch=[this](const QString &title,const QString &key,const QString &id){
            addRow(key,title,toggle(title,key,id),true);
        };
        addSwitch("每日缺声骸时刷残像聚落","Farm Nightmare Nest for Daily Echo","dailyNest");
        auto extraHost=new QWidget;auto extraBox=box(extraHost,0,2);
        extraHost->setObjectName("dailyExtraSwitches");
        const QStringList additions{"检查每周乐园","自动刷所有梦魇巢穴","游戏提示可融合时合成弃置声骸","传送并刷取 4C 声骸","4C 声骸和高级技能材料"};
        for(int i=0;i<additions.size();++i){
            auto *entry=new QWidget;auto *line=row(8);entry->setLayout(line);
            line->setContentsMargins(0,3,0,3);
            auto *b=new classic::Switch;b->setObjectName("dailyExtra"+QString::number(i));
            b->setAccessibleName(additions[i]);b->setToolTip(additions[i]);
            auto *title=label(additions[i],"dailyFieldLabel",true);title->setBuddy(b);
            line->addWidget(title,1);line->addWidget(b,0,Qt::AlignVCenter);
            connect(b,&QAbstractButton::toggled,this,[this,i](bool on){
                if(filling_)return;
                auto list=edits_.value(extras_).isArray()?edits_.value(extras_).toArray():baseline_.value(extras_).toArray();
                if(on){if(!list.contains(values_[i]))list.append(values_[i]);}
                else for(int j=int(list.size())-1;j>=0;--j)if(list[j]==values_[i])list.removeAt(j);
                stage(extras_,list);
            });
            extrasButtons_.append(b);extraBox->addWidget(entry);
        }
        addRow(extras_,"每日完成后的附加任务（可多选）",extraHost);
        addRow("Task Retry","任务重试次数",stepper("任务重试次数","Task Retry","dailyRetry"));
        addSwitch("报错后退出","Exit with Error","dailyExitError");
        addSwitch("完成后退出软件","Exit After Task","dailyExitAfter");
        addSwitch("每日体力不足时使用体力魔方",cubes_,"dailyUseCubes");
        capHost_=stepper("每日体力魔方上限",cap_,"dailyCubeCap",0,4);
        addRow(cap_,"每日体力魔方上限",capHost_);
        auto footer=row();budget_=label("","caption");budget_->setObjectName("dailyPlanBudget");
        footer->addWidget(budget_);footer->addStretch();
        accounts->setObjectName("dailyMultiAccount");accounts->setProperty("chip",true);footer->addWidget(accounts);
        fields_->addLayout(footer);fields_->addStretch();
    }
    bool dirty()const{return !edits_.isEmpty();}
    QJsonObject snapshot()const{auto o=baseline_;for(auto it=edits_.constBegin();it!=edits_.constEnd();++it)o[it.key()]=it.value();return o;}
    QList<QPair<QString,QJsonValue>> changes()const{
        QList<QPair<QString,QJsonValue>> result;
        // Configure the limit before turning on opt-in consumption.
        for(auto it=edits_.constBegin();it!=edits_.constEnd();++it)if(it.key()!=cubes_)result.append(qMakePair(it.key(),it.value()));
        if(edits_.contains(cubes_))result.append(qMakePair(cubes_,edits_.value(cubes_)));
        return result;
    }
    void readTask(const QJsonObject &task){
        if(task.isEmpty())return;
        baseline_={};definitions_={};int row=0;
        for(const auto &v:task["fields"].toArray()){
            const auto f=v.toObject();const auto key=f["key"].toString();
            if(!spin_.contains(key)&&!toggles_.contains(key)&&!choices_.contains(key)&&key!=material_&&key!=extras_)continue;
            definitions_[key]=f;baseline_[key]=value(task,key);
            if(auto item=rows_.value(key)){
                if(fields_->indexOf(item)!=row){fields_->removeWidget(item);fields_->insertWidget(row,item);}
                ++row;
                item->setToolTip(f["description"].toString());
            }
            if(edits_.contains(key)&&edits_[key]==baseline_[key])edits_.remove(key);
            if(auto s=spin_.value(key))s->setToolTip(f["description"].toString());
            if(auto t=toggles_.value(key))t->setToolTip(f["description"].toString());
        }
        for(auto it=rows_.cbegin();it!=rows_.cend();++it)
            it.value()->setVisible(definitions_.contains(it.key())&&definitions_.value(it.key()).toObject()["visible"].toBool(true));
        put(snapshot());
    }
    void readPresets(const QJsonArray &items,const QString &pick={}){
        const auto name=pick.isEmpty()?presets->currentText():pick;
        QSignalBlocker block(presets);presets->clear();presets->addItem("默认方案");
        for(auto v:items){
            const auto o=v.toObject();const auto key=o["name"].toString();
            if(key=="默认方案")presets->setItemData(0,o["values"].toObject());
            else if(!key.isEmpty()&&o["values"].isObject())presets->addItem(key,o["values"].toObject());
        }
        presets->setCurrentIndex(qMax(0,presets->findText(name)));
        if(!baseline_.isEmpty())pulse();
    }
};
} // namespace okww::aurora
