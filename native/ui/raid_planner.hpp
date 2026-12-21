#pragma once
#include "classic_ui.hpp"
#include "control_theme.hpp"
#include "aurora_layout.hpp"
#include "seasonal/seasonal_buff_picker.hpp"
#include "runtime/seasonal_intel.hpp"
#include "wastes_panel.hpp"
#include <functional>
#include "runtime/endgame_plan.hpp"
#include "tower_controls.hpp"
#include "matrix_automation.hpp"
#include <QtWidgets>
#include <QPainter>

namespace okww::aurora {
// Edits are local until Apply. Presets contain the authored cycle, assignments,
// limits and preference IDs only -- never game state, network content or input.
class RaidPlanner final:public QDialog {
    using Plan=runtime::raid::Plan;
    using Directory=runtime::raid::Directory;
    using Group=runtime::raid::Unit;
    using Store=std::function<bool(const QJsonArray&,QString&)>;
    using AutoWriter=std::function<void(const QString &,std::function<void(QString)>)>;
    QString mode_;
    Directory roster_;
    QJsonObject cfg_;
    Plan original_;
    QList<Group> groups_;
    QJsonArray library_;
    Store store_;
    QString profileDir_;
    int activeTeam_=0;
    QJsonObject references_;
    QLabel *webSummary_=nullptr;
    bool loading_=true;
    AutoWriter autoWriter_;
    QTimer autoTimer_;
    QString lastSaved_,autoFailure_;
    bool writingPlan_=false,closeAfterSave_=false;
    QLineEdit *cycle_=nullptr;
    QComboBox *libraryBox_=nullptr,*baseCircuit_=nullptr;
    QPushButton *load_=nullptr,*remove_=nullptr,*apply_=nullptr,*save_=nullptr;
    QLabel *status_=nullptr,*summary_=nullptr;
    std::array<QLabel*,12> towerEnemies_{};
    std::array<QLabel*,12> towerCrews_{};
    mutable TowerControls towerControls_;
    QGridLayout *towerGrid_=nullptr;
    QStringList towerIds_;
    WastesPanel *seaPanel_=nullptr;
    std::array<QComboBox*,8> byTeam_{},byRound_{};
    std::array<QLabel*,8> computed_{};
    std::array<QPushButton*,4> baseCards_{};
    std::array<QLineEdit*,8> circuitNames_{};
    QHash<QString,QCheckBox*> forceTemplates_;
    QStringListModel *nameSuggestions_=nullptr;
    matrix_ui::Automation *automation_=nullptr;
    QHash<QString,QComboBox*> caps_;
    QHash<QString,QLabel*> spent_;
    QHash<QString,QProgressBar*> bars_;
    QHash<QString,QWidget*> limitsRows_;
    bool tower()const{return mode_=="TowerTask";}
    bool matrix()const{return mode_=="MatrixTask";}
    static QLabel *text(QString s,QString role="body",bool wrap=false){
        auto t=label(s,"",wrap);t->setProperty("tone",role);return t;
    }
    static QVBoxLayout *card(QBoxLayout *layout,int stretch=1){
        auto frame=new QFrame;frame->setObjectName("raidCard");
        layout->addWidget(frame,stretch);return box(frame,15,9);
    }
    QPushButton *action(QString id,QString title,std::function<void()> fn){
        auto b=new QPushButton(title);connect(b,&QPushButton::clicked,this,std::move(fn));b->setObjectName(id);
        b->setCursor(Qt::PointingHandCursor);b->setAutoDefault(false);b->setDefault(false);return b;
    }
    QComboBox *select(QString id,const QStringList &choices){
        auto c=new classic::ComboBox;c->setObjectName(id);c->addItems(choices);
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(3);c->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        c->setFocusPolicy(Qt::StrongFocus);c->installEventFilter(this);
        connect(c,&QComboBox::currentIndexChanged,this,[this]{refresh();});
        return c;
    }
    QLineEdit *input(QString id,QString hint,int length=64){
        auto e=new QLineEdit;e->setObjectName(id);e->setPlaceholderText(hint);e->setMaxLength(length);
        e->setMinimumWidth(40);e->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        connect(e,&QLineEdit::textChanged,this,[this]{refresh();});return e;
    }
    // Do not change a saved preference accidentally when scrolling past it.
    bool eventFilter(QObject *o,QEvent *event)override{
        if(event->type()==QEvent::Wheel&&(qobject_cast<QComboBox*>(o)||qobject_cast<QAbstractSpinBox*>(o))){
            event->ignore();return true;
        }
        return QDialog::eventFilter(o,event);
    }
    Plan inputs()const{
        Plan result(mode_);result.cycle=cycle_->text().trimmed();
        if(!tower())result.seasonal=references_;
        if(tower()){
            result.sidePolicy=towerControls_.value();
            result.upper=original_.upper;
            result.floorTeams=original_.floorTeams;
            result.effects=original_.effects; // Preserve legacy user data without showing obsolete note fields.
        }else if(matrix()){
            result.circuit=baseCircuit_->currentIndex()+1;
            automation_->apply(result.matrix);
            result.matrix.templates=original_.matrix.templates;
            for(auto i=forceTemplates_.constBegin();i!=forceTemplates_.constEnd();++i){
                if(i.value()->isChecked())result.matrix.templates.insert(i.key());
                else result.matrix.templates.remove(i.key());
            }
            // A newer/temporarily missing local ID must not be silently erased.
            result.limits=original_.limits;
            for(auto i=caps_.constBegin();i!=caps_.constEnd();++i){
                int choice=i.value()->currentIndex();
                if(choice>0)result.limits[i.key()]=choice;else result.limits.remove(i.key());
            }
            for(int i=0;i<8;++i){
                result.matrix.names[i]=circuitNames_[i]->text().trimmed();
                result.byTeam[i]=byTeam_[i]->currentIndex();
                result.byRound[i]=byRound_[i]->currentIndex();
            }
        }else{
            result.wastes=seaPanel_->result();
            result.wastes->enabled=true;
        }
        return result;
    }
    void loadFields(const Plan &p){
        loading_=true;cycle_->setText(p.cycle);
        if(!tower())references_=p.seasonal;
        if(tower()){
            auto loaded=p;loaded.migrateTowerSkip(cfg_);
            towerControls_.load(loaded.sidePolicy);
            original_.upper=loaded.upper;
            original_.floorTeams=loaded.floorTeams;
            original_.effects=loaded.effects;
        }else if(matrix()){
            baseCircuit_->setCurrentIndex(p.circuit-1);original_.limits=p.limits;
            original_.matrix.templates=p.matrix.templates;
            automation_->load(p.matrix);
            for(auto i=forceTemplates_.constBegin();i!=forceTemplates_.constEnd();++i)
                i.value()->setChecked(p.matrix.templates.contains(i.key()));
            for(auto i=caps_.constBegin();i!=caps_.constEnd();++i)i.value()->setCurrentIndex(p.limits.value(i.key(),0));
            for(int i=0;i<8;++i){
                circuitNames_[i]->setText(p.matrix.names[i]);
                byTeam_[i]->setCurrentIndex(p.byTeam[i]);byRound_[i]->setCurrentIndex(p.byRound[i]);
            }
        }else{
            seaPanel_->setAutoRefresh(references_.value("whiwa").toObject().value("auto_refresh").toBool(true));
            auto stages=p.wastes.value_or(sea::Stages{});
            if(!p.wastes || !p.wastes->enabled){
                const auto zone=cfg_.value("Target Zone").toString();
                const bool old=!cfg_.value(runtime::raid::planKey).toString().isEmpty()||
                    !cfg_.value("Upper Half Team").toString().isEmpty()||!cfg_.value("Lower Half Team").toString().isEmpty()||zone=="Regen";
                if(old)stages.mask=zone=="Regen"?0x7c0:0x3f; // 7–11 or 1–6
            }
            stages.enabled=true;seaPanel_->load(stages);
        }
        loading_=false;refresh();
    }
    QString scope() const {return matrix()?mode_+(cfg_.value("Run Stable Protocol").toBool()?"/stable":"/expansion"):mode_;}
    bool inScope(const QJsonObject &item)const {
        if(item["mode"].toString()!=mode_||item["v"].toInt()!=Plan::version)return false;
        return !matrix()||item["scope"].toString()==scope()||
            (item["scope"].isUndefined()&&scope()==mode_+"/expansion");
    }
    void populateLibrary(QString selected={}){
        libraryBox_->clear();
        for(auto v:library_){
            const auto item=v.toObject();
            if(inScope(item))
                libraryBox_->addItem(item["name"].toString(),item["data"].toString());
        }
        const int i=libraryBox_->findText(selected);
        libraryBox_->setCurrentIndex(i>=0?i:libraryBox_->count()?0:-1);
        load_->setEnabled(libraryBox_->count()>0);remove_->setEnabled(libraryBox_->count()>0);
        libraryBox_->setEnabled(libraryBox_->count()>0);
        for(auto b:{load_,remove_})b->setToolTip(b->isEnabled()?"":"暂无本副本方案，先另存当前规划。");
    }
    void message(const QString &s,bool error=false){
        status_->setText(s);status_->setToolTip(s);status_->setStyleSheet(controls::dark()?(error?"color:#ffb79a;":"color:#b9dfd0;"):(error?"color:#913713;":"color:#106249;"));
    }
    void savePreset(){
        const auto plan=inputs();
        bool ok=false;
        auto name=QInputDialog::getText(this,"另存副本规划","方案名称（仅此模式）",QLineEdit::Normal,{},&ok).trimmed();
        if(!ok||name.isEmpty())return;
        if(name.size()>32){message("方案名请限制在 32 个字以内。",true);return;}
        QJsonArray next=library_;
        int target=-1;
        for(int i=0;i<next.size();++i){
            const auto row=next[i].toObject();
            if(inScope(row)&&row["name"].toString().compare(name,Qt::CaseInsensitive)==0){target=i;break;}
        }
        if(target>=0&&QMessageBox::question(this,"覆盖副本规划","替换本机同名方案？",QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        if(target<0&&next.size()>=96){message("方案库已达上限，请先删除不再使用的方案。",true);return;}
        QJsonObject entry{{"name",name},{"v",Plan::version},{"mode",mode_},{"scope",scope()},{"data",plan.encode()}};
        if(target<0)next<<entry;else next[target]=entry;
        QString why;if(!store_(next,why)){message("另存失败："+why,true);return;}
        library_=next;populateLibrary(name);message("已另存为「"+name+"」。"+(autoWriter_?QString("修改会自动应用到当前副本。"):QString("点击保存并应用才会改变当前副本。")));
    }
    void deletePreset(){
        auto name=libraryBox_->currentText();if(name.isEmpty())return;
        if(QMessageBox::question(this,"删除副本规划","移除“"+name+"”？已应用的规划不受影响。",QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        QJsonArray next;
        for(auto v:library_){
            const auto item=v.toObject();
            if(!inScope(item)||item["name"].toString()!=name)next<<v;
        }
        QString why;if(!store_(next,why)){message("删除失败："+why,true);return;}
        library_=next;populateLibrary();message("已删除本机方案。");
    }
    void toolbar(QVBoxLayout *layout){
        auto head=row(9);
        head->addWidget(text(tower()?"逆境深塔 · 楼层与体力":matrix()?(cfg_.value("Run Stable Protocol").toBool()?"稳态协议 · 次数与增益":"奇点扩张 · 次数与增益"):"冥歌海墟 · 信物与增益","title"));
        head->addStretch();
        head->addWidget(text(tower()?"三塔共用 10 点 / 人":matrix()?"主副 C 各 1 次 · 辅助 2 次":"上下半分开配置 · 角色互斥","accent"));
        layout->addLayout(head);
        auto shortcuts=row(8);
        shortcuts->addWidget(text("周期","hint"));
        cycle_=input("raidCycle","本期名称或版本，例如 3.8 上半",24);
        shortcuts->addWidget(cycle_,1);
        shortcuts->addSpacing(12);
        shortcuts->addWidget(text(tower()?"逆境深塔配置方案":matrix()?
            (scope().endsWith("/stable")?"矩阵 · 稳态配置方案":"矩阵 · 奇点配置方案"):"冥歌海墟配置方案","hint"));
        libraryBox_=new classic::ComboBox;libraryBox_->setObjectName("raidLibrary");libraryBox_->setPlaceholderText("尚未另存方案");
        libraryBox_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);libraryBox_->setMinimumContentsLength(8);
        shortcuts->addWidget(libraryBox_,1);
        load_=action("raidLoad","载入",[this]{
            auto plan=Plan::read(mode_,libraryBox_->currentData().toString());if(!plan.error.isEmpty()){message(plan.error,true);return;}
            loadFields(plan);
        });
        save_=action("raidSaveAs","另存",[this]{savePreset();});
        remove_=action("raidDelete","删除",[this]{deletePreset();});
        for(auto b:{load_,save_,remove_})shortcuts->addWidget(b);
        layout->addLayout(shortcuts);populateLibrary();
        if(tower()||matrix()){
            namespace intel=runtime::raid::intel;
            using namespace seasonal;
            auto *source=CatalogSync::shared(tower()?Challenge::Tower:Challenge::Matrix,profileDir_);
            auto *line=text("","hint");
            auto *web=row(7);web->addWidget(line,1);
            auto *details=action("raidEnemyIntel","敌人与抗性",[this]{
                const auto data=intel::read(profileDir_,tower()?"toa":"dpmatrix");
                QDialog popup(this);popup.setWindowTitle("本期敌人与抗性");auto root=box(&popup,14,8);
                auto view=new QPlainTextEdit;view->setReadOnly(true);root->addWidget(view,1);
                QStringList rows;
                const int protocol=cfg_.value("Run Stable Protocol").toBool()?1:2;
                for(int a=1;a<=(tower()?3:2);++a)for(int b=1;b<=(tower()?4:24);++b){
                    if(!tower()&&a!=protocol)continue;
                    const auto foes=data.enemies(intel::key(a,b));if(foes.isEmpty())continue;
                    const auto place=tower()?runtime::raid::towerNames[a-1]+QString(" 第 %1 层").arg(b):QString("第 %1 轮").arg(b);
                    rows<<place+"\n"+intel::describe(foes);
                }
                view->setPlainText(rows.isEmpty()?"尚无可核实的本期资料。识别不到时不把怪物属性当成抗性。":rows.join("\n\n"));
                popup.resize(560,420);popup.exec();
            });
            auto *refresh=action("raidEnemyRefresh","手动更新",[source]{source->refresh();});
            web->addWidget(details);web->addWidget(refresh);layout->addLayout(web);
            const auto reflect=[=,this]{
                const auto data=intel::read(profileDir_,tower()?"toa":"dpmatrix");
                line->setText(source->busy()?"Encore · 后台更新中…":data.active()?
                    QString("Encore · 第 %1 期 · 仅作提示，游戏画面优先").arg(data.cycle):
                    "Encore · 暂无已核实本期资料");
                line->setToolTip(source->message());
                refresh->setEnabled(!CatalogSync::offlineOnly()&&!source->busy());
                if(tower())showTowerEnemies(data);
            };
            connect(source,&CatalogSync::changed,this,reflect);reflect();
        }
    }
    void showTowerEnemies(const runtime::raid::intel::Data &data){
        namespace intel=runtime::raid::intel;
        for(int n=0;n<12;++n){
            auto *view=towerEnemies_[n];if(!view)continue;
            const auto list=data.enemies(intel::key(n/4+1,n%4+1));
            const auto lines=intel::describe(list);
            view->setText(list.isEmpty()?"暂无已核实敌情":lines);
            view->setToolTip(list.isEmpty()?"可用顶部「手动更新」刷新，未核实数据不会用于抗性提示。":lines.toHtmlEscaped());
        }
    }
    void towerFields(QVBoxLayout *layout){
        auto body=new QWidget;
        auto fields=box(body,2,8);
        towerControls_.header(fields,[this](const QString &id,const QStringList &opts){return select(id,opts);},
                              [this]{refresh();});
        auto floors=new QGridLayout;
        floors->setHorizontalSpacing(8);floors->setVerticalSpacing(5);
        for(int t=0;t<3;++t){
            floors->setColumnStretch(t,1);
            auto heading=text(QStringList{"左塔 · 残响","中塔 · 深境","右塔 · 回音"}[t],"heading");
            floors->addWidget(heading,0,t);
            for(int i=0;i<4;++i){
                const auto n=t*4+i;
                auto tile=new QFrame;tile->setObjectName("raidCard");
                auto block=box(tile,9,3);
                auto line=row(6);
                const auto title=QString("第 %1 层").arg(i+1);
                line->addWidget(text(title,"heading"));line->addStretch();
                auto amount=text("","accent");line->addWidget(amount);
                towerControls_.trackAmount(t,i,amount);
                towerControls_.addSwitch(t,i,line);
                block->addLayout(line);
                auto crew=text("未配置","small",true);crew->setObjectName("raidFloorCrew"+QString::number(n));
                crew->setTextFormat(Qt::PlainText);
                block->addWidget(crew);towerCrews_[n]=crew;
                auto foe=text("暂无已核实敌情","hint",true);
                foe->setObjectName("raidFloorEnemy"+QString::number(n));
                foe->setAccessibleName(runtime::raid::towerNames[t]+title+"敌人与抗性");
                foe->setTextFormat(Qt::PlainText);
                block->addWidget(foe);towerEnemies_[n]=foe;
                floors->addWidget(tile,i+1,t);
            }
        }
        fields->addLayout(floors);
        towerControls_.hint(fields);
        auto head=row();head->addWidget(text("角色体力","heading"));head->addStretch();
        summary_=text("","accent",true);head->addWidget(summary_);fields->addLayout(head);
        auto ledger=new QWidget;
        auto grid=new QGridLayout(ledger);grid->setContentsMargins(2,0,2,0);
        grid->setVerticalSpacing(7);grid->setHorizontalSpacing(16);grid->setAlignment(Qt::AlignTop);
        towerGrid_=grid;
        fields->addWidget(ledger);
        fields->addStretch();
        auto scroll=aurora::scroll(body);scroll->setObjectName("raidTowerScroll");scroll->setMinimumHeight(120);
        layout->addWidget(scroll,1);
        showTowerEnemies(runtime::raid::intel::read(profileDir_,"toa"));
    }
    void updateTowerLedger(const runtime::raid::Usage &usage){
        QStringList ids;
        for(const auto &id:roster_.ids)if(usage.spent.contains(id)&&!ids.contains(id))ids<<id;
        auto grid=towerGrid_;
        if(ids==towerIds_&&grid->count()>0)return;
        towerIds_=ids;spent_.clear();bars_.clear();
        while(auto item=grid->takeAt(0)){delete item->widget();delete item;}
        for(int i=0;i<ids.size();++i){
            const auto id=ids[i];auto tile=new QWidget;
            auto inside=box(tile,0,2);auto desc=row(5);
            auto value=text("","accent");spent_[id]=value;
            desc->addWidget(text(roster_.display.value(id),"small"));desc->addStretch();desc->addWidget(value);inside->addLayout(desc);
            auto bar=new QProgressBar;bar->setTextVisible(false);bar->setRange(0,10);bar->setFixedHeight(5);
            bars_[id]=bar;inside->addWidget(bar);grid->addWidget(tile,i/4,i%4);
        }
        if(ids.isEmpty())grid->addWidget(text("尚未指定角色。先在编队页保存队伍，再核对每人的体力。","hint"),0,0,1,4);
        for(int i=0;i<4;++i)grid->setColumnStretch(i,1);
    }
    void selectReferences(){
        using namespace okww::seasonal;
        QList<TeamScope> scopes{TeamScope{"default","本期默认"}};
        QString initial;
        for(int i=0;i<groups_.size()&&i<8;++i){
            if(groups_.at(i).people.isEmpty())continue;
            auto key="team"+QString::number(i);
            scopes.append(TeamScope{key,QString("第 %1 队").arg(i+1)});
            if(i==activeTeam_)initial=key;
        }
        BuffPicker picker(Challenge::Matrix,profileDir_,references_,scopes,initial,this);
        picker.preferProtocol(cfg_.value("Run Stable Protocol").toBool()?"稳态协议":"奇点扩张");
        if(picker.exec()!=QDialog::Accepted)return;
        references_=picker.resultDraft();refresh();
    }
    void refreshReferences(){
        if(!webSummary_)return;
        const auto key=matrix()?"dpmatrix":"whiwa";
        const auto choices=references_.value(key).toObject().value("choices").toObject();
        QStringList items;
        for(auto it=choices.constBegin();it!=choices.constEnd();++it){
            const auto target=it.key().section('/',0,0);
            const auto subject=matrix()?(target=="default"?QString("默认"):QString("第 %1 队").arg(target.mid(4).toInt()+1))
                                       :it.key().endsWith("/upper")?QString("上半"):QString("下半");
            for(const auto &r:it.value().toArray()){
                const auto name=r.toObject().value("name").toString().simplified().left(64);
                if(!name.isEmpty())items<<subject+" · "+name;
            }
        }
        if(nameSuggestions_){
            QStringList labels;
            for(auto it=choices.constBegin();it!=choices.constEnd();++it)for(const auto &r:it.value().toArray()){
                const auto name=r.toObject().value("name").toString().simplified().left(64);
                if(!name.isEmpty()&&!labels.contains(name))labels<<name;
            }
            if(nameSuggestions_->stringList()!=labels)nameSuggestions_->setStringList(labels);
        }
        const auto value=items.isEmpty()?QString(matrix()?"回路位置按游戏内顺序；本期资料可选。":"按各关卡队伍设置优先级。"):
            QString("已选参考 %1 项   /   ").arg(items.size())+items.join("   ·   ");
        webSummary_->setText(webSummary_->fontMetrics().elidedText(value,Qt::ElideRight,matrix()?385:690));
        webSummary_->setToolTip(value.toHtmlEscaped());
        webSummary_->setAccessibleName(value);
    }
    void wastesFields(QVBoxLayout *layout){
        layout->setSpacing(8);
        auto hint=text("为选定关卡的上下半分别设置优先级；按顺序匹配已确认可携带的信物。","hint",true);
        layout->addWidget(hint);
        seaPanel_=new WastesPanel(roster_,cfg_,[this]{refresh();},profileDir_);
        layout->addWidget(aurora::scroll(seaPanel_),1);
    }
    QPushButton *matrixCard(int index,const QString &id,QWidget *owner){
        auto button=new QPushButton(index==0?"用默认":QString("第 %1 张").arg(index),owner);
        button->setObjectName(id);
        button->setCheckable(true);button->setAutoDefault(false);
        button->setProperty("modeSelect",true);
        button->setMinimumHeight(42);button->setIconSize({24,24});
        button->setAccessibleName(index==0?"使用默认增幅":QString("选择游戏内第 %1 张增幅回路").arg(index));
        button->setToolTip(button->accessibleName());
        const auto tone=QList<QColor>{QColor("#708299"),QColor("#486fd0"),QColor("#8a5ac1"),QColor("#257e77"),QColor("#af613e")}.value(index);
        QPixmap badge(48,48);badge.fill(Qt::transparent);
        QPainter painter(&badge);painter.setRenderHint(QPainter::Antialiasing);painter.setPen(Qt::NoPen);
        painter.setBrush(tone);painter.drawRoundedRect(QRectF(1,1,46,46),12,12);
        painter.setPen(Qt::white);auto font=painter.font();font.setPixelSize(26);font.setBold(true);painter.setFont(font);
        painter.drawText(badge.rect(),Qt::AlignCenter,index?QString::number(index):QString("↶"));
        painter.end();badge.setDevicePixelRatio(2);button->setIcon(QIcon(badge));
        return button;
    }
    void editMatrixCircuit(int i){
        QDialog editor(this);editor.setWindowTitle(QString("第 %1 队 · 配置回路").arg(i+1));
        editor.setObjectName("matrixTeamCircuitDialog");editor.setStyleSheet(controls::panel(""));
        auto layout=box(&editor,18,11);
        layout->addWidget(text(QString("第 %1 队 · %2").arg(i+1).arg(teamSummary(i)),"heading",true));
        layout->addWidget(text("选默认或游戏内位置。填卡名时改为按名核对；确认过期且允许自动回退时用本期默认。","hint",true));
        auto cards=row(7);auto group=new QButtonGroup(&editor);
        for(int n=0;n<=4;++n){
            auto pick=matrixCard(n,"matrixTeamCard"+QString::number(n),&editor);
            group->addButton(pick,n);pick->setChecked(n==byTeam_[i]->currentIndex());cards->addWidget(pick,1);
        }
        layout->addLayout(cards);
        auto extra=new QPushButton("按卡名匹配（可选）");classic::setDisclosureButton(extra);
        auto name=new QLineEdit(circuitNames_[i]->text());
        name->setObjectName("matrixOptionalCircuitName");name->setMaxLength(64);
        name->setPlaceholderText("游戏内完整名称");name->setAccessibleName("回路卡名");
        auto completion=new QCompleter(nameSuggestions_,name);completion->setCaseSensitivity(Qt::CaseInsensitive);
        completion->setFilterMode(Qt::MatchContains);name->setCompleter(completion);
        connect(extra,&QPushButton::toggled,name,&QWidget::setVisible);
        extra->setChecked(!name->text().isEmpty());name->setVisible(extra->isChecked());
        layout->addWidget(extra);layout->addWidget(name);
        auto buttons=new QDialogButtonBox(QDialogButtonBox::Cancel|QDialogButtonBox::Ok);
        buttons->button(QDialogButtonBox::Ok)->setText("应用到本队");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        connect(buttons,&QDialogButtonBox::rejected,&editor,&QDialog::reject);
        connect(buttons,&QDialogButtonBox::accepted,&editor,&QDialog::accept);
        layout->addWidget(buttons);editor.resize(610,245);
        if(editor.exec()!=QDialog::Accepted)return;
        byTeam_[i]->setCurrentIndex(qMax(0,group->checkedId()));
        circuitNames_[i]->setText(name->text().trimmed());refresh();
    }
    QString teamSummary(int i)const{
        auto names=groups_.value(i).people;
        for(auto &name:names){
            const auto id=roster_.id(name);
            if(!id.isEmpty())name=roster_.display.value(id,name);
        }
        return names.join(" · ");
    }
    void matrixFields(QVBoxLayout *layout){
        auto pair=row(12);auto circuits=card(pair,12);auto side=card(pair,9);
        auto tabs=new QTabWidget;tabs->setObjectName("raidMatrixTabs");side->addWidget(tabs,1);
        auto roles=new QWidget;auto limits=box(roles,3,8);
        tabs->addTab(roles,"次数概览");
        automation_=new matrix_ui::Automation([this]{refresh();});
        tabs->addTab(aurora::scroll(automation_),"自动设置");
        auto advanced=new QWidget;auto rounds=box(advanced,10,9);
        tabs->addTab(aurora::scroll(advanced),"轮次覆盖");
        rounds->addWidget(text("例如，第 2 轮指定第 3 张，不管该轮哪支队伍出战，都选第 3 张。保留「继承」则按队伍设置，队伍未指定时用默认卡。","hint",true));

        nameSuggestions_=new QStringListModel(this);
        auto heading=row();heading->addWidget(text("默认增幅回路","heading"));heading->addStretch();
        auto choose=action("raidPickCircuits","本期回路资料",[this]{selectReferences();});
        choose->setProperty("seasonal",true);heading->addWidget(choose);circuits->addLayout(heading);
        auto defaults=row(6);auto defaultGroup=new QButtonGroup(this);
        baseCircuit_=select("raidCircuit",{"第 1 项","第 2 项","第 3 项","第 4 项"});
        baseCircuit_->setParent(this);baseCircuit_->hide();
        for(int i=0;i<4;++i){
            auto tile=matrixCard(i+1,"raidDefaultCircuitCard"+QString::number(i+1),this);
            baseCards_[i]=tile;defaultGroup->addButton(tile,i);defaults->addWidget(tile,1);
        }
        connect(defaultGroup,&QButtonGroup::idClicked,baseCircuit_,&QComboBox::setCurrentIndex);
        circuits->addLayout(defaults);
        webSummary_=text("","accent");webSummary_->setObjectName("raidBuffSummary");
        webSummary_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);circuits->addWidget(webSummary_);
        circuits->addWidget(text("已保存队伍","heading"));
        auto rows=new QWidget;auto cards=box(rows,0,6);
        const QStringList choices{"继承","第 1 张","第 2 张","第 3 张","第 4 张"};
        int shown=0;
        for(int i=0;i<8;++i){
            byTeam_[i]=select("raidTeamCircuit"+QString::number(i),choices);
            byTeam_[i]->setParent(this);byTeam_[i]->hide();
            auto name=input("raidCircuitName"+QString::number(i),"");name->setParent(this);name->hide();
            circuitNames_[i]=name;
            auto round=row(10);round->addWidget(text(QString("第 %1 轮").arg(i+1)));
            byRound_[i]=select("raidRoundCircuit"+QString::number(i),choices);
            round->addWidget(byRound_[i],1);rounds->addLayout(round);
            auto line=teamSummary(i);
            computed_[i]=text("","accent");computed_[i]->setObjectName("raidEffective"+QString::number(i));
            if(line.isEmpty()){computed_[i]->setParent(this);computed_[i]->hide();continue;}
            ++shown;auto frame=new QFrame;frame->setObjectName("raidCard");
            auto values=box(frame,10,4);auto bar=row(8);
            bar->addWidget(text(QString("第 %1 队").arg(i+1),"accent"));
            auto caption=text(line,"body",true);caption->setObjectName("matrixReadOnlyTeam"+QString::number(i));
            caption->setToolTip(line);bar->addWidget(caption,1);
            auto configure=action("matrixConfigureCircuit"+QString::number(i),"配置回路",[this,i]{editMatrixCircuit(i);});
            bar->addWidget(configure);values->addLayout(bar);values->addWidget(computed_[i]);cards->addWidget(frame);
        }
        rounds->addStretch();
        if(!shown)cards->addWidget(text("尚未配置队伍。请返回副本配置，先保存队伍。","hint",true));
        cards->addStretch();
        auto grid=aurora::scroll(rows);grid->setObjectName("raidCircuitList");grid->setMinimumHeight(162);
        circuits->addWidget(grid,1);
        circuits->addWidget(text("卡片序号按游戏内位置，不按网页排序。每场结算后重读次数，再选下一队。","hint",true));
        auto names=row();names->addWidget(text("角色  ·  预计使用 / 上限","hint"));names->addStretch();
        summary_=text("","accent");names->addWidget(summary_);limits->addLayout(names);
        auto filter=input("raidLimitSearch","搜索角色或英文标识");limits->addWidget(filter);
        auto lines=new QWidget;auto content=box(lines,1,6);
        const auto usage=runtime::raid::account(original_,roster_,cfg_);
        auto ordered=roster_.ids;
        std::stable_sort(ordered.begin(),ordered.end(),[&](const auto &a,const auto &b){return usage.spent.value(a)>usage.spent.value(b);});
        for(const auto &id:ordered){
            auto entry=new QWidget;auto line=row(4);entry->setLayout(line);limitsRows_[id]=entry;
            entry->setVisible(usage.spent.value(id)>0||original_.limits.contains(id)||original_.matrix.templates.contains(id));
            auto name=text(roster_.display.value(id));name->setMinimumWidth(65);name->setToolTip(id);
            line->addWidget(name,1);
            const auto role=QStringList{"主 C","副 C","辅助"}.value(roster_.jobs.value(id,-1),"待核对");
            auto tag=text(role,"hint");tag->setMinimumWidth(32);line->addWidget(tag);
            auto value=text("","accent");value->setMinimumWidth(36);spent_[id]=value;line->addWidget(value);
            auto meter=new QProgressBar;meter->setFixedSize(32,9);meter->setTextVisible(false);
            meter->setAccessibleName(roster_.display.value(id)+"已使用次数");
            bars_[id]=meter;line->addWidget(meter);
            auto cap=select("raidLimit-"+id,{QString("默认 %1 次").arg(roster_.baseLimit(id)),"1 次","2 次","3 次"});
            cap->setMinimumWidth(96);cap->setToolTip("以本期规则为准。只对该角色生效，与队伍槽位无关。");
            caps_[id]=cap;line->addWidget(cap);
            auto trial=new QCheckBox("模板");trial->setObjectName("raidTemplate-"+id);
            trial->setAccessibleName(roster_.display.value(id)+"使用模板");
            trial->setToolTip("点名使用 90 级模板，优先于未练角色策略；与本体共用次数。");
            connect(trial,&QCheckBox::toggled,this,[this]{refresh();});
            forceTemplates_[id]=trial;line->addWidget(trial);content->addWidget(entry);
        }
        auto none=text("没有已配置或匹配的角色。可搜索其他角色的次数规则。","hint",true);none->setVisible(usage.spent.isEmpty());content->addWidget(none);content->addStretch();
        connect(filter,&QLineEdit::textChanged,this,[this,none,usage](const QString &text){
            int count=0;
            for(auto i=limitsRows_.cbegin();i!=limitsRows_.cend();++i){
                const auto word=text.trimmed();
                const bool match=word.isEmpty()?(usage.spent.value(i.key())>0||original_.limits.contains(i.key())||original_.matrix.templates.contains(i.key())):
                    i.key().contains(word,Qt::CaseInsensitive)||roster_.display.value(i.key()).contains(word,Qt::CaseInsensitive);
                i.value()->setVisible(match);if(match)++count;
            }
            none->setVisible(!count);
        });
        auto ledger=aurora::scroll(lines);ledger->setObjectName("raidMatrixLedger");ledger->setMinimumHeight(180);limits->addWidget(ledger,1);
        limits->addWidget(text("次数为本方案预估。勾选「模板」后优先使用该角色的 90 级模板，与本体共用次数。","hint",true));
        layout->addLayout(pair,1);
    }
    void refresh(){
        if(loading_)return;
        refreshReferences();
        auto p=inputs();auto structural=Plan::read(mode_,p.encode()).error;
        auto ledger=runtime::raid::account(p,roster_,cfg_);
        if(tower()){
            for(int n=0;n<12;++n) {
                auto members=runtime::raid::members(p.towerCrew(cfg_,n/4,n%4));
                auto &crew=towerCrews_[n];
                const auto caption=(p.towerRun(n/4,n%4)?QString{}:QString("跳过 · "))+(members.isEmpty()?QString("未配置"):members.join("、"));
                crew->setText(caption);
                crew->setToolTip(caption);
            }
            towerControls_.render(p.sidePolicy,true);
            updateTowerLedger(ledger);
            summary_->setText(QString("已指定 %1 人 · 跳过和挑战合计").arg(towerIds_.size()));
        }else if(matrix()){
            summary_->setText(QString("特例 %1 · 模板 %2").arg(p.limits.size()).arg(p.matrix.templates.size()));
            for(int i=0;i<4;++i)baseCards_[i]->setChecked(p.circuit==i+1);
            for(int i=0;i<8;++i){
                const auto name=p.matrix.names[i];
                const int position=p.byTeam[i]?p.byTeam[i]:p.circuit;
                const auto fallback=QString("第 %1 张").arg(position);
                const auto chosen=!name.isEmpty()?QString("按卡名：%1").arg(name):
                    p.byTeam[i]?fallback:QString("用默认 · %1").arg(fallback);
                computed_[i]->setText(chosen);computed_[i]->setToolTip(chosen.toHtmlEscaped());
            }
        }
        for(auto i=spent_.cbegin();i!=spent_.cend();++i){
            auto v=i.value();const auto used=ledger.spent.value(i.key()),limit=p.limit(roster_,i.key());
            v->setText(QString("%1 / %2").arg(used).arg(limit));
            v->setStyleSheet(controls::dark()?(used>limit?"color:#ff987e;":used==limit?"color:#86e3cd;":"color:#c8b6fc;"):
                (used>limit?"color:#983216;":used==limit?"color:#11634f;":"color:#593892;"));
            v->setToolTip(ledger.owners.value(i.key()).join("、"));
            if(auto bar=bars_.value(i.key())){
                bar->setRange(0,limit);bar->setValue(qMin(limit,used));
                bar->setToolTip(v->text()+" · "+v->toolTip());
                bar->setStyleSheet(used>limit?"QProgressBar::chunk{background:#f78d7a;}":"");
            }
        }
        const bool valid=structural.isEmpty();
        // Profiles can contain a partial middle tower from the previous version.
        // Let users repair the plan separately; preflight still blocks execution.
        const bool permitted=valid&&(ledger.error.isEmpty()||ledger.error.contains("只配置了一队"));
        apply_->setEnabled(permitted);save_->setEnabled(valid);
        apply_->setToolTip(!valid?structural:!permitted?ledger.error:"只更新当前副本，已入队快照不变。");
        if(!valid&&p.wastes&&(!p.wastes->mask||!ledger.error.isEmpty()))message(ledger.error.isEmpty()?QString("至少勾选一个海墟关卡"):ledger.error,true);
        else if(!valid)message(structural,true);
        else if(!ledger.error.isEmpty())message(ledger.error,true);
        else if(p.wastes&&p.wastes->enabled)message("按队伍优先级匹配信物，运行时复核库存和关卡；配置为空时不自动选择。");
        else message(tower()?"仅统计已保存的明确编队，沿用当前编队的消耗未知。":
                     matrix()?(p.matrix.prepareOnly?"仅编队，不进入挑战。已入队快照不变。":p.matrix.capture?"截图仅存本机，可能含昵称和 UID。已入队快照不变。":"每队出战前核实可用次数，确认不了就暂停。已入队快照不变。"):"未设置优先级时不会自动选择。");
        if(autoWriter_){
            const bool changed=p.encode()!=lastSaved_;
            if(changed&&valid&&!writingPlan_)autoTimer_.start();
            const QString saveText=!changed?"已自动保存":writingPlan_?"正在自动保存…":!valid?"未保存 · 配置尚未完整":"修改将自动保存";
            status_->setText(saveText+" · "+status_->text());status_->setToolTip(status_->text());
        }
    }
    void commitAuto(){
        if(!autoWriter_||writingPlan_)return;
        const auto draft=inputs().encode();
        if(draft==lastSaved_){
            if(closeAfterSave_)QDialog::done(QDialog::Accepted);
            return;
        }
        const auto structural=Plan::read(mode_,draft).error;
        if(!structural.isEmpty()){
            closeAfterSave_=false;message("未自动保存："+structural,true);return;
        }
        writingPlan_=true;message("正在自动保存…");
        QPointer<RaidPlanner> guard(this);
        autoWriter_(draft,[guard,draft](const QString &error){
            if(!guard)return;
            auto self=guard.data();self->writingPlan_=false;self->autoFailure_=error;
            if(!error.isEmpty()){
                self->closeAfterSave_=false;self->message("自动保存失败："+error,true);
                return;
            }
            self->lastSaved_=draft;
            if(self->inputs().encode()!=draft){self->autoTimer_.start(1);return;}
            self->refresh();
            if(self->closeAfterSave_)self->QDialog::done(QDialog::Accepted);
        });
    }
    void done(int result)override{
        if(!autoWriter_){QDialog::done(result);return;}
        if(!writingPlan_&&inputs().encode()==lastSaved_){QDialog::done(result);return;}
        const auto invalid=Plan::read(mode_,inputs().encode()).error;
        if(!autoFailure_.isEmpty()||!invalid.isEmpty()){
            if(QMessageBox::question(this,"配置尚未保存","有修改未能保存。是否关闭并放弃这次未保存的修改？",
                QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Discard)
                QDialog::done(result);
            return;
        }
        closeAfterSave_=true;autoTimer_.stop();commitAuto();
    }
    void look(){
        setAttribute(Qt::WA_StyledBackground);
        setStyleSheet(controls::panel(QStringLiteral(R"(
            QDialog#raidPlannerDialog QPushButton { padding:4px 15px; min-height:21px; font-size:13px; }
            QDialog#raidPlannerDialog QComboBox { padding-right:19px; }
            QDialog#raidPlannerDialog QLabel[tone="small"] { font-size:12px; }
        )")));
    }
  public:
    explicit RaidPlanner(QWidget *owner,const QString &mode,Directory directory,QJsonObject cfg,QJsonArray library,Store store,QString profileDir={},int activeTeam=0)
        :QDialog(owner),mode_(mode),roster_(std::move(directory)),cfg_(std::move(cfg)),
         original_(Plan::read(mode,cfg_.value(runtime::raid::planKey).toString())),
         groups_(runtime::raid::units(original_,cfg_)),library_(std::move(library)),store_(std::move(store)),
         profileDir_(std::move(profileDir)),activeTeam_(activeTeam){
        setObjectName("raidPlannerDialog");setWindowTitle("副本规划 · 配置与增益");
        look();
        const auto screen=owner->screen();auto room=screen?screen->availableGeometry().size()-QSize(50,76):QSize(1096,680);
        resize(QSize(tower()||matrix()?1080:986,tower()||matrix()?679:625).boundedTo(room));
        auto layout=box(this,20,12);toolbar(layout);
        if(tower())towerFields(layout);else if(matrix())matrixFields(layout);else wastesFields(layout);
        auto footer=row(8);
        status_=text("","hint",true);status_->setObjectName("raidPlanStatus");
        if(tower())status_->setFixedHeight(36);
        footer->addWidget(status_,1);
        footer->addWidget(action("raidReset","恢复默认",[this]{
            if(!tower()){loadFields(Plan(mode_));return;}
            auto initial=Plan::freshTower();
            initial.floorTeams=original_.floorTeams;initial.upper=original_.upper;initial.effects=original_.effects;
            loadFields(initial);
        }));
        footer->addWidget(action("raidCancel","取消",[this]{reject();}));
        apply_=action("raidApply","保存并应用",[this]{
            refresh();if(!apply_->isEnabled())return;
            if(!original_.error.isEmpty()&&QMessageBox::question(this,"替换无法读取的方案","原配置版本不匹配，确认用当前内容替换？",
              QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
            accept();
        });
        footer->addWidget(apply_);layout->addLayout(footer);
        loadFields(original_);
        if(!original_.error.isEmpty())message(original_.error+" · 暂时显示默认值，取消可保留原配置。",true);
    }
    void enableAutoSave(AutoWriter writer){
        if(!original_.error.isEmpty())return;
        autoWriter_=std::move(writer);lastSaved_=inputs().encode();
        autoTimer_.setSingleShot(true);autoTimer_.setInterval(290);
        connect(&autoTimer_,&QTimer::timeout,this,[this]{commitAuto();});
        if(auto dismiss=findChild<QPushButton*>("raidCancel"))dismiss->setText("关闭");
        apply_->hide();
        refresh();
    }
    QString resultData()const{return inputs().encode();}
};
} // namespace okww::aurora
