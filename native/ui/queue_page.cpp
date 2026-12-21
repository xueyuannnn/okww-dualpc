#include "aurora.hpp"
#include "light_tone.hpp"
#include "queue_plans.hpp"
#include "daily_task_routes.hpp"
#include <QMenu>
#include <memory>
#include "runtime/endgame_plan.hpp"
#include <QJsonDocument>
#include <QSaveFile>
#include <QRegularExpression>
#include <QPainter>
#include <cmath>

namespace okww {
namespace {
enum QueueRole { QueueName = Qt::UserRole+1, QueueKind, QueueState, QueueDetail, QueueProgress, QueueFraction, QueueAsset, QueueProtocol, QueueStatusCode };

#include "queue_canvas.hpp"

// Quick-add shortcuts are intentionally a subset of the editable task routes.
bool queueHasEditor(const QString &task) {
    return daily_routes::contains(task)||runtime::raid::supported(task);
}
bool queueNeedsReview(const QString &task,const runtime::TaskQueue &queue) {
    return daily_routes::requiresConfirmation(task) &&
        (queue.running()||queue.waitingForIdle()||!queue.activeId().isEmpty());
}
bool queueContainsPrivateAccounts(const runtime::TaskQueue &queue) {
    for(const auto &item:queue.items()){
        const auto accounts=item.config.value("Account Profiles");
        if(!accounts.isUndefined()&&(!accounts.isArray()||!accounts.toArray().isEmpty()))return true;
    }
    return false;
}
QString queueArt(const QString &task) {
    static const QStringList daily{"DailyTask2","TacetTask2","FarmEchoTask2","ForgeryTask2","MergeEchoTask"};
    const int index=daily.indexOf(task);
    if(index>=0)return QString(":/classic-ui/daily-%1.png").arg(index);
    if(runtime::raid::supported(task))
        return QString(":/classic-ui/stage-%1.png").arg(task=="TowerTask"?0:task=="WastesTask"?1:2);
    return {};
}
QString queueTaskLabel(const QString &task,const QString &title) {
    // Distinguish legacy actions sharing the same catalog captions as F2 tasks.
    static const QStringList classicIds{"DailyTask","FarmEchoTask","TacetTask","ForgeryTask","SimulationTask"};
    if(classicIds.contains(task)&&!title.endsWith("（旧版）"))return title+"（旧版）";
    const int index=daily_routes::ids.indexOf(task);
    if(index>=0)return daily_routes::names.value(index,title);
    return title;
}
QString queueItemTitle(const runtime::TaskQueue::Item &item) {
    if(item.task!="MatrixTask")return queueTaskLabel(item.task,item.title);
    return item.config.value(runtime::raid::matrixProtocolKey).toBool()?"矩阵 · 稳态协议":"矩阵 · 奇点扩张";
}
QString queueTitle(QString name) {
    static const QRegularExpression prefix(QStringLiteral("^[^\\p{L}\\p{N}]+"), QRegularExpression::UseUnicodePropertiesOption);
    return name.remove(prefix).trimmed();
}
QJsonObject queueTask(const QJsonObject &catalog, const QString &id) {
    for (const auto &value : catalog["tasks"].toArray()) {
        auto task=value.toObject(); if (task["id"].toString()==id) return task;
    }
    return {};
}
// Drafts live in the dungeon editors. Never silently substitute previously
// saved teams when the user is still editing this exact dungeon/protocol.
bool queueHasDraft(QWidget *owner,const QString &key,bool stable) {
    if(key=="DailyTask2"){
        const auto area=owner->findChild<QScrollArea *>("dailyStrategyArea");
        return area&&area->widget()&&area->widget()->property("unsaved").toBool();
    }
    if(!runtime::raid::supported(key))return false;
    const auto modes=owner->findChild<QListWidget *>("endgameModes");
    if(!modes)return false;
    if(key=="MatrixTask")
        return modes->property(stable?"matrixStableDrafts":"matrixExpandDrafts").toInt()>0;
    for(int n=0;n<modes->count();++n)
        if(modes->item(n)->data(Qt::UserRole)==key)return modes->item(n)->data(Qt::UserRole+2).toInt()>0;
    return false;
}
QJsonObject queueSnapshot(const QJsonObject &task) {
    if(runtime::raid::supported(task.value("id").toString()))return runtime::raid::values(task);
    QJsonObject result;
    for (const auto &value : task["fields"].toArray()) {
        const auto field=value.toObject(); const auto key=field["key"].toString();
        if(!key.isEmpty() && field.contains("value")) result[key]=field["value"];
    }
    if(task["id"].toString().startsWith("script:")) {
        result["__queue_repeat"]=task["repeat"].toInt(1);
        result["__queue_continuous"]=task["continuous"].toBool(false);
    }
    return result;
}
bool queueSnapshotCompatible(const QJsonObject &task, const QJsonObject &snapshot) {
    const auto current=queueSnapshot(task);
    if(runtime::raid::supported(task.value("id").toString())&&snapshot.value("Battle Start Mode")=="inherit")return false;
    if (current.keys()!=snapshot.keys()) return false;
    if(task["id"].toString().startsWith("script:") &&
       (!snapshot["__queue_repeat"].isDouble() || snapshot["__queue_repeat"].toInt()<1 ||
        !snapshot["__queue_continuous"].isBool())) return false;
    for (const auto &value:task["fields"].toArray()) {
        const auto f=value.toObject(); const auto key=f["key"].toString();
        if(key.isEmpty() || !f.contains("value")) continue;
        const auto saved=snapshot.value(key);
        if(saved.type()!=current.value(key).type()) return false;
        const auto kind=f["kind"].toString();
        if((kind=="number" || kind=="integer") && saved.isDouble()) {
            const double n=saved.toDouble();
            if(!std::isfinite(n) || (kind=="integer" && std::floor(n)!=n) ||
               (f["minimum"].isDouble() && n<f["minimum"].toDouble()) ||
               (f["maximum"].isDouble() && n>f["maximum"].toDouble())) return false;
        }
        if(kind=="select" && f["options"].isArray() && !f["options"].toArray().contains(saved)) return false;
    }
    return true;
}
// Both queue-start and dispatch validate the very same saved settings.
// A newer live profile must never provide missing raid data to an older plan.
QString queuedRaidIssue(const QJsonObject &catalog,const QString &id,const QJsonObject &saved) {
    if(!runtime::raid::supported(id))return {};
    const auto task=queueTask(catalog,id);
    if(task.isEmpty()||task["trigger"].toBool()||!task["native_supported"].toBool(true))
        return "该副本当前不可运行，请检查任务目录";
    const auto config=runtime::raid::upgradeSnapshot(id,saved);
    if(!queueSnapshotCompatible(task,config))
        return "保存的副本参数与当前版本不兼容，请打开副本配置后重新同步本项";
    return runtime::raid::preflight(id,runtime::raid::Directory(catalog["characters"].toArray()),config);
}
QString queueStatus(runtime::TaskQueue::Status status) {
    using S=runtime::TaskQueue::Status;
    switch(status) {
    case S::Waiting:return "等待中"; case S::Running:return "运行中"; case S::Paused:return "中断待处理";
    case S::Completed:return "已完成"; case S::Failed:return "失败"; case S::Skipped:return "已跳过";
    }
    return {};
}

QString queueValueLabel(const QString &key, const QJsonValue &value, const QJsonObject &field) {
    if (key=="Account Profiles" || field["kind"]=="account_profiles") return "仅在本机多账号设置中查看";
    if (key=="Exit After Task" && value.toBool()) return "已启用（队列执行时忽略）";
    const auto options=field["options"].toArray();
    const auto labels=field["option_labels"].toArray();
    for(int index=0;index<options.size() && index<labels.size();++index)
        if(options[index]==value && labels[index].isString()) return labels[index].toString();
    if(value.isBool()) return value.toBool() ? "开启" : "关闭";
    if(value.isDouble()) return QString::number(value.toDouble(),'g',15);
    if(value.isString()) {
        const auto text=value.toString();
        if(!text.isEmpty()) return text;
        if(key.endsWith(" Team") || key=="Team List") return "沿用当前编队";
        return "未填写";
    }
    if(value.isArray()) return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    if(value.isObject()) return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    return "—";
}
}

bool Window::enqueueTask(const QString &id,int matrixProtocol) {
    if (!engineReady_ || pendingFieldWrites_>0) return false;
    if(queueNeedsReview(id,taskQueue_)) {
        log("请先停止队列，再添加需要确认的任务。"+daily_routes::warning(id));return false;
    }
    const auto task=queueTask(catalog_,id);
    if (task.isEmpty() || task["trigger"].toBool() || !task["native_supported"].toBool(true))
        return false;
    if(matrixProtocol < -1 || matrixProtocol>1 || (matrixProtocol>=0 && id!="MatrixTask"))return false;
    const auto snapshot=matrixProtocol>=0?runtime::raid::matrixSnapshot(task,bool(matrixProtocol)):queueSnapshot(task);
    if(queueHasDraft(this,id,snapshot.value(runtime::raid::matrixProtocolKey).toBool())){
        log("副本有未保存的草稿，请先保存后再加入队列。");return false;
    }
    if(matrixProtocol>=0&&(snapshot.isEmpty()||!queueSnapshotCompatible(task,snapshot))){
        log("无法读取该协议的队伍和增益设置，未加入队列。");return false;
    }
    if(runtime::raid::supported(id)){
        const auto issue=runtime::raid::preflight(id,runtime::raid::Directory(catalog_["characters"].toArray()),snapshot);
        if(!issue.isEmpty()){log("无法入队："+issue);return false;}
    }
    const auto entry=taskQueue_.add(id,queueTitle(task["name"].toString()),snapshot);
    if (entry.isEmpty()) return false;
    if (refreshQueue_) refreshQueue_();
    if (const auto list=findChild<QListWidget *>("queueItems"))
        for (int row=0;row<list->count();++row)
            if (list->item(row)->data(Qt::UserRole).toString()==entry) {
                list->setCurrentRow(row);
                list->scrollToItem(list->item(row));
                break;
            }
    return true;
}

void Window::advanceQueue() {
    if (!taskQueue_.running() || taskQueue_.waitingForIdle() || !taskQueue_.activeId().isEmpty() ||
        queueRecoveryTimer_.isActive()) return;
    if (busy_ || teamOperation_ || pendingStart_ || stoppingDevices_ || stopRequested_ || closing_) {
        if(!taskQueue_.retryingId().isEmpty() && !stoppingDevices_ && !stopRequested_ && !closing_)
            queueRecoveryTimer_.start(250);
        else log("任务队列等待设备或队伍操作完成。");
        return;
    }
    const auto next=taskQueue_.dispatch();
    if (!next) { if(refreshQueue_) refreshQueue_(); return; }
    const auto id=next->id, taskId=next->task;
    const auto saved=runtime::raid::upgradeSnapshot(taskId,next->config);
    queueProgress_={};
    const auto current=queueTask(catalog_, taskId);
    QString problem;
    if(runtime::raid::supported(taskId)) {
        problem=queuedRaidIssue(catalog_,taskId,saved);
    } else if(current.isEmpty()||current["trigger"].toBool()||!current["native_supported"].toBool(true)||
              !queueSnapshotCompatible(current,saved)) {
        problem=current.isEmpty()?"任务已不存在":"保存的配置与当前任务参数不兼容，请重新加入队列";
    }
    if(!problem.isEmpty()){
        taskQueue_.finished(id,runtime::TaskQueue::Status::Failed,problem);
        taskQueue_.engineIdle();
        if(refreshQueue_)refreshQueue_();
        if(taskQueue_.running())QTimer::singleShot(0,this,&Window::advanceQueue);
        return;
    }
    // Persist the pending dispatch as PAUSED before handing anything to the
    // engine. A failed write cannot launch an item that could replay on reload.
    if(saveQueue_&&!saveQueue_()){
        const QString message="进度未能保存，队列已暂停，本项未启动。请检查写入权限后重新排队。";
        taskQueue_.interrupted(id,message);taskQueue_.engineIdle();
        if(refreshQueue_)refreshQueue_();
        if(auto status=findChild<QLabel *>("queueStatus")){status->setText(message);status->setToolTip(message);}
        log(message);
        return;
    }
    queueDispatching_=true; queueDispatchSnapshot_=saved;
    if(queueDispatchSnapshot_.contains("Exit After Task")) queueDispatchSnapshot_["Exit After Task"]=false;
    startTask(taskId,false,0,true);
    queueDispatching_=false; queueDispatchSnapshot_={};
    if (!pendingStart_ && currentTask_!=taskId && !taskQueue_.activeId().isEmpty()) {
        queueFailure("任务未能进入启动流程");
        taskQueue_.engineIdle();
    }
    if(refreshQueue_) refreshQueue_();
}
void Window::queueTaskFinished(const QString &task) {
    const auto id=taskQueue_.activeId();
    for (const auto &item:taskQueue_.items()) if(item.id==id && item.task==task) {
        taskQueue_.finished(id,runtime::TaskQueue::Status::Completed); queueSkipPending_.clear();
        queueProgress_={};
        if(refreshQueue_) refreshQueue_(); return;
    }
}
bool Window::queueRecoveryFailure(const QString &error,const QJsonObject &event) {
    const auto active=taskQueue_.activeId();
    if(active.isEmpty() || !queueSkipPending_.isEmpty() || closing_ || stoppingDevices_ || stopRequested_ ||
       event["phase"]!="task" || event["stamina_confirmation_pending"].toBool())return false;
    int limit=-1,delay=10;
    for(const auto &value:catalog_["globals"].toArray()){
        const auto group=value.toObject();
        if(group["id"]!="Task Recovery")continue;
        limit=qBound(-1,aurora::value(group,"Queue Failure Retry Limit").toInt(-1),100);
        delay=qBound(1,aurora::value(group,"Failure Restart Delay").toInt(10),3600);
        break;
    }
    if(limit<0)return false;
    for(const auto &item:taskQueue_.items()){
        if(item.id!=active || item.task!=event["selected_task"].toString() || item.status!=runtime::TaskQueue::Status::Running)continue;
        const auto retries=item.recoveryAttempts;
        const auto action=taskQueue_.handleFailure(active,error,limit);
        if(action==runtime::TaskQueue::FailureAction::Ignored)return false;
        queueProgress_={};
        if(action==runtime::TaskQueue::FailureAction::Retry){
            queueRecoveryTimer_.start(delay*1000);
            log(QString("队列任务失败：%1；%2 秒后重试（%3/%4）。").arg(error).arg(delay).arg(retries+1).arg(limit));
        }else if(!taskQueue_.pausePending()){
            log(QString("队列任务重试 %1 次后仍失败，标记失败；收尾后继续下一项符合条件的任务。").arg(retries));
        }
        return true;
    }
    return false;
}
void Window::queueFailure(const QString &error) {
    const auto id=taskQueue_.activeId();
    if (!id.isEmpty()) {
        taskQueue_.finished(id,runtime::TaskQueue::Status::Failed,error);
        queueProgress_={};
        queueSkipPending_.clear(); if(refreshQueue_) refreshQueue_();
    } else if(taskQueue_.failWhileSettling(error) && refreshQueue_) refreshQueue_();
}
void Window::queueEngineStatus(const QJsonObject &status) {
    if (!queueSkipPending_.isEmpty() && status["current"].toString().isEmpty()) {
        taskQueue_.finished(queueSkipPending_,runtime::TaskQueue::Status::Skipped);
        queueSkipPending_.clear();
    }
    if(taskQueue_.waitingForIdle() && status["current"].toString().isEmpty()) {
        taskQueue_.engineIdle(); if(refreshQueue_) refreshQueue_();
        if(taskQueue_.running()) QTimer::singleShot(0,this,&Window::advanceQueue);
    }
}

QWidget *Window::queuePage() {
    auto page=new aurora::ResponsiveBody;
    queueRecoveryTimer_.setSingleShot(true);
    connect(&queueRecoveryTimer_,&QTimer::timeout,this,&Window::advanceQueue);
    auto root=aurora::box(page,0,9);root->setContentsMargins(16,0,16,10);
    root->addWidget(guideHeader("任务队列  /  顺序执行","拖动排序，右键查看更多操作。保存可更新当前方案，也可换名另存。"));
    auto columns=aurora::row(12);root->addLayout(columns,1);
    auto status=aurora::label("","caption");status->setObjectName("queueStatus");
    status->setTextFormat(Qt::PlainText);status->setFixedHeight(22);
    status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    auto plans=aurora::panel();plans->setObjectName("queuePlansColumn");auto plansLayout=aurora::box(plans,12,8);
    auto planHeading=aurora::row();
    planHeading->addWidget(aurora::label("我的方案","detailTitle"),1);
    auto savePlan=aurora::button("保存",page,[]{},"Save",true);
    savePlan->setObjectName("queueSavePlan");savePlan->setToolTip("同名更新；使用新名称可另存为方案。");
    planHeading->addWidget(savePlan);plansLayout->addLayout(planHeading);
    auto saveState=aurora::label("尚未保存方案","caption");saveState->setObjectName("queueAutoSave");
    saveState->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    plansLayout->addWidget(saveState);
    auto planEditor=aurora::panel("queuePlanEditor"); auto draft=aurora::box(planEditor,10,7);
    auto draftName=new QLineEdit;draftName->setObjectName("queuePlanName");draftName->setMaxLength(80);
    draftName->setPlaceholderText("新方案名称");draftName->setAccessibleName("方案名称");
    auto planHelp=aurora::label("","caption",true);planHelp->setObjectName("queueDraftHint");
    auto saveDraft=aurora::button("确认保存",page,[]{},"Save",true);saveDraft->setObjectName("queuePlanConfirm");
    auto cancelDraft=aurora::button("取消",page,[]{});cancelDraft->setObjectName("queuePlanCancel");
    draft->addWidget(draftName);draft->addWidget(planHelp);
    auto buttons=aurora::row(6);buttons->addWidget(cancelDraft);buttons->addWidget(saveDraft,1);draft->addLayout(buttons);
    plansLayout->addWidget(planEditor);planEditor->hide();
    auto closeDraft=[=]{planEditor->hide();draftName->clear();savePlan->setEnabled(true);};
    connect(savePlan,&QPushButton::clicked,page,[=,this]{
        savePlan->setEnabled(false);planEditor->show();
        draftName->setText(uiPreferences_[queue_plans::activeKey].toString());draftName->setFocus();draftName->selectAll();
    });
    connect(cancelDraft,&QPushButton::clicked,page,closeDraft);
    connect(draftName,&QLineEdit::returnPressed,page,[saveDraft]{if(saveDraft->isEnabled())saveDraft->click();});
    auto planList=new QListWidget;planList->setObjectName("queuePlans");planList->setWordWrap(true);
    planList->setItemDelegate(new PlanDelegate(planList));planList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    planList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);plansLayout->addWidget(planList,1);
    auto noPlans=aurora::label("尚无已保存的方案\n添加任务后，点「保存」命名","caption",true);
    noPlans->setAlignment(Qt::AlignCenter);noPlans->setAttribute(Qt::WA_TransparentForMouseEvents);
    aurora::box(planList->viewport(),6)->addWidget(noPlans,1);
    auto planActions=aurora::row();auto resetPlan=new QPushButton("重置进度");auto dropPlan=new QPushButton("删除方案");
    resetPlan->setObjectName("queueResetProgress");dropPlan->setObjectName("queueDeletePlan");
    planActions->addWidget(resetPlan);planActions->addWidget(dropPlan);plansLayout->addLayout(planActions);
    auto save=new QPushButton("导出");auto load=new QPushButton("导入");
    auto files=aurora::row();files->addWidget(save);files->addWidget(load);plansLayout->addLayout(files);
    plans->setMinimumWidth(232);plans->setMaximumWidth(288);columns->addWidget(plans,38);

    // The active slot is identified by name, never by a row that can move after
    // selection, import or deletion. Existing queue_plans entries remain valid.
    auto savedSession=std::make_shared<QJsonObject>();
    auto loadPlans=[=,this] {
        const auto active=uiPreferences_.value(queue_plans::activeKey).toString();
        const auto entries=uiPreferences_.value(queue_plans::plansKey).toArray();
        const int scroll=planList->verticalScrollBar()->value();
        QSignalBlocker guard(planList);
        while(planList->count()>entries.size())delete planList->takeItem(planList->count()-1);
        for(int i=0;i<entries.size();++i) {
            const auto plan=entries[i].toObject();
            auto item=planList->item(i);if(!item)item=new QListWidgetItem(planList);
            const auto name=plan["name"].toString();
            item->setText(name+"\n"+QString("%1 项任务").arg(plan["queue"].toObject()["items"].toArray().size()));
            item->setData(Qt::UserRole,plan);
            item->setToolTip(name+" · 单击载入方案");
        }
        planList->setCurrentRow(queue_plans::indexOf(entries,active));
        planList->verticalScrollBar()->setValue(scroll);
        noPlans->setVisible(planList->count()==0);
        const bool dirty=uiPreferences_[queue_plans::workingKey].toObject()["owner"].toString()==active&&!active.isEmpty();
        saveState->setText(active.isEmpty()?"尚未保存方案":dirty?"有未保存的修改":"✓ 已保存");
        saveState->setToolTip("执行进度会保留；点「保存」提交方案修改。");
    };
    auto writePlans=[=,this](const QJsonObject &prefs) {
        try {
            writeJson(data_+"/native-ui.json",prefs);
            uiPreferences_=prefs;
            return true;
        } catch(const std::exception &e) {
            saveState->setText("保存失败 · 请检查写入权限");
            saveState->setToolTip(errorText(e));
            return false;
        }
    };
    auto autosave=[=,this] {
        const auto session=taskQueue_.toJson();
        if(session==*savedSession)return true;
        auto prefs=uiPreferences_;
        if(!queue_plans::journal(prefs,session)){saveState->setText("未保存 · 请检查方案名称");return false;}
        if(!writePlans(prefs))return false;
        *savedSession=session;
        loadPlans();
        return true;
    };
    saveQueue_=autosave;
    refreshSavedPlans_=loadPlans;
    loadPlans();
    QString loadError;
    if(!queue_plans::loadWorking(uiPreferences_,taskQueue_,&loadError)){
        queue_plans::recover(uiPreferences_,taskQueue_);
        loadPlans();
        saveState->setText("未能载入方案 · 原记录已保留");
        saveState->setToolTip(loadError);
        log("未恢复上次队列："+loadError);
    }
    *savedSession=taskQueue_.toJson();

    auto listPanel=aurora::panel();listPanel->setObjectName("queueOrderColumn");
    auto listLayout=aurora::box(listPanel,12,8);
    auto top=aurora::row(8);
    auto choices=new classic::ComboBox;choices->setObjectName("queueTaskChoice");
    choices->setMinimumWidth(70);choices->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    choices->setAccessibleName("全部任务");
    auto add=aurora::button("添加任务",page,[]{},"Add");add->setObjectName("queueAdd");
    auto listHeading=aurora::label("执行顺序","detailTitle");
    top->addWidget(listHeading,2);top->addWidget(choices,3);top->addWidget(add);listLayout->addLayout(top);
    auto library=new QWidget;library->setObjectName("queueLibrary");
    auto quick=aurora::box(library,0,5);
    auto dailyShortcuts=aurora::row(6),raidShortcuts=aurora::row(6);
    quick->addLayout(dailyShortcuts);quick->addLayout(raidShortcuts);
    const QStringList ids{"DailyTask2","TacetTask2","FarmEchoTask2","ForgeryTask2","MergeEchoTask",
                          "TowerTask","WastesTask","MatrixTask","MatrixTask"};
    const QStringList names{"每日任务","无音区","4C 讨伐","凝素领域","声骸合成","逆境深塔","冥歌海墟","稳态协议","奇点扩张"};
    for(int i=0;i<ids.size();++i) {
        const int protocol=i==7?1:i==8?0:-1;
        auto quickAdd=aurora::button(names[i],page,[this,id=ids[i],protocol,status]{
            if(!enqueueTask(id,protocol))status->setText("未能添加，请先检查副本设置和保存状态。");
        });
        quickAdd->setObjectName(protocol==1?"queueQuick-MatrixStable":"queueQuick-"+ids[i]);
        quickAdd->setProperty("taskId",ids[i]);quickAdd->setProperty("protocol",protocol);
        quickAdd->setProperty("quickAdd",true);quickAdd->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        quickAdd->setAccessibleName("添加"+names[i]);quickAdd->setCursor(Qt::PointingHandCursor);
        const QStringList icons{"Calendar","View","Game","BookShelf","Sync"};
        if(i<icons.size())classic::setFluentIcon(quickAdd,icons[i]);
        else quickAdd->setIcon(QIcon(queueArt(ids[i])));
        quickAdd->setIconSize(QSize(16,16));
        quickAdd->setProperty("queueQuickTile",true);
        quickAdd->setFixedHeight(32);
        (runtime::raid::supported(ids[i])?raidShortcuts:dailyShortcuts)->addWidget(quickAdd,1);
    }
    listLayout->addWidget(library);
    auto list=new QListWidget;list->setObjectName("queueItems");
    auto queueRows=new QueueRowDelegate(list);list->setItemDelegate(queueRows);list->setMouseTracking(true);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setResizeMode(QListView::Adjust);
    list->setDragDropMode(QAbstractItemView::InternalMove);list->setDefaultDropAction(Qt::MoveAction);
    auto emptyList=aurora::label("点击上方图标添加任务\n或在副本配置中点「加入队列」","caption",true);
    emptyList->setAlignment(Qt::AlignCenter);emptyList->setAttribute(Qt::WA_TransparentForMouseEvents);
    aurora::box(list->viewport(),6)->addWidget(emptyList,1);
    listLayout->addWidget(list,1);columns->addWidget(listPanel,78);
    auto panel=aurora::panel();panel->setMinimumWidth(214);
    auto panelLayout=aurora::box(panel,14,7);
    auto pane=aurora::scroll(panel);pane->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pane->setObjectName("queueTaskSettingsPane");
    pane->setMinimumWidth(232);pane->setMaximumWidth(288);columns->addWidget(pane,38);
    auto panelTitle=aurora::label("任务设置","detailTitle");
    panelTitle->setMinimumHeight(32);
    panelLayout->addWidget(panelTitle);
    auto selectedTitle=aurora::label("选中任务后可设置","cardTitle");
    selectedTitle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);selectedTitle->setObjectName("queueSelectedTitle");
    panelLayout->addWidget(selectedTitle);
    auto editRow=aurora::row();
    auto openConfig=aurora::button("副本配置",page,[]{},"Game");
    openConfig->setObjectName("queueOpenConfig");openConfig->setToolTip("打开同一副本或矩阵协议，编辑完成后返回队列");
    auto syncConfig=aurora::button("同步到此项",page,[]{},"Sync");
    syncConfig->setObjectName("queueSyncConfig");
    syncConfig->setToolTip("仅将已保存的副本参数更新到当前等待项，不改变循环次数、条件和其他任务。");
    editRow->addWidget(openConfig);editRow->addWidget(syncConfig);panelLayout->addLayout(editRow);
    auto linked=aurora::label("","caption");linked->setObjectName("queueLinkState");
    linked->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);linked->setFixedHeight(22);panelLayout->addWidget(linked);
    auto repeat=new QSpinBox;repeat->setRange(1,999);repeat->setObjectName("queueRepeat");repeat->setSuffix(" 次");
    auto repeatRow=aurora::row();repeatRow->addWidget(aurora::label("循环次数"));repeatRow->addWidget(repeat,1);
    panelLayout->addLayout(repeatRow);
    auto condition=new classic::ComboBox;condition->setObjectName("queuePrerequisite");
    condition->addItems({"无前置条件","前一项成功时","前一项失败时"});
    auto preRow=aurora::row();preRow->addWidget(aurora::label("前置条件"));preRow->addWidget(condition,1);
    panelLayout->addLayout(preRow);
    condition->setToolTip("检查前一个已启用任务的结果。条件不符则跳过；失败后自动运行需开启失败后继续。");
    auto inspect=aurora::button("查看参数",page,[]{},"Info");inspect->setObjectName("queueInspect");
    panelLayout->addWidget(inspect);
    auto requeue=new QPushButton("重新排队");requeue->setObjectName("queueRequeue");
    auto policy=new aurora::TextSwitch("失败后继续下一项");panelLayout->addWidget(policy);
    auto up=new QPushButton("上移");up->setObjectName("queueUp");
    auto down=new QPushButton("下移");down->setObjectName("queueDown");
    // The dock, the in-row arrows and the keyboard all invoke these same actions.
    auto order=aurora::row(5);order->addWidget(up);order->addWidget(down);order->addWidget(requeue);panelLayout->addLayout(order);
    up->setShortcut(QKeySequence("Alt+Up"));down->setShortcut(QKeySequence("Alt+Down"));
    auto protocolBox=new QWidget;protocolBox->setObjectName("queueMatrixProtocol");
    auto protocolLine=aurora::row(5);protocolBox->setLayout(protocolLine);
    auto protocolGroup=new QButtonGroup(protocolBox);
    for(const int n:{1,0}) {
        auto btn=aurora::segment(n?"稳态协议":"奇点扩张",page,[]{});
        btn->setObjectName(n?"queueProtocolStable":"queueProtocolExpand");
        btn->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);btn->setFixedHeight(32);
        btn->setToolTip("切换此项协议，并使用该协议独立保存的队伍、体力和增益设置");
        protocolGroup->addButton(btn,n);protocolLine->addWidget(btn,1);
    }
    auto battlePanel=new QWidget;battlePanel->setObjectName("queueBattleChoice");
    auto battle=aurora::box(battlePanel,0,5);auto selectMode=new QButtonGroup(battlePanel);
    auto modeHelp=aurora::label("战斗启动方式  ·  仅此项","cardTitle");battle->addWidget(modeHelp);
    auto modeCards=aurora::row(6);
    for(int i=0;i<2;++i){
        auto mode=new aurora::BattleCard(i==0?"自动战斗\n进入战斗后接管":"按 F 开启战斗\n主动按 F 并接管");
        mode->setObjectName(i==0?"queueRecognize":"queueForcedF");mode->setFixedHeight(60);
        mode->setToolTip(mode->accessibleName());
        mode->setProperty("modeSelect",true);selectMode->addButton(mode,i);modeCards->addWidget(mode,1);
    }
    battle->addLayout(modeCards);
    auto legacy=aurora::button("恢复本项的旧版战斗设置",page,[]{});legacy->setProperty("chip",true);
    legacy->setObjectName("queueLegacy");battle->addWidget(legacy);
    panelLayout->addWidget(battlePanel);panelLayout->addWidget(protocolBox);
    panelLayout->addStretch(1);
    auto counts=new QLabel;counts->setObjectName("queueCounts");counts->setWordWrap(true);
    auto remove=aurora::button("删除选中项",page,[]{},"Delete");remove->setObjectName("queueRemove");
    auto footer=aurora::row(8);footer->addWidget(counts,1);footer->addWidget(remove);listLayout->addLayout(footer);
    auto clear=new QPushButton("清空等待");clear->setObjectName("queueClear");
    auto start=new QPushButton("开始队列");start->setObjectName("queueStart");start->setProperty("primary",true);
    auto pause=new QPushButton("暂停");pause->setObjectName("queuePause");
    auto resume=new QPushButton("恢复队列");resume->setObjectName("queueResume");
    auto skip=new QPushButton("跳过当前");skip->setObjectName("queueSkip");
    auto stop=new QPushButton("停止");stop->setObjectName("queueStop");
    auto controls=aurora::row(6);
    classic::setFluentIcon(start,"Play");classic::setFluentIcon(pause,"Pause");classic::setFluentIcon(stop,"Stop");
    for(auto button:{start,pause,skip,stop,clear}){
        button->setProperty("queueControl",true);controls->addWidget(button,button==start?2:1);
    }
    listLayout->addLayout(controls);listLayout->addWidget(status);
    page->adjust=[=](bool compact){
        panelLayout->setSpacing(compact?4:8);
        panelLayout->setContentsMargins(12,compact?8:12,12,compact?6:12);
        listLayout->setSpacing(compact?5:9);
        plansLayout->setSpacing(compact?6:9);
    };
    queueRows->activate=[=](int row,int action){
        if(row<0||row>=list->count())return;
        list->setCurrentRow(row);
        if(action==2){
            auto item=list->item(row);item->setCheckState(item->checkState()==Qt::Checked?Qt::Unchecked:Qt::Checked);
        }else{
            auto arrow=action?down:up; if(!arrow->isEnabled())return;
            auto key=list->item(row)->data(Qt::UserRole);
            QTimer::singleShot(0,list,[=]{
                if(list->currentItem()&&list->currentItem()->data(Qt::UserRole)==key)arrow->click();
            });
        }
    };
    resume->setParent(panel);resume->hide();start->setToolTip("开始或继续等待中的任务");
    // Progress notifications do not change the task menu. Do not rebuild it
    // while the user is selecting an entry or scroll it to a different protocol.
    auto menuRows=std::make_shared<QList<QStringList>>();
    auto refresh=[=,this](bool rebuild=true) {
        if(rebuild) {
            autosave();
            QList<QStringList> rows;
            for(const auto &value:catalog_["tasks"].toArray()){
                const auto task=value.toObject();const auto key=task["id"].toString();
                if(task["trigger"].toBool()||!task["native_supported"].toBool(true))continue;
                if(key=="MatrixTask"){
                    rows.append(QStringList{key,"终焉矩阵 · 稳态协议","1"});
                    rows.append(QStringList{key,"终焉矩阵 · 奇点扩张","0"});
                }else{
                    const auto full=queueTitle(task["name"].toString());
                    rows.append(QStringList{key,queueTaskLabel(key,full),QString{},full});
                }
            }
            if(rows!=*menuRows){
                const auto oldChoice=choices->currentData();
                const auto oldProtocol=choices->currentData(QueueProtocol);
                QSignalBlocker block(choices);choices->clear();
                for(const auto &entry:rows){
                    choices->addItem(entry[1],entry[0]);
                    if(!entry.value(2).isEmpty())choices->setItemData(choices->count()-1,entry[2].toInt(),QueueProtocol);
                    if(entry.size()>3)choices->setItemData(choices->count()-1,entry[3],Qt::ToolTipRole);
                    if(choices->itemData(choices->count()-1)==oldChoice&&
                       choices->itemData(choices->count()-1,QueueProtocol)==oldProtocol)
                        choices->setCurrentIndex(choices->count()-1);
                }
                *menuRows=std::move(rows);
            }
        }
        const auto selected=list->currentItem() ? list->currentItem()->data(Qt::UserRole).toString() : QString{};
        if(rebuild) {
        const int scrollPosition=list->verticalScrollBar()->value();
        const int oldRow=list->currentRow();
        { QSignalBlocker block(list); list->clear();
          int number=0;
          for(const auto &item:taskQueue_.items()) {
              ++number;
              QString progress, stage;
              QVariant fraction;
              if(item.id==taskQueue_.activeId() && !queueProgress_.isEmpty()) {
                  stage=queueProgress_["stage"].toString();
                  const auto current=queueProgress_["current"].toDouble(-1), total=queueProgress_["total"].toDouble(-1);
                  if(std::isfinite(current) && std::isfinite(total) && current>=0 && total>0) {
                      progress=QString("%1/%2 %3").arg(current).arg(total).arg(queueProgress_["unit"].toString()).trimmed();
                      fraction=std::clamp(current/total,0.0,1.0);
                  }
              }
              const auto state=item.id==taskQueue_.activeId() && item.status==runtime::TaskQueue::Status::Waiting ? QString("准备启动") : queueStatus(item.status);
              const auto enabled=item.enabled ? QString("已启用") : QString("已停用");
              auto row=new QListWidgetItem(QString("%1  %2\n%3  ·  %4%5%6")
                  .arg(number,2,10,QChar('0')).arg(queueItemTitle(item),state,enabled,progress.isEmpty()?QString{}:"  ·  "+progress,item.error.isEmpty()?QString{}:"  ·  "+item.error),list);
              row->setData(QueueName,queueItemTitle(item));
              row->setData(QueueAsset,queueArt(item.task));
              row->setData(QueueKind,aurora::itemKind(item.task));
              row->setData(QueueState,item.enabled ? state : "已停用");
              auto detail=!item.error.isEmpty() ? item.error : stage.isEmpty()? aurora::targetSummary(item.task,item.config) : stage;
              if(item.error.isEmpty()&&stage.isEmpty()&&item.config.isEmpty()&&daily_routes::contains(item.task))
                  detail="无需额外参数";
              if(item.task=="MatrixTask"&&item.error.isEmpty()&&stage.isEmpty()){
                  const auto teams=runtime::raid::rows(item.config.value("Team List").toString());
                  detail=teams.isEmpty()?"沿用当前编队":QString("%1 队 · %2").arg(teams.size()).arg(teams.first());
              }
              if(item.prerequisite!=runtime::TaskQueue::Prerequisite::Always)
                  detail+=item.prerequisite==runtime::TaskQueue::Prerequisite::PreviousSucceeded?" · 前项成功":" · 前项失败";
              row->setData(QueueDetail,detail);
              row->setData(QueueProgress,progress.isEmpty() ? (item.completedRuns?QString("%1 / %2 次").arg(item.completedRuns).arg(item.repeats):QString("%1 次").arg(item.repeats)) : progress);
              row->setData(QueueFraction,fraction);
              row->setToolTip((item.task=="EnhanceEchoTask"||item.task=="ChangeEchoTask"?item.title:queueItemTitle(item))+" · "+detail);
              row->setData(QueueStatusCode,int(item.status));
              row->setData(Qt::UserRole,item.id);
              const bool canToggle=item.id!=taskQueue_.activeId()&&!taskQueue_.waitingForIdle()&&
                  (item.enabled||!queueNeedsReview(item.task,taskQueue_));
              row->setFlags(row->flags().setFlag(Qt::ItemIsUserCheckable,canToggle));
              if(!canToggle)row->setToolTip("运行或收尾中，请停止队列后修改此项");
              row->setCheckState(item.enabled?Qt::Checked:Qt::Unchecked);
              if(item.id==selected) list->setCurrentItem(row);
          }
          if(list->count()&&list->currentRow()<0)list->setCurrentRow(std::clamp(oldRow,0,list->count()-1));
        }
        list->verticalScrollBar()->setValue(scrollPosition);
        }
        const bool active=!taskQueue_.activeId().isEmpty();
        int waiting=0,waitingAll=0,completed=0,failed=0;
        for(const auto &item:taskQueue_.items()) {
            if(item.status==runtime::TaskQueue::Status::Waiting && item.id!=taskQueue_.activeId()) { ++waitingAll; if(item.enabled) ++waiting; }
            else if(item.status==runtime::TaskQueue::Status::Completed) ++completed;
            else if(item.status==runtime::TaskQueue::Status::Failed) ++failed;
        }
        counts->setText(QString("运行中 %1   /   等待中 %2   /   已完成 %3   /   失败 %4").arg(active?1:0).arg(waiting).arg(completed).arg(failed));
        const bool canReorder=!active && !taskQueue_.running() && !taskQueue_.waitingForIdle();
        list->model()->setProperty("reorder",canReorder);list->viewport()->update();
        list->setDragEnabled(canReorder); list->setAcceptDrops(canReorder);
        QSignalBlocker block(policy); policy->setChecked(taskQueue_.continueOnFailure());
        status->setToolTip({});
        status->setText(taskQueue_.pausePending()?"暂停请求已记录：当前任务结束并释放控制后暂停。"
            :queueRecoveryTimer_.isActive()?QString("任务失败 · %1 秒后自动重试").arg(qMax(1,(queueRecoveryTimer_.remainingTime()+999)/1000))
            :taskQueue_.waitingForIdle()?"等待引擎完成当前任务的收尾…"
            :taskQueue_.running()?"队列执行中":"拖动卡片调序 · 队列内忽略任务的「完成后退出」");
        const bool canBegin=!taskQueue_.running() && canReorder && waiting>0;
        start->setEnabled(canBegin); resume->setEnabled(canBegin);
        pause->setEnabled(taskQueue_.running() && !taskQueue_.pausePending()); skip->setEnabled(active); stop->setEnabled(taskQueue_.running()||active);
        const int row=list->currentRow();
        inspect->setEnabled(row>=0);
        up->setEnabled(canReorder && row>0);
        down->setEnabled(canReorder && row>=0 && row+1<list->count());
        remove->setEnabled(row>=0 && !taskQueue_.waitingForIdle() && list->currentItem() &&
                           list->currentItem()->data(Qt::UserRole).toString()!=taskQueue_.activeId());
        remove->setToolTip(row<0?"请先选择一项任务":remove->isEnabled()?
            "仅从当前队列删除选中项，不会删除副本配置或其他方案。":"执行或收尾中，无法删除此项。");
        requeue->setEnabled(row>=0 && !taskQueue_.running() && canReorder && taskQueue_.items()[row].status!=runtime::TaskQueue::Status::Waiting);
        clear->setEnabled(waitingAll>0);
        start->setToolTip(canBegin?"开始或继续等待中的任务":"请先添加并启用等待任务，且停止现有队列");
        pause->setToolTip(pause->isEnabled()?"当前任务收尾后暂停":"队列未运行或正在暂停");
        skip->setToolTip(active?"跳过当前任务":"没有正在执行的任务");
        stop->setToolTip(stop->isEnabled()?"停止执行队列":"队列未运行");
        clear->setToolTip(waitingAll?"仅移除等待项":"暂无等待项");
        up->setToolTip(up->isEnabled()?"上移一项":"请先停止队列并选择非首项");
        down->setToolTip(down->isEnabled()?"下移一项":"请先停止队列并选择非末项");
        requeue->setToolTip("仅队列停止时，可将已结束或中断的项目重新排队");
        const bool needsReview=queueNeedsReview(choices->currentData().toString(),taskQueue_);
        add->setEnabled(engineReady_&&choices->count()>0&&pendingFieldWrites_==0&&!needsReview);
        add->setToolTip(needsReview?"请先停止队列，再添加需要确认的任务。":"使用已保存配置添加所选任务");
        for(const auto quickAdd:library->findChildren<QPushButton*>()){
            if(!quickAdd->objectName().startsWith("queueQuick-"))continue;
            const auto key=quickAdd->property("taskId").toString();
            const bool offered=choices->findData(key)>=0;
            const bool guarded=queueNeedsReview(key,taskQueue_);
            quickAdd->setEnabled(offered&&!guarded&&engineReady_&&pendingFieldWrites_==0);
            quickAdd->setToolTip(!offered?"当前任务不可用":guarded?"停止队列后才能加入声骸合成":
                "按已保存配置添加 · "+quickAdd->text());
        }
        const bool valid=row>=0 && row<taskQueue_.items().size();
        const bool configurable=valid && canReorder && !taskQueue_.running() && taskQueue_.items()[row].status==runtime::TaskQueue::Status::Waiting;
        { QSignalBlocker blockRepeat(repeat),blockCondition(condition);
          repeat->setMinimum(valid?std::min(999,taskQueue_.items()[row].completedRuns+1):1);
          repeat->setValue(valid?taskQueue_.items()[row].repeats:1);repeat->setEnabled(configurable);
          condition->setCurrentIndex(valid?int(taskQueue_.items()[row].prerequisite):0);condition->setEnabled(configurable); }
        const bool editable=!taskQueue_.running()&&canReorder;
        const auto item=taskQueue_.items().value(row);
        const auto taskId=item.task;
        const bool matrix=taskId=="MatrixTask";
        const bool stable=item.config.value(runtime::raid::matrixProtocolKey).toBool();
        const auto source=queueTask(catalog_,taskId);
        const bool hasSource=valid&&queueHasEditor(taskId)&&!source.isEmpty()&&!source["trigger"].toBool()&&
            source["native_supported"].toBool(true);
        const auto live=matrix?runtime::raid::matrixSnapshot(source,stable):queueSnapshot(source);
        const bool same=hasSource && !live.isEmpty() && live==item.config;
        const bool noParams=hasSource&&live.isEmpty()&&source["fields"].toArray().isEmpty()&&item.config.isEmpty();
        const bool hasDraft=hasSource&&queueHasDraft(this,taskId,stable);
        const bool mayUpdate=configurable&&item.completedRuns==0&&pendingFieldWrites_==0&&engineReady_;
        const bool busy=pendingFieldWrites_>0||dailySaving_;
        page->setProperty("queueWaitingForWrite",busy);
        openConfig->setEnabled(editable&&hasSource&&!busy);
        syncConfig->setEnabled(mayUpdate&&hasSource&&!hasDraft&&!busy&&!same&&!live.isEmpty());
        protocolBox->setVisible(matrix);protocolBox->setEnabled(mayUpdate&&hasSource&&!busy);
        protocolGroup->button(int(stable))->setChecked(true);
        selectedTitle->setText(valid?QString("%1 · %2").arg(row+1).arg(queueItemTitle(item)):"选择一项查看设置");
        selectedTitle->setToolTip(selectedTitle->text());
        linked->setText(!valid?"新任务使用副本已保存配置":!hasSource?"使用独立任务配置":busy?"副本设置保存中…":
                        hasDraft?"副本有草稿 · 请先保存再同步":noParams?"无需额外参数":live.isEmpty()?"副本配置不可用":same?"与副本设置一致":"与副本设置不同 · 已保留此项");
        linked->setToolTip(linked->text());
        emptyList->setVisible(list->count()==0);
        savePlan->setEnabled(editable&&planEditor->isHidden());
        planList->setEnabled(editable);
        dropPlan->setEnabled(editable&&!uiPreferences_.value(queue_plans::activeKey).toString().isEmpty());
        load->setEnabled(editable);
        resetPlan->setEnabled(editable&&taskQueue_.toJson()!=queue_plans::recipe(taskQueue_.toJson()));
        const auto name=draftName->text().trimmed();
        const auto activeName=uiPreferences_[queue_plans::activeKey].toString();
        const bool duplicate=queue_plans::indexOf(uiPreferences_.value(queue_plans::plansKey).toArray(),name)>=0;
        saveDraft->setEnabled(editable&&!name.isEmpty());
        planHelp->setText(name.isEmpty()?"输入方案名称。":name==activeName?"更新当前方案。":duplicate?"更新同名方案前会确认。":
            QString("另存为新方案 · %1 项任务。").arg(taskQueue_.items().size()));
        const auto choice=valid?taskQueue_.items()[row].config.value("Battle Start Mode").toString():QString{};
        const bool supported=(taskId=="TowerTask"||taskId=="WastesTask"||taskId=="MatrixTask")&&
                             (choice=="recognition"||choice=="forced_f"||choice=="legacy"||choice=="off");
        battlePanel->setVisible(supported);battlePanel->setEnabled(configurable&&!taskQueue_.items().value(row).completedRuns);
        modeHelp->setText(choice=="off"?"战斗已关闭 · 请重选或禁用此项":choice=="legacy"?"战斗启动方式  ·  当前兼容旧版":"仅此队列项  ·  再点关闭");
        selectMode->setExclusive(false);
        selectMode->button(0)->setChecked(choice=="recognition");
        selectMode->button(1)->setChecked(choice=="forced_f");
        selectMode->setExclusive(true);
        legacy->setEnabled(choice!="legacy");
        if(refreshDock_)refreshDock_();
    };
    refreshQueue_=[refresh] { refresh(); };
    connect(choices,&QComboBox::currentIndexChanged,page,[refresh](int){refresh(false);});
    connect(list,&QListWidget::currentRowChanged,page,[=](int) { refresh(false); });
    auto selected=[list] { return list->currentItem()?list->currentItem()->data(Qt::UserRole).toString():QString{}; };
    connect(draftName,&QLineEdit::textChanged,page,[=]{refresh(false);});
    auto changeMode=[=,this](const QString &mode){
        const auto changed=taskQueue_.configureBattleStart(selected(),mode);
        refresh();
        if(!changed)status->setText("只有尚未执行的高难队列项可以单独修改。");
    };
    connect(selectMode,&QButtonGroup::idClicked,page,[=,this](int n){
        const auto saved=taskQueue_.items().value(list->currentRow()).config.value("Battle Start Mode").toString();
        changeMode(runtime::selectedBattleMode(saved,n==0?"recognition":"forced_f"));
    });
    connect(legacy,&QPushButton::clicked,page,[changeMode]{changeMode("legacy");});
    auto editPolicy=[=,this]{
        if(!taskQueue_.configure(selected(),repeat->value(),runtime::TaskQueue::Prerequisite(condition->currentIndex())))
            status->setText("任务执行中或已完成，请重新排队后修改。");
        refresh();
    };
    repeat->setKeyboardTracking(false);
    connect(repeat,&QSpinBox::valueChanged,page,editPolicy);
    connect(condition,&QComboBox::activated,page,editPolicy);
    const auto idle=[this]{
        return !taskQueue_.running()&&!taskQueue_.waitingForIdle()&&taskQueue_.activeId().isEmpty();
    };
    auto switchTo=[=,this](QJsonObject prefs) {
        runtime::TaskQueue candidate;QString error;
        if(!idle()||!queue_plans::load(prefs,candidate,&error)){
            if(!error.isEmpty()){status->setText(error);status->setToolTip(error);}
            QSignalBlocker guard(planList);
            planList->setCurrentRow(queue_plans::indexOf(uiPreferences_[queue_plans::plansKey].toArray(),
                                                         uiPreferences_[queue_plans::activeKey].toString()));
            return;
        }
        if(!writePlans(prefs)){
            QSignalBlocker guard(planList);
            planList->setCurrentRow(queue_plans::indexOf(uiPreferences_[queue_plans::plansKey].toArray(),
                                                         uiPreferences_[queue_plans::activeKey].toString()));
            return;
        }
        taskQueue_=std::move(candidate);
        *savedSession=taskQueue_.toJson();
        loadPlans();closeDraft();refresh();
        if(list->count())list->setCurrentRow(0);
    };
    connect(planList,&QListWidget::currentRowChanged,page,[=,this](int row){
        if(row<0||row>=planList->count())return;
        const auto name=planList->item(row)->data(Qt::UserRole).toJsonObject()["name"].toString();
        if(name.isEmpty()||name==uiPreferences_.value(queue_plans::activeKey).toString())return;
        if(!autosave()){QSignalBlocker guard(planList);planList->setCurrentRow(queue_plans::indexOf(
            uiPreferences_[queue_plans::plansKey].toArray(),uiPreferences_[queue_plans::activeKey].toString()));return;}
        const auto current=uiPreferences_[queue_plans::activeKey].toString();
        const bool dirty=(!current.isEmpty()&&uiPreferences_[queue_plans::workingKey].toObject()["owner"].toString()==current)||
                         (current.isEmpty()&&!taskQueue_.items().isEmpty());
        if(dirty&&QMessageBox::question(page,"切换方案","当前编排有未保存的修改。放弃修改并切换？",
             QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes){
            QSignalBlocker guard(planList);planList->setCurrentRow(queue_plans::indexOf(
                uiPreferences_[queue_plans::plansKey].toArray(),current));return;
        }
        auto prefs=uiPreferences_;prefs.remove(queue_plans::workingKey);prefs[queue_plans::activeKey]=name;switchTo(prefs);
    });
    connect(saveDraft,&QPushButton::clicked,page,[=,this]{
        if(!idle())return;
        const auto name=draftName->text().trimmed();
        if(name.isEmpty()){draftName->setFocus();return;}
        auto prefs=uiPreferences_;
        const auto current=prefs[queue_plans::activeKey].toString();
        if(name!=current&&queue_plans::indexOf(prefs[queue_plans::plansKey].toArray(),name)>=0&&
           QMessageBox::question(page,"更新同名方案","用当前编排更新「"+name+"」？",
               QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        if(queue_plans::saveNamed(prefs,name,taskQueue_.toJson()))switchTo(prefs);
    });
    connect(dropPlan,&QPushButton::clicked,page,[=,this]{
        if(!idle()||!autosave())return;
        const auto name=uiPreferences_.value(queue_plans::activeKey).toString();
        if(name.isEmpty()||QMessageBox::question(page,"删除方案","删除「"+name+"」及其进度？",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        auto prefs=uiPreferences_;auto entries=prefs[queue_plans::plansKey].toArray();
        const int index=queue_plans::indexOf(entries,name);if(index<0)return;
        entries.removeAt(index);prefs[queue_plans::plansKey]=entries;
        prefs.remove(queue_plans::workingKey);prefs.remove(queue_plans::activeKey);
        if(!entries.isEmpty())prefs[queue_plans::activeKey]=entries.at(qMin(index,int(entries.size())-1)).toObject()["name"];
        switchTo(prefs);
    });
    planList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(planList,&QWidget::customContextMenuRequested,page,[=,this](QPoint point){
        const auto *row=planList->itemAt(point);
        if(!row)return;
        const auto name=row->data(Qt::UserRole).toJsonObject()["name"].toString();
        if(name.isEmpty())return;
        const auto active=uiPreferences_.value(queue_plans::activeKey).toString();
        auto menu=new QMenu(planList);menu->setObjectName("queuePlanMenu");menu->setAttribute(Qt::WA_DeleteOnClose);
        auto loadAction=menu->addAction("载入方案");
        loadAction->setEnabled(idle()&&name!=active);
        connect(loadAction,&QAction::triggered,page,[=,this]{
            if(!idle())return;
            const int index=queue_plans::indexOf(uiPreferences_[queue_plans::plansKey].toArray(),name);
            if(index>=0)planList->setCurrentRow(index);
        });
        auto shortcut=[=,this](QString label,QPushButton *button){
            auto entry=menu->addAction(label);
            entry->setEnabled(idle()&&name==active&&button->isEnabled());
            connect(entry,&QAction::triggered,page,[=,this]{
                if(idle()&&uiPreferences_.value(queue_plans::activeKey).toString()==name&&button->isEnabled())button->click();
            });
        };
        shortcut("另存为新方案…",savePlan);
        shortcut("导出当前方案…",save);
        shortcut("重置进度…",resetPlan);
        menu->addSeparator();
        auto remove=menu->addAction("删除方案…");remove->setEnabled(idle());
        connect(remove,&QAction::triggered,page,[=,this]{
            if(!idle())return;
            if(uiPreferences_.value(queue_plans::activeKey).toString()==name){if(dropPlan->isEnabled())dropPlan->click();return;}
            if(QMessageBox::question(page,"删除方案","删除「"+name+"」及其进度？",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
            auto prefs=uiPreferences_;auto entries=prefs[queue_plans::plansKey].toArray();
            const auto index=queue_plans::indexOf(entries,name);
            if(index<0||prefs[queue_plans::activeKey].toString()==name)return;
            entries.removeAt(index);prefs[queue_plans::plansKey]=entries;
            if(writePlans(prefs))loadPlans();
        });
        menu->popup(planList->viewport()->mapToGlobal(point));
    });
    connect(resetPlan,&QPushButton::clicked,page,[=,this]{
        if(!idle()||!autosave())return;
        if(QMessageBox::question(page,"重置进度","重置此队列全部执行结果和已完成次数？不会自动启动。",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        if(taskQueue_.restore(queue_plans::recipe(taskQueue_.toJson()))&&autosave())refresh();
    });
    connect(openConfig,&QPushButton::clicked,page,[=,this]{
        const int row=list->currentRow();
        if(!idle()||pendingFieldWrites_>0||row<0||row>=taskQueue_.items().size()||!autosave())return;
        const auto item=taskQueue_.items().at(row);
        if(!queueHasEditor(item.task))return;
        if(!runtime::raid::supported(item.task)){
            setProperty("queueEditingTask",item.task);
            showDaily(item.task);
            return;
        }
        auto modes=findChild<QListWidget*>("endgameModes");if(!modes)return;
        int index=-1;
        for(int k=0;k<modes->count();++k)
            if(modes->item(k)->data(Qt::UserRole)==item.task){index=k;break;}
        if(index<0){status->setText("未找到对应的高难副本");return;}
        setProperty("queueEditingTask",item.task);
        navigate("endgame");modes->setCurrentRow(index);
        if(item.task=="MatrixTask"){
            auto selector=findChild<QComboBox*>("matrixProtocol");
            const int mode=int(item.config.value(runtime::raid::matrixProtocolKey).toBool());
            if(selector&&selector->currentIndex()!=mode){
                selector->setCurrentIndex(mode);
                QMetaObject::invokeMethod(selector,"activated",Qt::DirectConnection,Q_ARG(int,mode));
            }
        }
    });
    auto applySnapshot=[=,this](int overrideProtocol){
        const int row=list->currentRow();
        if(!idle()||pendingFieldWrites_>0||row<0||row>=taskQueue_.items().size())return;
        const auto item=taskQueue_.items().at(row);
        const bool matrix=item.task=="MatrixTask";
        if(overrideProtocol>=0&&(!matrix||item.config.value(runtime::raid::matrixProtocolKey).toBool()==bool(overrideProtocol)))return;
        const auto task=queueTask(catalog_,item.task);
        const bool stable=overrideProtocol<0?item.config.value(runtime::raid::matrixProtocolKey).toBool():bool(overrideProtocol);
        auto snapshot=matrix?runtime::raid::matrixSnapshot(task,stable):queueSnapshot(task);
        if(queueHasDraft(this,item.task,stable)){
            refresh(false);status->setText("请先在副本配置保存对应草稿，再同步此项。");return;
        }
        // Changing only the protocol must not also change an item-specific battle selection.
        if(overrideProtocol>=0&&item.config.contains("Battle Start Mode"))
            snapshot["Battle Start Mode"]=item.config.value("Battle Start Mode");
        if(!queueHasEditor(item.task)||task.isEmpty()||task["trigger"].toBool()||!task["native_supported"].toBool(true)||
           snapshot.isEmpty()||!queueSnapshotCompatible(task,snapshot)){
            refresh(false);status->setText("副本设置不完整，未修改当前项。");return;
        }
        auto validation=snapshot;
        // The off state is allowed in the editor, not in dispatch.
        if(validation["Battle Start Mode"]=="off")validation["Battle Start Mode"]="recognition";
        const auto issue=runtime::raid::preflight(item.task,runtime::raid::Directory(catalog_["characters"].toArray()),validation);
        if(!issue.isEmpty()){refresh(false);status->setText(issue);status->setToolTip(issue);return;}
        if(!taskQueue_.replaceSnapshot(item.id,item.task,snapshot)){
            refresh(false);status->setText("仅允许更新未开始的等待项。");return;
        }
        refresh();
        status->setText("已更新当前项 · 其他队列项和副本默认值未改动");
    };
    connect(syncConfig,&QPushButton::clicked,page,[=]{applySnapshot(-1);});
    connect(protocolGroup,&QButtonGroup::idClicked,page,applySnapshot);
    connect(list,&QListWidget::itemDoubleClicked,page,[inspect]{if(inspect->isEnabled())inspect->click();});
    connect(inspect,&QPushButton::clicked,page,[=,this] {
        const auto id=selected();
        const auto &items=taskQueue_.items();
        const auto found=std::find_if(items.cbegin(),items.cend(),[&](const auto &item) { return item.id==id; });
        if(found==items.cend()) return;
        const auto item=*found;
        const auto task=queueTask(catalog_,item.task);
        QDialog dialog(this);
        dialog.setObjectName("queueSnapshotDialog");
        auto layout=classic::dialogLayout(dialog,"队列任务配置","仅显示此队列项的执行参数。修改队列中的启动方式不会更改副本默认设置。",{620,480});
        auto name=new QLabel(queueItemTitle(item)); name->setTextFormat(Qt::PlainText); name->setObjectName("detailTitle");
        layout->addWidget(name);
        auto table=new QTableWidget(&dialog); table->setObjectName("queueSnapshotTable");
        table->setColumnCount(2); table->setHorizontalHeaderLabels({"设置","保存值"});
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        const auto mode=item.config.value("Battle Start Mode").toString();
        auto addValue=[&](const QString &key,QString label,const QJsonObject &field={}) {
            if(!item.config.contains(key)) return;
            if ((mode=="recognition" || mode=="forced_f" || mode=="off") && (key=="Auto Combat" || key=="Start with F"))
                label+="（仅兼容模式）";
            const int row=table->rowCount(); table->insertRow(row);
            table->setItem(row,0,new QTableWidgetItem(label));
            const auto text=key==runtime::raid::planKey
                ?runtime::raid::Plan::read(item.task,item.config.value(key).toString()).describe()
                :queueValueLabel(key,item.config.value(key),field);
            auto cell=new QTableWidgetItem(text);cell->setToolTip(text);table->setItem(row,1,cell);
        };
        auto remaining=item.config.keys();
        QList<QJsonObject> fields;
        for(const auto &value:task["fields"].toArray()) fields.append(value.toObject());
        const auto rank=[](const QJsonObject &field) {
            const auto key=field["key"].toString();
            if(key=="Battle Start Mode") return 0;
            if(key.endsWith(" Team") || key=="Team List") return 1;
            if(key=="Start with F" || key=="Auto Combat") return 3;
            return 2;
        };
        std::stable_sort(fields.begin(),fields.end(),[&](const auto &left,const auto &right) {
            return rank(left)<rank(right);
        });
        for(const auto &field:fields) {
            const auto key=field["key"].toString();
            addValue(key,field["label"].toString(key),field);
            remaining.removeAll(key);
        }
        for(const auto &key:remaining)
            addValue(key,key=="__queue_repeat" ? "循环次数" : key=="__queue_continuous" ? "持续循环" : key);
        if(table->rowCount()==0) {
            table->hide();
            layout->addWidget(new QLabel("此任务没有单独保存的参数。"));
            layout->addStretch();
        } else {
            table->resizeRowsToContents();
            layout->addWidget(table,1);
        }
        auto close=new QDialogButtonBox(QDialogButtonBox::Close);
        layout->addWidget(close);
        connect(close,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        dialog.exec();
    });
    connect(add,&QPushButton::clicked,page,[=,this] {
        const auto protocol=choices->currentData(QueueProtocol);
        if(!enqueueTask(choices->currentData().toString(),protocol.isValid()?protocol.toInt():-1))
            status->setText(pendingFieldWrites_>0 ? "正在保存任务设置，请稍后再添加。" : "当前任务无法加入，请检查副本是否有未保存的草稿。");
    });
    connect(list,&QListWidget::itemChanged,page,[=,this](QListWidgetItem *item) {
        const auto id=item->data(Qt::UserRole).toString();
        const auto found=std::find_if(taskQueue_.items().cbegin(),taskQueue_.items().cend(),[&](const auto &entry){return entry.id==id;});
        if(found!=taskQueue_.items().cend() && !found->enabled && queueNeedsReview(found->task,taskQueue_))
            log("请先停止队列，再启用需要确认的任务。"+daily_routes::warning(found->task));
        else taskQueue_.setEnabled(id,item->checkState()==Qt::Checked);
        autosave();
        QTimer::singleShot(0,page,[refresh] { refresh(); });
    });
    connect(list->model(),&QAbstractItemModel::rowsMoved,page,[=,this] {
        QStringList order; for(int i=0;i<list->count();++i) order<<list->item(i)->data(Qt::UserRole).toString();
        for(int i=0;i<order.size();++i) taskQueue_.move(order[i],i);
        autosave();
        QTimer::singleShot(0,page,[refresh] { refresh(); });
    });
    connect(up,&QPushButton::clicked,page,[=,this] { auto row=list->currentRow(); if(row>0) taskQueue_.move(selected(),row-1); refresh(); });
    connect(down,&QPushButton::clicked,page,[=,this] { auto row=list->currentRow(); if(row>=0) taskQueue_.move(selected(),row+1); refresh(); });
    connect(remove,&QPushButton::clicked,page,[=,this] {
        const auto id=selected();
        if(id.isEmpty()||taskQueue_.waitingForIdle()||taskQueue_.activeId()==id)return;
        const auto prior=taskQueue_;
        if(!taskQueue_.remove(id))return;
        if(!autosave()){
            taskQueue_=prior;
            status->setText("删除未保存，已保留原任务。请检查写入权限。");
            return;
        }
        refresh();
    });
    // Bind the popup to the row under the cursor, not the last selection. A
    // progress refresh may replace every QListWidgetItem while the menu is open.
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list,&QWidget::customContextMenuRequested,page,[=,this](const QPoint &point){
        auto row=list->itemAt(point);
        if(!row)return;
        const auto id=row->data(Qt::UserRole).toString();
        const auto plan=uiPreferences_.value(queue_plans::activeKey).toString();
        list->setCurrentItem(row);
        if(id.isEmpty()||selected()!=id)return;
        auto current=[=,this]{
            return selected()==id&&uiPreferences_.value(queue_plans::activeKey).toString()==plan;
        };
        auto menu=new QMenu(list);menu->setObjectName("queueItemMenu");
        menu->setAttribute(Qt::WA_DeleteOnClose);
        auto action=[=](QString title,QPushButton *button){
            auto option=menu->addAction(title);
            option->setObjectName(button->objectName());
            option->setEnabled(button->isEnabled());
            connect(option,&QAction::triggered,page,[=]{
                if(current()&&button->isEnabled())button->click();
            });
        };
        action("查看参数",inspect);
        if(openConfig->isEnabled())action("打开副本配置",openConfig);
        if(syncConfig->isEnabled())action("同步已保存配置到此项",syncConfig);
        menu->addSeparator();
        const bool enabled=list->currentItem()->checkState()==Qt::Checked;
        auto toggle=menu->addAction(enabled?"停用此项":"启用此项");
        toggle->setObjectName("queueToggle");
        toggle->setEnabled(list->currentItem()->flags().testFlag(Qt::ItemIsUserCheckable));
        connect(toggle,&QAction::triggered,page,[=]{
            if(!current())return;
            auto item=list->currentItem();
            if(item&&item->flags().testFlag(Qt::ItemIsUserCheckable))
                item->setCheckState(enabled?Qt::Unchecked:Qt::Checked);
        });
        action("上移",up);action("下移",down);
        if(requeue->isEnabled())action("重新排队",requeue);
        menu->addSeparator();
        action("从队列删除",remove);
        menu->popup(list->viewport()->mapToGlobal(point));
    });
    connect(clear,&QPushButton::clicked,page,[=,this] {
        if(QMessageBox::question(this,"清空等待任务","从当前编辑中的队列移除全部等待项？其他方案和正在运行的任务不受影响。",QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        taskQueue_.clearWaiting(); refresh();
    });
    connect(requeue,&QPushButton::clicked,page,[=,this] {
        if(QMessageBox::question(page,"重新排队","将该任务重新放入等待状态？任务会从其正常入口重新开始。") == QMessageBox::Yes) taskQueue_.requeue(selected()); refresh();
    });
    connect(policy,&QCheckBox::toggled,page,[=,this](bool value) { taskQueue_.setContinueOnFailure(value);autosave(); });
    auto begin=[=,this] {
        if(!autosave()){status->setText("队列保存失败，请先检查写入权限。");return;}
        if(!currentTask_.isEmpty() || pendingStart_ || busy_ || teamOperation_) { status->setText("已有任务或设备操作正在进行，请等待完成。"); return; }
        for(const auto &item:taskQueue_.items()){
            if(!item.enabled||item.status!=runtime::TaskQueue::Status::Waiting||!runtime::raid::supported(item.task))continue;
            const auto issue=queuedRaidIssue(catalog_,item.task,item.config);
            if(!issue.isEmpty()){status->setText(item.title+"："+issue);status->setToolTip(status->text());return;}
        }
        QStringList warnings;
        for(const auto &item:taskQueue_.items()) {
            if(!item.enabled||item.status!=runtime::TaskQueue::Status::Waiting||!daily_routes::requiresConfirmation(item.task))continue;
            const auto warning=daily_routes::warning(item.task);
            if(!warnings.contains(warning))warnings.append(warning);
        }
        if(!warnings.isEmpty()&&QMessageBox::question(this,"启动前核对",
            warnings.join("\n\n")+"\n\n确认已核对以上事项和重复次数，开始队列？",
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        cancelTaskRecovery(); if(taskQueue_.begin()){refresh();advanceQueue();}
    };
    connect(start,&QPushButton::clicked,page,begin); connect(resume,&QPushButton::clicked,page,begin);
    connect(pause,&QPushButton::clicked,page,[=,this] { queueRecoveryTimer_.stop();taskQueue_.requestPause();refresh(); });
    connect(skip,&QPushButton::clicked,page,[=,this] {
        if(taskQueue_.activeId().isEmpty()) return;
        queueSkipPending_=taskQueue_.activeId(); stopTask(); refresh();
    });
    connect(stop,&QPushButton::clicked,page,[=,this] {
        queueRecoveryTimer_.stop();taskQueue_.stopWhenIdle();
        if(!taskQueue_.activeId().isEmpty()) { queueSkipPending_=taskQueue_.activeId(); stopTask(); }
        refresh();
    });
    connect(save,&QPushButton::clicked,page,[=,this] {
        if(queueContainsPrivateAccounts(taskQueue_)){
            status->setText("此队列含账号资料，不能导出。请复制方案并移除多账号任务后再导出。");
            status->setToolTip(status->text());return;
        }
        const auto path=QFileDialog::getSaveFileName(page,"保存任务队列",{},"任务队列 (*.json)");
        if(path.isEmpty()||queueContainsPrivateAccounts(taskQueue_))return;
        QSaveFile file(path);
        const auto bytes=QJsonDocument(taskQueue_.toJson()).toJson();
        if(!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
            QMessageBox::warning(page,"保存失败",file.errorString());
    });
    connect(load,&QPushButton::clicked,page,[=,this] {
        if(taskQueue_.running() || !taskQueue_.activeId().isEmpty() || taskQueue_.waitingForIdle()) { status->setText("请先停止队列再加载。"); return; }
        const auto path=QFileDialog::getOpenFileName(page,"加载任务队列",{},"任务队列 (*.json)");
        if(path.isEmpty()) return; QFile file(path); QString error;
        if(!file.open(QIODevice::ReadOnly)) { QMessageBox::warning(page,"加载失败",file.errorString()); return; }
        if(file.size()>8*1024*1024){ QMessageBox::warning(page,"加载失败","队列文件过大（上限 8 MiB）。");return; }
        QJsonParseError parse; const auto doc=QJsonDocument::fromJson(file.readAll(),&parse);
        if(parse.error==QJsonParseError::NoError && doc.isObject()&&!taskQueue_.items().isEmpty() &&
           QMessageBox::question(page,"载入任务队列","将替换当前编辑中的队列。仅在点「保存」后更新方案。继续导入？",QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
        if(parse.error!=QJsonParseError::NoError || !doc.isObject() || !taskQueue_.restore(doc.object(),&error)) {
            QMessageBox::warning(page,"加载失败",error.isEmpty()?parse.errorString():error); return;
        }
        refresh();
    });
    connect(this,&Window::taskStartAccepted,page,[=,this](const QString &id) {
        const auto active=taskQueue_.activeId();
        for(const auto &item:taskQueue_.items()) if(item.id==active && item.task==id) { taskQueue_.started(active); refresh(); break; }
    });
    auto timer=new QTimer(page); timer->setInterval(500);
    connect(timer,&QTimer::timeout,page,[this,page,refresh] {
        // A failed profile write need not emit setCatalog(). Re-enable queue
        // actions after that failure without rebuilding lists every half second.
        if(page->isVisible()&&page->property("queueWaitingForWrite").toBool()!=(pendingFieldWrites_>0||dailySaving_))
            refresh(false);
        if(taskQueue_.waitingForIdle() && nativeEngine_ && nativeEngine_->idle()) {
            taskQueue_.engineIdle(); if(refreshQueue_) refreshQueue_();
        }
        if(taskQueue_.running() && !taskQueue_.waitingForIdle() && taskQueue_.activeId().isEmpty()) advanceQueue();
    });
    timer->start(); refresh(); return aurora::scroll(page);
}
} // namespace okww
