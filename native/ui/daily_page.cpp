#include "aurora.hpp"
#include "daily_strategy.hpp"
#include "daily_task_routes.hpp"
#include "guide_presets.hpp"
#include "runtime/ocr.hpp"
#include <algorithm>
#include <QTreeWidget>
#include <QTextBlock>
#include <QProgressBar>
#include <QSlider>
#include <QSignalBlocker>

namespace okww {
using namespace aurora;
namespace {
const auto &taskIds=daily_routes::ids;
const auto &pageNames=daily_routes::names;
const QStringList targets{"","无音区","Boss","领域",""};
const QStringList targetKeys{"","Which Tacet Suppression to Farm","Which Boss Challenge to Teleport","Which Forgery Challenge to Farm",""};
const QStringList fieldGroups{"","Tacet Suppression Count","Repeat Farm Count","Forgery Challenge Count",""};
// IDs, not row numbers, back both clicks and queue routes. A reorder changes
// only this list's layout; the checked task and any unfinished edit stay put.
class DailyDrag final:public classic::CenteredToolButton {
    QPoint down_;
    bool dragging_=false;
  public:
    using classic::CenteredToolButton::CenteredToolButton;
    std::function<void(QPoint,bool)> track;
    std::function<void(int)> step;
  protected:
    void mousePressEvent(QMouseEvent *e)override{
        down_=e->globalPosition().toPoint();dragging_=false;
        QToolButton::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent *e)override{
        const auto at=e->globalPosition().toPoint();
        if(e->buttons().testFlag(Qt::LeftButton)&&(dragging_||(at-down_).manhattanLength()>=QApplication::startDragDistance())){
            dragging_=true;if(track)track(at,false);e->accept();return;
        }
        QToolButton::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e)override{
        if(dragging_&&e->button()==Qt::LeftButton){
            dragging_=false;setDown(false);if(track)track(e->globalPosition().toPoint(),true);e->accept();return;
        }
        QToolButton::mouseReleaseEvent(e);
    }
    void keyPressEvent(QKeyEvent *e)override{
        if(e->modifiers()==Qt::AltModifier&&(e->key()==Qt::Key_Up||e->key()==Qt::Key_Down)){
            if(step)step(e->key()==Qt::Key_Up?-1:1);e->accept();return;
        }
        QToolButton::keyPressEvent(e);
    }
};
class DailyRoutes final:public QWidget {
    QVBoxLayout *rows_=box(this,0,10);
    QFrame *mark_=new QFrame(this);
    QTimer *scroll_=new QTimer(this);
    QScrollArea *area_=nullptr;
    QButtonGroup *sections_=nullptr;
    QWidget *editor_=nullptr;
    QHash<QString,classic::ExpandCard*> entries_;
    QHash<QString,QToolButton*> actions_,addActions_;
    QHash<QString,QString> descriptions_;
    QStringList order_;
    QPoint pointer_;
    bool initialized_=false,changing_=false;
    QString active_;
    QString filter_;
    int pin(){
        const int y=mapFromGlobal(pointer_).y();
        int to=0;
        while(to<order_.size()&&entries_.value(order_[to])->geometry().center().y()<=y)++to;
        const auto line=to<order_.size()?entries_.value(order_[to])->y()-4:entries_.value(order_.last())->geometry().bottom()+3;
        mark_->setGeometry(0,qBound(0,line,qMax(0,height()-3)),width(),3);
        mark_->show();mark_->raise();return to;
    }
    void place(const QStringList &order){
        order_=order;
        for(int i=0;i<order_.size();++i){
            auto *card=entries_.value(order_[i]);rows_->removeWidget(card);rows_->insertWidget(i,card);
        }
        rows_->activate();setProperty("routeOrder",order_);
    }
    void moveTask(const QString &id,int to){
        const int from=order_.indexOf(id);
        if(!filter_.isEmpty()||from<0||to<0||to>=order_.size()||from==to)return;
        auto next=order_;next.move(from,to);
        if(persist&&persist(next)){place(next);area_->ensureWidgetVisible(entries_.value(id),0,8);}
    }
  public:
    std::function<bool(const QStringList&)> persist;
    std::function<void(QString)> quickTask;
    std::function<bool(QString)> quickQueue;
    std::function<void()> opened;
    DailyRoutes(){
        setObjectName("dailyRoutes");mark_->hide();
        mark_->setAttribute(Qt::WA_TransparentForMouseEvents);
        mark_->setStyleSheet("background:palette(highlight);border:none;");
        rows_->addStretch();scroll_->setInterval(40);
        connect(scroll_,&QTimer::timeout,this,[this]{
            if(!QApplication::mouseButtons().testFlag(Qt::LeftButton)){mark_->hide();scroll_->stop();return;}
            const auto viewport=area_->viewport();auto bar=area_->verticalScrollBar();
            const auto p=viewport->mapFromGlobal(pointer_);
            if(p.x()<0||p.x()>=viewport->width()){mark_->hide();return;}
            if(p.y()<22)bar->setValue(bar->value()-13);
            else if(p.y()>viewport->height()-22)bar->setValue(bar->value()+13);
            pin();
        });
    }
    void seek(const QString &id){
        auto *card=entries_.value(id);
        if(!card||!editor_)return;
        const auto index=taskIds.indexOf(id);
        if(index<0)return;
        sections_->button(index)->setChecked(true);
        if(changing_)return;
        QScopedValueRollback<bool> lock(changing_,true);
        if(!active_.isEmpty()&&active_!=id)entries_.value(active_)->setExpanded(false);
        active_=id;
        card->body()->layout()->addWidget(editor_);
        if(!card->expanded())card->setExpanded(true);
        editor_->show();
        if(opened)opened();
        QTimer::singleShot(0,area_,[this,card]{
            area_->ensureVisible(card->x(),card->y(),2,8);
        });
    }
    QString openId()const{return active_;}
    void mount(QWidget *editor){editor_=editor;}
    void setup(QScrollArea *area,QButtonGroup *sections){
        area_=area;sections_=sections;
        for(int i=0;i<taskIds.size();++i){
            const auto id=taskIds[i];
            auto *card=new classic::ExpandCard(pageNames[i],{});
            card->setProperty("taskId",id);card->setObjectName("daily-"+id);
            card->setCompactHeader();card->useCenteredSettingsButton();box(card->body(),14,4);
            entries_[id]=card;
            auto *selector=new QRadioButton(this);selector->hide();sections->addButton(selector,i);
            auto actionSize=[](QToolButton *button){
                button->setFixedSize(classic::CenteredToolButton::actionSize());
                button->setProperty("dailyHeaderAction",true);
            };
            auto *quick=new classic::CenteredToolButton;actionSize(quick);quick->setObjectName("dailyQuickStart-"+id);
            quick->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);quick->setCursor(Qt::PointingHandCursor);
            quick->setProperty("dailyQuickAction",true);
            actions_[id]=quick;card->actions->addWidget(quick);
            connect(quick,&QToolButton::clicked,this,[this,id]{if(quickTask)quickTask(id);});
            auto *enqueue=new classic::CenteredToolButton;actionSize(enqueue);
            enqueue->setObjectName("dailyQuickQueue-"+id);enqueue->setText("加入队列");
            enqueue->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            enqueue->setCursor(Qt::PointingHandCursor);
            enqueue->setAccessibleName("加入队列："+pageNames[i]);enqueue->setToolTip("使用当前已保存的设置加入队列");
            classic::setFluentIcon(enqueue,"Add");
            addActions_[id]=enqueue;card->actions->addWidget(enqueue);
            connect(enqueue,&QToolButton::clicked,this,[this,id,enqueue]{
                if(!quickQueue||!quickQueue(id))return;
                enqueue->setText("已加入");
                QTimer::singleShot(1000,enqueue,[enqueue]{enqueue->setText("加入队列");});
            });
            auto *drag=new DailyDrag;drag->setText("⠿");actionSize(drag);
            drag->setObjectName("dailyDrag-"+id);
            drag->setCursor(Qt::OpenHandCursor);drag->setToolTip("拖动排序，或按 Alt + ↑ / ↓");
            drag->setAccessibleName("调整"+pageNames[i]+"的顺序");
            card->actions->addWidget(drag);
            card->onExpanded=[this,id](bool yes){
                if(changing_)return;
                if(yes)seek(id);
                else if(active_==id)active_.clear();
            };
            drag->step=[this,id](int d){moveTask(id,order_.indexOf(id)+d);};
            drag->track=[this,id](QPoint pos,bool drop){
                if(!filter_.isEmpty())return;
                pointer_=pos;
                auto *view=area_->viewport();
                const bool inside=view->rect().contains(view->mapFromGlobal(pos));
                if(!drop){if(inside)pin();else mark_->hide();scroll_->start();return;}
                scroll_->stop();const int slot=inside?pin():-1;mark_->hide();
                if(slot>=0)moveTask(id,slot-(slot>order_.indexOf(id)?1:0));
            };
        }
        place(taskIds);sections->button(0)->setChecked(true);
        updateQuickActions([](const QString&){return qMakePair(false,false);});
    }
    void filter(QString text){
        filter_=text.trimmed();
        for(int i=0;i<taskIds.size();++i)
            entries_.value(taskIds[i])->setVisible(filter_.isEmpty()||
                (pageNames[i]+" "+descriptions_.value(taskIds[i])).contains(filter_,Qt::CaseInsensitive));
    }
    void updateQuickQueue(const std::function<bool(const QString &)> &allowed){
        for(auto it=addActions_.cbegin();it!=addActions_.cend();++it)it.value()->setEnabled(allowed(it.key()));
    }
    void updateQuickActions(const std::function<QPair<bool,bool>(const QString &)> &state){
        for(auto it=actions_.cbegin();it!=actions_.cend();++it){
            const auto [stop,enabled]=state(it.key());auto *b=it.value();b->setEnabled(enabled);
            if(b->property("dailyQuickStop").isValid()&&b->property("dailyQuickStop").toBool()==stop)continue;
            b->setProperty("dailyQuickStop",stop);b->setText(stop?"停止":"开始");
            b->setAccessibleName(b->text()+"任务："+pageNames.value(taskIds.indexOf(it.key())));
            b->setToolTip(b->accessibleName());
            classic::setFluentIcon(b,stop?"Pause":"Play",true);
            b->style()->unpolish(b);b->style()->polish(b);
        }
    }
    void initCatalog(const QJsonArray &catalog,const QJsonArray &saved){
        if(initialized_||catalog.isEmpty())return;
        QStringList next;
        auto add=[&](const QString &id){if(entries_.contains(id)&&!next.contains(id))next<<id;};
        for(const auto &v:saved)add(v.toString());
        for(const auto &v:catalog){
            const auto item=v.toObject();const auto id=item["id"].toString();
            auto *card=entries_.value(id);if(!card)continue;
            add(id);
            const auto name=item["name"].toString();
            const auto desc=item["description"].toString();descriptions_[id]=desc;
            card->setText(name.isEmpty()?pageNames.value(taskIds.indexOf(id)):name,desc);
        }
        for(const auto &id:taskIds)add(id);
        place(next);initialized_=true;filter(filter_);
    }
};

QJsonArray safeLabels(const QJsonValue &raw) {
    if(!raw.isArray()||raw.toArray().size()>200)fail("每个 F2 目录须为最多 200 个名称的数组。");
    QJsonArray labels;
    for(auto v:raw.toArray()){
        auto str=v.toString().trimmed();
        if(!v.isString()||str.size()>50||str.contains(QRegularExpression("[\\x00-\\x1f]")))fail("名称必须是 50 字以内的单行纯文本。");
        labels.append(str);
    }
    return labels;
}
} // namespace

void Window::showDaily(const QString &id) {
    if(!taskIds.contains(id))return;
    if(setDailyTarget_)setDailyTarget_(id);
    navigate("daily");
}

void Window::importF2Guide() {
    const auto file=QFileDialog::getOpenFileName(this,"加载本地 F2 资源库 · 只更新显示名称",{},"JSON (*.json)");
    if(file.isEmpty())return;
    try{
        if(QFileInfo(file).size()>262144)fail("资源库不得超过 256 KiB");
        const auto doc=readJson(file);
        if(doc["schema"].toInt()!=1)fail("资源库版本不支持。需要 schema=1 及 boss / tacet / forgery 名称数组。");
        auto guide=uiPreferences_["f2_guide"].toObject();int total=0;
        for(auto key:QStringList{"boss","tacet","forgery"})if(doc.contains(key)){
            auto rows=safeLabels(doc[key]);total+=rows.size();guide[key]=rows;
        }
        if(!total)fail("没有可用的行名称。");
        if(QMessageBox::question(this,"更新 F2 资源库",QString("用文件中的 %1 个名称替换对应分类的本地标签？任务的 F2 数字行号与首领行为不会改变。").arg(total))!=QMessageBox::Yes)return;
        auto prefs=uiPreferences_;prefs["f2_guide"]=guide;writeJson(data_+"/native-ui.json",prefs);uiPreferences_=prefs;
        if(refreshDaily_)refreshDaily_();
        log(QString("已更新本地 F2 资源库 · %1 个名称").arg(total));
    }catch(const std::exception &e){QMessageBox::warning(this,"F2 资源库未更新",errorText(e));}
}

void Window::readF2Order(const QString &category) {
    if(!QStringList{"boss","tacet","forgery"}.contains(category))return;
    auto frame=backend_.latestFrame();
    if(!frame||!devicesRunning_||backend_.snapshot()["dry_run"].toBool()){
        QMessageBox::information(this,"暂时没有采集画面","请先连接预览，在游戏中打开对应的 F2 列表并滚动到第一行。这里只读取当前帧，不会操作游戏。");
        return;
    }
    if(automation_||pendingStart_||busy_){QMessageBox::information(this,"请先暂停","暂停运行中的任务后，再识别当前 F2 页面。");return;}
    QDialog dialog(this);dialog.setObjectName("guideOrderReview");
    auto layout=classic::dialogLayout(dialog,"同步可见 F2 顺位","仅扫描当前画面。核对并修正候选文字，每行一个名称，从列表第一项开始。保存只调整本地标签，不改运行参数。",{730,580});
    auto note=label("正在本地识别当前帧…","caption",true);layout->addWidget(note);
    auto text=new QPlainTextEdit;layout->addWidget(text,1);text->setEnabled(false);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);layout->addWidget(buttons);
    auto confirm=buttons->button(QDialogButtonBox::Save);confirm->setEnabled(false);confirm->setText("核对并保存");
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    auto watcher=new QFutureWatcher<QStringList>(&dialog);auto config=config_;const auto root=root_;
    connect(watcher,&QFutureWatcher<QStringList>::finished,&dialog,[=]{
        auto result=watcher->result();auto message=result.isEmpty()?QString("没有识别到候选名称，请核对画面。"):result.takeFirst();
        note->setText(message);text->setEnabled(true);text->setPlainText(result.join('\n'));
    });
    connect(text,&QPlainTextEdit::textChanged,&dialog,[=]{confirm->setEnabled(!text->toPlainText().trimmed().isEmpty());});
    watcher->setFuture(QtConcurrent::run([frame,config,root]() -> QStringList {
        try {
            auto image=runtime::inferenceImage(*frame,config);
            auto path=root+"/assets/ocr/ppocrv6-small";
            if(!QFile::exists(path+"/det/det.onnx"))path=root+"/assets/ocr/ppocrv5";
            if(!QFile::exists(path+"/det/det.onnx"))path=root+"/.venv/Lib/site-packages/onnxocr/models/ppocrv5";
            runtime::Ocr ocr(path,2);
            auto lines=ocr.read(image,QRect(0,0,image.cols*85/100,image.rows),.65);
            std::stable_sort(lines.begin(),lines.end(),[](auto &a,auto &b){return a.box.y()<b.box.y();});
            QStringList result{"识别结果可能包含标题或说明，请删除无关行后再保存。"};
            for(const auto &line:lines) {
                const auto name=line.text.simplified();
                if(name.size()>=2 && name.size()<=30 && name.contains(QRegularExpression("[\\x{4e00}-\\x{9fff}A-Za-z]")))result.append(name);
            }
            return result;
        }catch(const std::exception &e){return {"识别失败，可手工录入："+errorText(e)};}
        catch(...){return {"本地识别失败，可手工录入。"};}
    }));
    if(dialog.exec()!=QDialog::Accepted)return;
    try {
        const auto rows=safeLabels(QJsonArray::fromStringList(text->toPlainText().trimmed().split('\n')));
        auto prefs=uiPreferences_;auto guide=prefs["f2_guide"].toObject();guide[category]=rows;prefs["f2_guide"]=guide;
        writeJson(data_+"/native-ui.json",prefs);uiPreferences_=prefs; if(refreshDaily_)refreshDaily_();
    }catch(const std::exception &e){QMessageBox::warning(this,"目录未保存",errorText(e));}
}

void Window::applyDailySettings(QString id,QList<QPair<QString,QJsonValue>> changes,int index) {
    if(index==0) {
        if(dailySaving_ || changes.isEmpty())return;
        dailySaving_=true;++pendingFieldWrites_;if(refreshDaily_)refreshDaily_();
    }
    if(index>=changes.size()) {
        dailySaving_=false;--pendingFieldWrites_;
        if(refreshDaily_)refreshDaily_();return;
    }
    auto change=changes[index];
    send({{"op","task_config"},{"task",id},{"key",change.first},{"value",change.second}},
        [=,this](auto catalog){setCatalog(catalog);applyDailySettings(id,changes,index+1);},
        [=,this](const QString &error){
            dailySaving_=false;--pendingFieldWrites_;if(refreshDaily_)refreshDaily_();
            log("副本参数未保存："+error);
            QMessageBox::warning(this,"参数未全部保存",index==0?error:QString("前 %1 个参数已保存，其余未生效。请核对当前配置。\n%2").arg(index).arg(error));
        });
}

QWidget *Window::dailyPage(){
    auto page=new QWidget;auto root=box(page,14,8);root->setContentsMargins(16,0,16,4);
    auto *banner=guideHeader("日常任务",QString("%1 项任务 · 可在任务下展开设置").arg(taskIds.size()),"daily");
    root->addWidget(banner);
    auto search=new QLineEdit;search->setObjectName("dailyClassicSearch");
    search->setPlaceholderText("搜索任务名称或说明");search->setClearButtonEnabled(true);search->setMaximumWidth(252);
    search->setMinimumWidth(145);
    if(auto *holder=banner->findChild<QWidget*>("dungeonHeaderTools"))holder->layout()->addWidget(search);
    auto routes=new DailyRoutes;
    auto routeArea=aurora::scroll(routes);routeArea->setObjectName("dailyTaskList");
    routeArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);root->addWidget(routeArea,1);
    auto sections=new QButtonGroup(page);sections->setExclusive(true);routes->setup(routeArea,sections);
    connect(search,&QLineEdit::textChanged,routes,[routes](const QString &text){routes->filter(text);});
    auto center=new QWidget(page);center->setObjectName("dailyInlineEditor");center->hide();
    auto middle=box(center,8,7);
    auto bar=row();auto heading=label("","detailTitle");heading->setProperty("dailyModeTitle",true);
    bar->addWidget(heading);
    auto guides=new GuidePresets;bar->addWidget(guides);middle->addLayout(bar);
    auto rule=new QFrame;rule->setObjectName("hairline");rule->setFixedHeight(1);middle->addWidget(rule);
    auto pane=new QWidget;pane->setObjectName("dailyEditor");middle->addWidget(pane);
    auto *fields=box(pane,0,0);
    auto guide=new QWidget;auto guideBox=box(guide,0,5);guideBox->setContentsMargins(0,0,9,0);
    auto beforeTarget=new QWidget;beforeTarget->setObjectName("dailyFieldsBeforeTarget");
    beforeTarget->setProperty("compactFields",true);guideBox->addWidget(beforeTarget);
    auto numberRow=new QWidget;numberRow->setObjectName("f2TargetRowHost");
    auto numberLine=row();numberLine->setContentsMargins(10,5,10,5);numberRow->setLayout(numberLine);
    // Keep the displayed label short at every width. The full task-specific
    // prompt belongs in the accessible name/tool tip, not a clipped paint fallback.
    auto prompt=label("F2 行号","dailyFieldLabel");prompt->setObjectName("f2OrdinalLabel");
    prompt->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);
    numberLine->addWidget(prompt);auto target=new QSpinBox;prompt->setBuddy(target);
    target->setObjectName("f2TargetRow");target->setRange(1,1000000);target->setKeyboardTracking(false);
    target->setAccessibleName("目标在 F2 索拉指南中的行号");
    target->setAlignment(Qt::AlignCenter);target->setMinimumWidth(67);target->setMaximumWidth(92);
    auto slider=new QSlider(Qt::Horizontal);slider->setRange(1,30);slider->setPageStep(5);
    slider->setObjectName("f2TargetSlider");slider->setAccessibleName("F2 行号 · 滑动范围 1 至 30");
    slider->setMinimumWidth(90);
    numberLine->addWidget(label("1","caption"));numberLine->addWidget(slider,1);
    numberLine->addWidget(label("30","caption"));numberLine->addWidget(target);
    connect(slider,&QSlider::valueChanged,target,&QSpinBox::setValue);
    connect(target,&QSpinBox::valueChanged,slider,[slider](int n){QSignalBlocker block(slider);slider->setValue(n);});
    numberLine->setSpacing(6);guideBox->addWidget(numberRow);

    auto quick=new QWidget;quick->setProperty("compactFields",true);new QVBoxLayout(quick);
    quick->setObjectName("dailyQuickFields");
    auto budget=label("","caption",true);budget->setObjectName("dailyBudget");
    guideBox->addWidget(quick);guideBox->addWidget(budget);
    guideBox->addStretch(1);
    auto guideArea=guide;guideArea->setObjectName("guideArea");fields->addWidget(guideArea);
    auto plan=new DailyStrategy;QWidget *ordinary=plan;
    fields->addWidget(ordinary);bar->addWidget(plan->toolbar);bar->addStretch();
    auto restored=new QWidget;auto restoredLayout=box(restored,0,8);
    auto restoredDescription=label("","caption",true);
    restoredDescription->setTextFormat(Qt::PlainText);restoredLayout->addWidget(restoredDescription);
    auto restoredFields=new QWidget;restoredFields->setObjectName("restoredDailyFields");
    restoredFields->setProperty("compactFields",true);restoredLayout->addWidget(restoredFields);
    auto noRestoredOptions=label("此任务无需额外配置。请按上方说明进入游戏页面后再启动。","caption",true);
    restoredLayout->addWidget(noRestoredOptions);restoredLayout->addStretch();
    auto restoredArea=restored;restoredArea->setObjectName("restoredDailyEditor");
    fields->addWidget(restoredArea);
    auto merge=new QWidget;auto mergeLayout=box(merge,0,5);
    auto explanation=label("仅融合游戏内已弃置的声骸  ·  100 件 / 批  ·  每 5 件合成 1 件","caption",true);mergeLayout->addWidget(explanation);
    auto mergeTitle=label("声骸背包状态与批量估算  ·  5 合 1","cardTitle");
    auto input=row();auto discarded=new QSpinBox;discarded->setObjectName("discardedCount");discarded->setRange(0,100000);discarded->setSuffix(" 件");
    auto note=label("手动输入，不读取背包");input->addWidget(label("已弃置数量","cardTitle"));input->addWidget(discarded,1);input->addWidget(note);
    auto batch=row(9);auto batchMeter=new QProgressBar;batchMeter->setRange(0,100);
    batchMeter->setFixedHeight(8);batchMeter->setTextVisible(false);
    batchMeter->setStyleSheet("QProgressBar {border:none; border-radius:4px; background:palette(midlight);} QProgressBar::chunk {border-radius:4px; background:palette(highlight);}");
    auto batchRemainder=label("","accentText");
    batch->addWidget(label("下一批进度","caption"));batch->addWidget(batchMeter,1);batch->addWidget(batchRemainder);

    auto estimate=row(10);
    QList<QLabel*> values;
    for(auto name:QStringList{"可提交整批","预计五合一组数","保留余量"}){auto tile=panel();auto metrics=box(tile,11,4);metrics->addWidget(label(name));auto num=label("0","statNumber");metrics->addWidget(num);values<<num;estimate->addWidget(tile,1);}

    values[1]->setProperty("estimateTone","gold");
    values[2]->setProperty("estimateTone","mint");
    auto updateEstimate=[=](int n){
        batchMeter->setValue(n%100);batchRemainder->setText(QString("%1 / 100").arg(n%100));
        values[0]->setText(QString::number(n/100)+" 批");values[1]->setText(QString::number(n/100*20)+" 组");values[2]->setText(QString::number(n%100)+" 件");};
    updateEstimate(0);connect(discarded,&QSpinBox::valueChanged,page,updateEstimate);
    mergeLayout->addWidget(label("自动合成前检查  /  主属性本地预筛","cardTitle"));
    auto checks=row();auto hp=new QCheckBox("生命类候选");auto def=new QCheckBox("防御类候选");
    hp->setChecked(true);def->setChecked(true);checks->addWidget(hp);checks->addWidget(def);
    checks->addSpacing(11);
    checks->addWidget(label("固定保护","caption"));
    for(const auto key:QStringList{"暴击","暴伤","属性伤害","锁定 / 装备"})checks->addWidget(label(key,"fixedProtection"));
    checks->addStretch();mergeLayout->addLayout(checks);
    auto checkReview=new QPlainTextEdit;checkReview->setObjectName("echoReviewInput");
    checkReview->setPlaceholderText("粘贴待筛属性，每件一行。例如：防御力、生命值、暴击伤害。未识别或含保护属性的条目默认保留。");
    checkReview->setMinimumHeight(58);checkReview->setMaximumHeight(91);mergeLayout->addWidget(checkReview,1);
    auto reviewLine=row();auto result=label("尚未导入候选属性");result->setObjectName("echoReviewResult");reviewLine->addWidget(result,1);
    auto protectedHint=label("仅供人工核对，不会在游戏中标记、解锁或弃置物品。执行前请在游戏内确认保护项均未弃置。","caption",true);
    auto reviewPanel=new QWidget;auto reviewBox=box(reviewPanel,0,6);
    auto reviewTitle=row(6);reviewTitle->addWidget(label("逐件复核","cardTitle"));reviewTitle->addStretch();
    auto reviewFilter=new classic::ComboBox;reviewFilter->addItems({"全部","保护 / 复核","候选"});
    reviewFilter->setObjectName("echoReviewFilter");reviewTitle->addWidget(reviewFilter);reviewBox->addLayout(reviewTitle);
    auto reviewList=new QTreeWidget;reviewList->setObjectName("echoReviewList");
    reviewList->setColumnCount(3);reviewList->setHeaderLabels({"行","主属性","判断"});
    reviewList->setRootIsDecorated(false);reviewList->setUniformRowHeights(true);reviewList->setIndentation(0);
    reviewList->setMinimumHeight(220);reviewList->setMaximumHeight(248);
    reviewList->setStyleSheet(
        "QTreeWidget#echoReviewList {background:transparent;border:0;outline:0;}"
        "QTreeWidget#echoReviewList::item {height:29px;border-bottom:1px solid palette(midlight);color:palette(text);}"
        "QTreeWidget#echoReviewList::item:hover {background:palette(midlight);}"
        "QTreeWidget#echoReviewList::item:selected {background:palette(highlight);color:palette(highlighted-text);}");
    reviewList->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    reviewList->header()->setStretchLastSection(false);
    reviewList->header()->setSectionResizeMode(1,QHeaderView::Stretch);
    reviewList->setColumnWidth(0,44);reviewList->setColumnWidth(2,72);
    reviewBox->addWidget(reviewList,1);
    auto reviewDetail=label("粘贴主属性后，在这里选择一项回到原文。","caption",true);
    reviewBox->addWidget(reviewDetail);
    connect(reviewList,&QTreeWidget::itemClicked,page,[=](QTreeWidgetItem *entry,int){
        auto block=checkReview->document()->findBlockByNumber(entry->data(0,Qt::UserRole).toInt());
        if(!block.isValid())return;
        QTextCursor line(block);line.select(QTextCursor::LineUnderCursor);
        checkReview->setTextCursor(line);checkReview->ensureCursorVisible();checkReview->setFocus();
    });
    auto compare=[=]{
        reviewList->setUpdatesEnabled(false);reviewList->clear();int matching=0;
        QStringList keep,candidates;
        auto lines=checkReview->toPlainText().split('\n',Qt::KeepEmptyParts);
        for(int j=0;j<lines.size();++j) {
            auto item=lines[j].trimmed();if(item.isEmpty())continue;
            static const QRegularExpression protectedStat("暴[击擊伤傷]|爆[击擊伤傷]|暴率|双暴|雙暴|属伤|屬傷|属性伤害|屬性傷害|气动|氣動|冷凝|导电|導電|热熔|熱熔|衍射|湮灭|湮滅|锁定|鎖定|已装备|已裝備|治疗|治療|充能|保留|[Cc]rit|[Dd][Mm][Gg]");
            const bool safe=item.contains(protectedStat);
            static const QRegularExpression attribute(R"(^\s*(?:主属性\s*[:：]?\s*)?(生命(?:值)?|防御(?:力)?)(?:加成|百分比)?(?:\s*[:：+]?\s*\d+(?:\.\d+)?[%％]?)?\s*$)");
            const auto match=attribute.match(item);
            const bool candidate=match.hasMatch()&&((hp->isChecked()&&match.captured(1).startsWith("生命"))||(def->isChecked()&&match.captured(1).startsWith("防御")));
            const bool protect=safe||!candidate;
            (protect?keep:candidates)<<QString::number(j+1);
            if((reviewFilter->currentIndex()==1&&!protect)||(reviewFilter->currentIndex()==2&&protect))continue;
            if(++matching>500)continue; // Bound the number of UI rows, not the decision count.
            auto entry=new QTreeWidgetItem(reviewList,{QString::number(j+1),item,
                safe?QString("保护"):protect?QString("复核"):QString("候选")});
            entry->setData(0,Qt::UserRole,j);
            entry->setTextAlignment(0,Qt::AlignCenter);
            entry->setTextAlignment(2,Qt::AlignCenter);
        }
        reviewList->setUpdatesEnabled(true);
        reviewDetail->setText(matching>500?"仅显示前 500 条，统计包含全部条目。":matching?"选择条目定位原文。未识别项默认保留。":"此分类暂无条目。粘贴待筛主属性后自动核对。");
        result->setText(QString("候选 %1 件  ·  保护 / 复核 %2 件").arg(candidates.size()).arg(keep.size()));
        result->setToolTip("候选行："+candidates.join("、")+"\n保留行："+keep.join("、"));
    };
    const auto savedReview=uiPreferences_["echo_review_switches"].toObject();
    if(savedReview["hp"].isBool())hp->setChecked(savedReview["hp"].toBool());
    if(savedReview["def"].isBool())def->setChecked(savedReview["def"].toBool());
    auto persistEcho=[=,this]{
        auto prefs=uiPreferences_;
        prefs["echo_review_switches"]=QJsonObject{{"hp",hp->isChecked()},{"def",def->isChecked()}};
        try{writeJson(data_+"/native-ui.json",prefs);uiPreferences_=prefs;}
        catch(const std::exception &e){log("预筛设置未保存："+errorText(e));}
    };
    connect(hp,&QCheckBox::toggled,page,persistEcho);connect(def,&QCheckBox::toggled,page,persistEcho);
    connect(reviewFilter,&QComboBox::currentIndexChanged,page,compare);
    connect(hp,&QCheckBox::toggled,page,compare);connect(def,&QCheckBox::toggled,page,compare);connect(checkReview,&QPlainTextEdit::textChanged,page,compare);
    reviewLine->addWidget(button("查看行号",page,[=]{QMessageBox::information(page,"本地预筛结果",result->toolTip().isEmpty()?result->text():result->toolTip());}));
    mergeLayout->addLayout(reviewLine);
    auto hr=new QFrame;hr->setObjectName("hairline");hr->setFixedHeight(1);mergeLayout->addWidget(hr);
    mergeLayout->addWidget(reviewPanel);mergeLayout->addWidget(mergeTitle);mergeLayout->addLayout(input);mergeLayout->addLayout(batch);mergeLayout->addLayout(estimate);mergeLayout->addWidget(protectedHint);
    auto mergeArea=merge;mergeArea->setObjectName("mergeArea");
    fields->addWidget(mergeArea);
    routes->mount(center);
    // Exactly two surfaces: routes and one ordered editor. The footer belongs
    // to the center; no third settings column, duplicate preview or axis tab.
    auto variantPanel=new QWidget;variantPanel->setObjectName("dailyStrategyCards");
    auto variantBox=row(14);variantPanel->setLayout(variantBox);variantBox->setContentsMargins(10,5,10,5);
    auto variantTitle=label("","dailyFieldLabel");variantBox->addWidget(variantTitle,1);
    auto variants=row(6);auto strategyModes=new QButtonGroup(variantPanel);
    for(int i=0;i<2;++i){
        auto choice=new QPushButton;choice->setCheckable(true);choice->setFixedHeight(34);
        choice->setObjectName(i?"dailyAlternate":"dailyPrimary");choice->setProperty("modeSelect",true);
        strategyModes->addButton(choice,i);variants->addWidget(choice,1);
    }
    variantBox->addLayout(variants,1);guideBox->insertWidget(0,variantPanel);
    connect(strategyModes,&QButtonGroup::idClicked,page,[=,this](int n){
        auto type=sections->checkedId();if(type<1||type>3||dailySaving_)return;
        const auto key=variantPanel->property("fieldKey").toString();
        const auto wanted=strategyModes->button(n)->property("choiceValue").toString();
        if(key.isEmpty()||wanted.isEmpty())return;
        auto id=taskIds[type];if(value(taskById(id),key)==wanted)return;
        applyDailySettings(id,{{key,wanted}});
    });
    auto footer=row(8);middle->addLayout(footer);
    auto state=label("","caption",true);state->setObjectName("dailySaveStatus");
    state->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);footer->addWidget(state,1);
    auto returnQueue=new QPushButton("返回队列");returnQueue->setObjectName("dailyReturnQueue");
    returnQueue->setProperty("chip",true);classic::setFluentIcon(returnQueue,"BookShelf");
    returnQueue->hide();footer->addWidget(returnQueue);
    auto activeTargetKey=[](int type,const QJsonObject &task) -> QString {
        if(type==1)return targetKeys[1];
        if(type==3)return targetKeys[3];
        if(type==2){
            if(value(task,"Farm Mode","Single Boss").toString()!="Single Boss")return {};
            const auto dest=value(task,"Teleport to Boss","No").toString();
            if(dest=="Weekly Challenge")return QStringLiteral("Which Weekly Boss to Teleport");
            if(dest=="Boss Challenge")return QStringLiteral("Which Boss Challenge to Teleport");
            if(dest=="Special Nightmare")return QStringLiteral("Which Special Nightmare to Teleport");
            return {};
        }
        return {};
    };
    auto activeTargetLabel=[](int type,const QJsonObject &task) -> QString {
        if(type==1||type==3)return targets[type];
        if(type==2){
            const auto dest=value(task,"Teleport to Boss","No").toString();
            if(dest=="Weekly Challenge")return QStringLiteral("战歌重奏");
            if(dest=="Boss Challenge")return QStringLiteral("讨伐强敌");
            if(dest=="Special Nightmare")return QStringLiteral("特异梦魇");
            return QStringLiteral("Boss");
        }
        return {};
    };
    routes->persist=[=,this](const QStringList &ids){
        auto prefs=uiPreferences_;prefs["daily_route_order"]=QJsonArray::fromStringList(ids);
        try{writeJson(data_+"/native-ui.json",prefs);uiPreferences_=prefs;return true;}
        catch(const std::exception &e){state->setText("排序未保存："+errorText(e));return false;}
    };
    auto activeScheme=[this](const QString &id){
        return uiPreferences_["daily_active_presets"].toObject().value(id).toString("默认方案");
    };
    auto chooseScheme=[this,state,activeScheme](const QString &id,const QString &name,const QJsonObject &before){
        auto prefs=uiPreferences_;
        auto active=prefs["daily_active_presets"].toObject();
        const auto previous=activeScheme(id);
        if(!before.isEmpty()&&previous!=name){
            auto schemes=prefs["dungeon_presets"].toObject();
            auto rows=id=="DailyTask2"?prefs["daily_task_presets"].toArray():schemes.value(id).toArray();
            int old=-1;
            for(int i=0;i<rows.size();++i)if(rows[i].toObject()["name"].toString()==previous){old=i;break;}
            QJsonObject entry{{"name",previous},{"values",before}};
            if(old<0)rows.append(entry);else rows[old]=entry;
            if(id=="DailyTask2")prefs["daily_task_presets"]=rows;
            else{schemes[id]=rows;prefs["dungeon_presets"]=schemes;}
        }
        active[id]=name;prefs["daily_active_presets"]=active;
        try{writeJson(data_+"/native-ui.json",prefs);uiPreferences_=prefs;return true;}
        catch(const std::exception &e){state->setText("方案未保存："+errorText(e));return false;}
    };
    guides->active=activeScheme;
    guides->choose=chooseScheme;
    plan->presetChosen=[=](const QString &name,const QJsonObject &value){chooseScheme("DailyTask2",name,value);};
    guides->load=[this](const QString &id){
        return uiPreferences_["dungeon_presets"].toObject().value(id).toArray();
    };
    guides->report=[state](const QString &message){state->setText(message);};
    guides->save=[=,this](const QString &id,const QJsonArray &items){
        auto prefs=uiPreferences_;auto allPlans=prefs["dungeon_presets"].toObject();
        allPlans[id]=items;prefs["dungeon_presets"]=allPlans;
        try{writeJson(data_+"/native-ui.json",prefs);uiPreferences_=prefs;return true;}
        catch(const std::exception &e){state->setText("方案未写入："+errorText(e));return false;}
    };
    guides->capture=[=,this]() -> QJsonObject {
        const int type=sections->checkedId();
        if(type==4)return {{"hp",hp->isChecked()},{"def",def->isChecked()}};
        if(type<1||type>=taskIds.size()||dailySaving_)return {};
        const auto task=taskById(taskIds[type]);
        const auto rowKey=activeTargetKey(type,task);
        if(type<=3&&!rowKey.isEmpty()&&(!target->hasAcceptableInput()||target->cleanText().toInt()!=value(task,rowKey,1).toInt(1)))return {};
        return GuidePresets::captureFields(task);
    };
    guides->restore=[=,this](const QString &id,const QJsonObject &values){
        if(dailySaving_||id!=taskIds.value(sections->checkedId()))return;
        if(id=="MergeEchoTask"){
            if(!values.value("hp").isBool()||!values.value("def").isBool()){state->setText("本地预筛方案格式不兼容。");return;}
            hp->setChecked(values.value("hp").toBool());def->setChecked(values.value("def").toBool());
            state->setText("已载入预筛条件 · 未操作游戏物品");return;
        }
        QList<QPair<QString,QJsonValue>> changes;
        if(!GuidePresets::prepare(taskById(id),values,changes)){
            state->setText("方案与当前任务目录不兼容，未更改配置。");return;
        }
        if(changes.isEmpty()){refreshDaily_();state->setText("已与该方案一致。");return;}
        applyDailySettings(id,changes);
    };
    auto *dailyAuto=new QTimer(page);
    dailyAuto->setSingleShot(true);dailyAuto->setInterval(180);dailyAuto->setProperty("fieldAutoSave",true);
    auto *f2Auto=new QTimer(page);
    f2Auto->setSingleShot(true);f2Auto->setInterval(180);f2Auto->setProperty("fieldAutoSave",true);
    const auto pendingRows=std::make_shared<QMap<QPair<QString,QString>,int>>();
    const auto stoppingTask=std::make_shared<QString>();
    plan->edited=[=]{dailyAuto->start();};
    plan->changed=[=,this]{
        const bool here=sections->checkedId()==0;
        const bool available=here&&engineReady_&&taskById("DailyTask2")["native_supported"].toBool(true)&&!dailySaving_;
        if(!here)return;
        const bool returning=property("queueEditingTask").toString()=="DailyTask2";
        returnQueue->setVisible(returning);returnQueue->setEnabled(returning&&!dailySaving_&&!pendingFieldWrites_);
        state->setText((!available||plan->dirty())?"正在保存配置…":"配置自动保存");
        plan->setProperty("unsaved",plan->dirty());
        if(refreshDailyRun_)refreshDailyRun_();
    };
    connect(dailyAuto,&QTimer::timeout,page,[=,this]{
        if(!plan->dirty()||!engineReady_)return;
        if(dailySaving_){dailyAuto->start();return;}
        applyDailySettings("DailyTask2",plan->changes());
        plan->readTask(taskById("DailyTask2"));
    });
    auto savePlans=[=,this](const QJsonArray &items,const QString &selected){
        auto prefs=uiPreferences_;prefs["daily_task_presets"]=items;
        try{
            writeJson(data_+"/native-ui.json",prefs);uiPreferences_=prefs;
            plan->readPresets(items,selected);return true;
        }catch(const std::exception &e){state->setText("方案保存失败："+errorText(e));return false;}
    };
    connect(plan->savePreset,&QPushButton::clicked,page,[=,this]{
        bool ok=false;
        const auto name=QInputDialog::getText(page,"另存每日方案","本机方案名称",QLineEdit::Normal,{},&ok).trimmed();
        if(!ok||name.isEmpty())return;
        if(name=="当前配置"||name=="默认方案"||name.size()>40){state->setText("请使用 40 字以内的其他名称。");return;}
        auto items=uiPreferences_["daily_task_presets"].toArray();
        int ix=-1;
        for(int i=0;i<items.size();++i)if(items[i].toObject()["name"].toString().compare(name,Qt::CaseInsensitive)==0){ix=i;break;}
        if(ix>=0&&QMessageBox::question(page,"覆盖每日方案","要替换同名的本机方案吗？",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        auto data=QJsonObject{{"name",name},{"values",plan->snapshot()}};
        if(ix>=0)items[ix]=data;else items.append(data);
        if(savePlans(items,name)&&chooseScheme("DailyTask2",name,plan->snapshot()))state->setText(plan->dirty()?"方案已另存 · 正在同步当前配置":"方案已另存至本机");
    });
    connect(plan->removePreset,&QPushButton::clicked,page,[=,this]{
        if(plan->presets->currentIndex()<=0)return;
        const auto name=plan->presets->currentText();
        if(QMessageBox::question(page,"删除每日方案","删除本机方案「"+name+"」？不影响已应用的配置。",
                                 QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        QJsonArray items;for(const auto &v:uiPreferences_["daily_task_presets"].toArray())
            if(v.toObject()["name"].toString()!=name)items.append(v);
        if(savePlans(items,"默认方案"))chooseScheme("DailyTask2","默认方案",{});
    });
    connect(plan->accounts,&QPushButton::clicked,page,[=,this]{
        showDaily("MultiAccountDailyTask");
    });
    auto guardRow=[=,this] {
        const int type=sections->checkedId();
        if(type<1||type>3||dailySaving_)return;
        const auto task=taskById(taskIds[type]);
        const auto rowKey=activeTargetKey(type,task);
        const bool dirty=!rowKey.isEmpty()&&(!target->hasAcceptableInput()||target->cleanText().toInt()!=value(task,rowKey,1).toInt(1));
        state->setText(dirty?"正在保存行号…":"配置自动保存");
        if(refreshDailyRun_)refreshDailyRun_();
    };
    connect(target,&QSpinBox::valueChanged,page,[=,this](int n){
        const int type=sections->checkedId();
        if(type<1||type>3)return;
        const auto id=taskIds[type];
        const auto rowKey=activeTargetKey(type,taskById(id));
        if(rowKey.isEmpty())return;
        (*pendingRows)[{id,rowKey}]=n;f2Auto->start();guardRow();
    });
    if(auto editor=target->findChild<QLineEdit*>())connect(editor,&QLineEdit::textEdited,page,[=,this](const QString &text){
        const int type=sections->checkedId();
        if(type<1||type>3)return;
        const auto id=taskIds[type];
        const auto rowKey=activeTargetKey(type,taskById(id));
        if(rowKey.isEmpty())return;
        bool ok=false;
        const int n=text.trimmed().toInt(&ok);
        if(ok&&n>=target->minimum()&&n<=target->maximum()){
            { QSignalBlocker block(slider);slider->setValue(n); }
            (*pendingRows)[{id,rowKey}]=n;f2Auto->start();
        }
        guardRow();
    });
    connect(f2Auto,&QTimer::timeout,page,[=,this]{
        if(pendingRows->isEmpty()||!engineReady_)return;
        if(dailySaving_){f2Auto->start();return;}
        auto first=pendingRows->begin();
        const auto id=first.key().first,rowKey=first.key().second;
        const int n=first.value();
        pendingRows->erase(first);
        const auto task=taskById(id);
        if(value(task,rowKey,1).toInt(1)!=n)
            applyDailySettings(id,{{rowKey,n}});
        else if(refreshDaily_)refreshDaily_();
        if(!pendingRows->isEmpty())f2Auto->start();
    });
    auto hasPending=[=](int type){
        if(type==0)return plan->dirty();
        const auto id=taskIds.value(type);
        for(auto it=pendingRows->cbegin();it!=pendingRows->cend();++it)
            if(it.key().first==id)return true;
        if(type==sections->checkedId()&&type>=1&&type<=3){
            const auto task=taskById(id);
            const auto rowKey=activeTargetKey(type,task);
            if(!rowKey.isEmpty()&&(!target->hasAcceptableInput()||target->cleanText().toInt()!=value(task,rowKey,1).toInt(1)))
                return true;
        }
        return false;
    };
    auto verifyId=[=](const QString &id){
        const int type=taskIds.indexOf(id);
        if(type<0||hasPending(type)){state->setText("正在自动保存配置，请稍候。");return false;}
        const auto warning=daily_routes::warning(id);
        return warning.isEmpty()||QMessageBox::question(page,"确认任务配置",warning,QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Yes;
    };
    connect(returnQueue,&QPushButton::clicked,page,[=,this]{
        if(!pendingFieldWrites_&&!dailySaving_)navigate("queue");
        else state->setText("正在同步配置，稍后即可返回。");
    });
    auto runningHere=[=,this](const QString &id){
        return !id.isEmpty()&&((pendingStart_&&pendingStart_->task==id)||engineLaunchTask_==id||
               (automation_&&currentTask_==id));
    };
    refreshDailyRun_=[=,this]{
        const bool queueBusy=taskQueue_.running()||!taskQueue_.activeId().isEmpty()||taskQueue_.waitingForIdle();
        if(!stoppingTask->isEmpty()&&!runningHere(*stoppingTask))stoppingTask->clear();
        routes->updateQuickQueue([&](const QString &candidate){
            const auto entry=taskById(candidate);
            return engineReady_&&!dailySaving_&&!hasPending(taskIds.indexOf(candidate))&&!entry.isEmpty()&&
                entry["native_supported"].toBool(true)&&(!queueBusy||!daily_routes::requiresConfirmation(candidate));
        });
        routes->updateQuickActions([&](const QString &candidate){
            const auto candidateTask=taskById(candidate);
            const bool owns=runningHere(candidate);
            const bool preparing=pendingStart_&&pendingStart_->task==candidate;
            const bool stop=owns||preparing;
            const bool enabled=!queueBusy&&!stopRequested_&&!stoppingDevices_&&
                (stop?*stoppingTask!=candidate:
                 engineReady_&&!dailySaving_&&!hasPending(taskIds.indexOf(candidate))&&!pendingStart_&&!busy_&&!candidateTask.isEmpty()&&candidateTask["native_supported"].toBool(true));
            return qMakePair(stop,enabled);
        });
    };
    routes->quickTask=[=,this](QString id){
        const int index=taskIds.indexOf(id);
        if(index<0)return;
        if(runningHere(id)){
            *stoppingTask=id;
            stopTask();refreshDailyRun_();
            QTimer::singleShot(3000,page,[=,this]{
                if(*stoppingTask==id){stoppingTask->clear();refreshDailyRun_();}
            });
        }else if(verifyId(id)){
            startTask(id);refreshDailyRun_();
        }
    };
    routes->quickQueue=[=,this](QString id){
        if(!verifyId(id))return false;
        if(enqueueTask(id))return true;
        log("未加入队列：请等待配置保存，或检查任务是否可用。");return false;
    };
    // A modal account editor can produce multiple snapshots while the engine
    // saves an earlier one. Keep the last complete array, never a delta.
    auto accountDraft=std::make_shared<QJsonValue>(QJsonValue::Undefined);
    auto accountSave=new QTimer(page);accountSave->setInterval(25);
    auto flushAccount=[=,this]{
        if(accountDraft->isUndefined()){accountSave->stop();return;}
        if(dailySaving_)return;
        auto next=*accountDraft;*accountDraft=QJsonValue::Undefined;accountSave->stop();
        applyDailySettings("MultiAccountDailyTask",{{"Account Profiles",next}});
    };
    connect(accountSave,&QTimer::timeout,page,flushAccount);
    refreshDaily_=[=,this] {
        const int type=sections->checkedId();if(type<0||type>=taskIds.size())return;
        const auto id=taskIds[type];const auto task=taskById(id);
        const bool returning=property("queueEditingTask").toString()==id;
        returnQueue->setVisible(returning);
        returnQueue->setEnabled(returning&&!dailySaving_&&!pendingFieldWrites_);
        const bool available=engineReady_&&!task.isEmpty()&&task["native_supported"].toBool(true)&&!dailySaving_;
        refreshDailyRun_();
        routes->initCatalog(catalog_["tasks"].toArray(),uiPreferences_["daily_route_order"].toArray());
        pane->setEnabled(available);
        guides->setEnabled(available);guides->bind(id);guides->setVisible(type>=1);
        if(type>=1)guides->setEditableTask(type==4||!GuidePresets::captureFields(task).isEmpty());
        plan->toolbar->setEnabled(available);
        if(dailySaving_){state->setText("正在保存配置…");return;}
        const bool isDaily=type==0;
        if(!isDaily&&plan->dirty())plan->readTask(taskById("DailyTask2"));
        plan->toolbar->setVisible(isDaily);
        const bool echo=type==4,boss=type==2,f2=type>0&&type<4,extra=type>=5;
        if(auto sub=banner->findChild<QLabel*>("pageSub")){
            const QStringList subtitles{
                "每日任务 · 完成活跃度并领奖，再按计划刷取。",
                "日常刷取 · 无音区刷取（F2 数字顺位）· 奖励领取与体力计划",
                "日常刷取 · 4C 声骸讨伐（目标数字顺位）· F2 行号直输与本地目录",
                "日常刷取 · 凝素领域（突破材料 F2 数字顺位）· 奖励领取与体力计划",
                "后勤管理 · 声骸属性预筛与整批五合一"};
            sub->setText(subtitles.value(type,"日常与养成 · "+pageNames[type]));sub->setToolTip(sub->text());
        }
        const auto variantKey=boss?QString("Farm Mode"):QString("Reward Claim Mode");
        const auto supported=boss?QStringList{"Single Boss","Cycle All Dungeons"}:QStringList{"Prefer Double","Single"};
        const auto saved=value(task,variantKey).toString();
        bool useCards=false;
        if(f2&&supported.contains(saved))for(const auto &entry:task["fields"].toArray()){
            auto f=entry.toObject();
            if(f["key"]==variantKey&&f["visible"].toBool(true)&&f["options"].toArray().size()==2&&
               f["options"].toArray().contains(supported[0])&&f["options"].toArray().contains(supported[1])){
                useCards=true;break;
            }
        }
        variantPanel->setVisible(useCards);
        variantPanel->setProperty("fieldKey",useCards?variantKey:QString{});
        if(useCards){
            variantTitle->setText(boss?"刷取模式":"领取奖励");
            const auto labels=boss?QStringList{"指定副本","依次循环"}:
                                   QStringList{"优先双倍","仅单倍"};
            for(int i=0;i<2;++i){
                auto b=strategyModes->button(i);b->setText(labels[i]);b->setAccessibleName(QString(labels[i]).replace('\n',' '));
                b->setProperty("choiceValue",supported[i]);b->setChecked(supported[i]==saved);
            }
        }
        heading->setText(pageNames[type]);heading->setAccessibleName(pageNames[type]+" · 配置方案");
        heading->setToolTip("仅管理「"+pageNames[type]+"」的方案，同名方案互不影响。");

        auto *active=echo?mergeArea:f2?guideArea:extra?restoredArea:ordinary;
        for(auto *editor:{mergeArea,guideArea,restoredArea,ordinary})editor->setVisible(editor==active);

        if(isDaily){
            plan->readTask(task);plan->readPresets(uiPreferences_["daily_task_presets"].toArray(),activeScheme(id));
            auto multi=taskById("MultiAccountDailyTask");
            plan->accounts->setEnabled(!multi.isEmpty()&&multi["native_supported"].toBool(true));
            plan->accounts->setToolTip(plan->accounts->isEnabled()?"打开独立的多账号每日任务配置，不会自动启动。":"当前引擎不支持多账号每日任务。");
        }
        const auto rowKey=f2?activeTargetKey(type,task):QString{};
        if(f2){
            numberRow->setVisible(!rowKey.isEmpty());
            if(!rowKey.isEmpty()){
                const int n=pendingRows->value({id,rowKey},std::max(1,value(task,rowKey,1).toInt(1)));
                if(target->value()!=n||!target->hasAcceptableInput()||target->cleanText().toInt()!=n){
                    QSignalBlocker block(target);target->setValue(n);
                }
                { QSignalBlocker block(slider);slider->setValue(n); }
                const auto subject=activeTargetLabel(type,task);
                const auto context="F2 索拉指南 · 目标"+subject+"序号（从第 1 个开始）";
                prompt->setText(subject+" · F2 行号");prompt->setAccessibleName(context);prompt->setToolTip(context);
                target->setAccessibleName(context);target->setToolTip(context);
            }
            const auto loops=value(task,fieldGroups[type],0).toInt();
            budget->setVisible(!boss);
            if(!boss){
                const int per=type==1?60:40;
                budget->setText(loops>0?QString("每份 %1 体力  ·  %2 份约需 %3 体力，以实际领取为准").arg(per).arg(loops).arg(qint64(per)*loops)
                                        :QString("每份 %1 体力  ·  请先设置刷取次数").arg(per));
            }

        }
        if(extra){
            restoredDescription->setText(task["description"].toString());
            restoredDescription->setVisible(!restoredDescription->text().isEmpty());
        }
        QJsonArray firstFields,mainFields,extraFields;
        bool passedTarget=false;
        for(const auto &v:task["fields"].toArray()){
            const auto f=v.toObject();const auto key=f["key"].toString();
            if(isDaily||!f["visible"].toBool(true)||f["raidInternal"].toBool())continue;
            if(extra){extraFields.append(f);continue;}
            if(!f2)continue;
            if(!rowKey.isEmpty()&&key==rowKey){passedTarget=true;continue;}
            if(useCards&&key==variantKey)continue;
            (passedTarget?mainFields:firstFields).append(f);
        }
        auto save=[=,this](QString key,QJsonValue v){
            if(id=="MultiAccountDailyTask"&&key=="Account Profiles"){
                *accountDraft=v;
                accountSave->start();flushAccount();
                return;
            }
            if(dailySaving_||sections->checkedId()!=type)return;
            // An immediate engine reply can tear down a switch in toggled()
            // before the release/click event. Complete the button event first.
            if(v.isBool())QTimer::singleShot(0,page,[=,this]{if(!dailySaving_)applyDailySettings(id,{{key,v}});});
            else applyDailySettings(id,{{key,v}});
        };
        if(f2){
            buildFields(beforeTarget,firstFields,save);beforeTarget->setVisible(!firstFields.isEmpty());
            buildFields(quick,mainFields,save);quick->setVisible(!mainFields.isEmpty());
        }
        if(extra){
            noRestoredOptions->setVisible(available&&extraFields.isEmpty());
            buildFields(restoredFields,extraFields,save);
        }
        state->setText(!available?"引擎未就绪或任务不受支持。":echo?"属性预筛不替代游戏内锁定。":extra?"参数自动保存。":"配置自动保存");
        if(f2&&available)guardRow();
        if(isDaily&&available)plan->changed();
        fields->invalidate();center->updateGeometry();
    };
    routes->opened=[=,this]{refreshDaily_();};
    setDailyTarget_=[=](QString id){
        if(!search->text().isEmpty())search->clear();
        routes->seek(id);
    };
    return page;
}
} // namespace okww
