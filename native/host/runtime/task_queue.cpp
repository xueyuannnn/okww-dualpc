#include "task_queue.hpp"
#include <QSet>
#include <QUuid>

namespace okww::runtime {
int TaskQueue::find(const QString &id) const {
    for (int i=0; i<items_.size(); ++i) if (items_[i].id==id) return i;
    return -1;
}
QString TaskQueue::add(QString task, QString title, QJsonObject config) {
    if (task.isEmpty()) return {};
    Item item{QUuid::createUuid().toString(QUuid::WithoutBraces), std::move(task), std::move(title), std::move(config)};
    const auto id=item.id; items_.append(std::move(item)); return id;
}
bool TaskQueue::remove(const QString &id) {
    const int i=find(id); if (i<0 || id==active_ || id==settling_ || (running_ && id==retrying_)) return false; items_.removeAt(i); return true;
}
bool TaskQueue::setEnabled(const QString &id, bool enabled) {
    const int i=find(id); if (i<0 || id==active_ || id==settling_ || (running_ && id==retrying_)) return false; items_[i].enabled=enabled; return true;
}
bool TaskQueue::move(const QString &id, int index) {
    const int i=find(id); if (i<0 || !active_.isEmpty() || waitingForIdle_ || index<0 || index>=items_.size()) return false;
    items_.move(i,index); return true;
}
bool TaskQueue::configure(const QString &id,int repeats,Prerequisite prerequisite) {
    const int i=find(id);
    if(i<0 || running_ || waitingForIdle_ || !active_.isEmpty() || repeats<1 || repeats>999 ||
       items_[i].status!=Status::Waiting || items_[i].completedRuns>=repeats ||
       (prerequisite!=Prerequisite::Always && prerequisite!=Prerequisite::PreviousSucceeded &&
        prerequisite!=Prerequisite::PreviousFailed)) return false;
    items_[i].repeats=repeats; items_[i].prerequisite=prerequisite; return true;
}
bool TaskQueue::configureBattleStart(const QString &id,const QString &mode) {
    const int index=find(id);
    if(index<0 || running_ || waitingForIdle_ || !active_.isEmpty() ||
       items_[index].status!=Status::Waiting || items_[index].completedRuns!=0)
        return false;
    auto &item=items_[index];
    if(item.task!="TowerTask" && item.task!="WastesTask" && item.task!="MatrixTask")return false;
    const auto valid=[](const QString &value){
        return value=="recognition" || value=="forced_f" || value=="off" || value=="legacy";
    };
    if(!valid(mode) || !valid(item.config.value("Battle Start Mode").toString()))return false;
    item.config["Battle Start Mode"]=mode;
    return true;
}
bool TaskQueue::replaceSnapshot(const QString &id,const QString &task,QJsonObject snapshot) {
    const int i=find(id);
    if(i<0 || running_ || waitingForIdle_ || !active_.isEmpty() || snapshot.isEmpty() ||
       items_[i].task!=task || items_[i].status!=Status::Waiting || items_[i].completedRuns!=0)
        return false;
    if(task=="MatrixTask"&&!snapshot.value("Run Stable Protocol").isBool())return false;
    items_[i].config=std::move(snapshot);
    return true;
}
bool TaskQueue::requeue(const QString &id) {
    const int i=find(id);
    if(i<0 || running_ || !active_.isEmpty() || waitingForIdle_ || items_[i].status==Status::Running) return false;
    if(retrying_==id)retrying_.clear();
    items_[i].status=Status::Waiting; items_[i].completedRuns=0; items_[i].recoveryAttempts=0; items_[i].error.clear(); return true;
}
void TaskQueue::clearWaiting() {
    for (int i=items_.size()-1;i>=0;--i)
        if(items_[i].id!=active_ && items_[i].status==Status::Waiting)remove(items_[i].id);
}
bool TaskQueue::begin() {
    if (running_ || !active_.isEmpty() || waitingForIdle_) return false;
    for(const auto &item:items_)
        if(item.enabled&&item.status==Status::Waiting&&
           (item.task=="TowerTask"||item.task=="WastesTask"||item.task=="MatrixTask")&&
           (item.config.value("Battle Start Mode").toString()=="off"||
            item.config.value("Battle Start Mode").toString()=="inherit"))return false;
    running_=true; pausePending_=false; return true;
}
void TaskQueue::requestPause() {
    if (!running_) return;
    if (active_.isEmpty() && !waitingForIdle_) running_=false;
    else pausePending_=true;
}
bool TaskQueue::resume() { return begin(); }
const TaskQueue::Item *TaskQueue::dispatch() {
    if (!running_ || pausePending_ || waitingForIdle_ || !active_.isEmpty()) return nullptr;
    if(!retrying_.isEmpty()){
        const int i=find(retrying_);retrying_.clear();
        if(i>=0 && items_[i].enabled && items_[i].status==Status::Waiting){
            active_=items_[i].id; return &items_[i];
        }
    }
    const Item *previous=nullptr;
    for (auto &item:items_) {
        if (!item.enabled) continue;
        if (item.status==Status::Waiting) {
            const auto condition=item.prerequisite;
            const bool allowed=condition==Prerequisite::Always ||
                (previous && previous->status==(condition==Prerequisite::PreviousSucceeded ? Status::Completed : Status::Failed));
            if (allowed) { active_=item.id; return &item; }
            item.status=Status::Skipped;
            item.error=previous ? "前一项的结果不符合执行条件" : "缺少前置任务";
        }
        previous=&item;
    }
    running_=false; return nullptr;
}
bool TaskQueue::started(const QString &id) {
    const int i=find(id); if (i<0 || id!=active_ || items_[i].status!=Status::Waiting) return false;
    items_[i].status=Status::Running; return true;
}
bool TaskQueue::finished(const QString &id, Status status, QString error) {
    return settle(id,status,std::move(error),continueOnFailure_);
}
TaskQueue::FailureAction TaskQueue::handleFailure(const QString &id,const QString &error,int retryLimit) {
    const int i=find(id);
    if(i<0 || id!=active_)return FailureAction::Ignored;
    auto &item=items_[i];
    if(retryLimit>item.recoveryAttempts && item.status==Status::Running && !pausePending_){
        ++item.recoveryAttempts;
        item.status=Status::Waiting;item.error=error;
        settling_=id;retrying_=id;active_.clear();waitingForIdle_=true;
        return FailureAction::Retry;
    }
    settle(id,Status::Failed,error,retryLimit>=0 || continueOnFailure_);
    return FailureAction::Finished;
}
bool TaskQueue::settle(const QString &id, Status status, QString error, bool advanceOnFailure) {
    const int i=find(id);
    if (i<0 || id!=active_ || (status!=Status::Completed && status!=Status::Failed && status!=Status::Skipped)) return false;
    items_[i].status=status; items_[i].error=std::move(error); settling_=id; active_.clear(); waitingForIdle_=true;
    if (status==Status::Failed && !advanceOnFailure) pausePending_=true;
    return true;
}
bool TaskQueue::interrupted(const QString &id, QString reason) {
    const int i=find(id); if(i<0 || id!=active_) return false;
    items_[i].status=Status::Paused; items_[i].error=std::move(reason);
    settling_=id; active_.clear(); waitingForIdle_=true; pausePending_=true; return true;
}
bool TaskQueue::failWhileSettling(QString reason) {
    const int i=find(settling_); if(!waitingForIdle_ || i<0) return false;
    if(retrying_==settling_){retrying_.clear();pausePending_=true;}
    items_[i].status=Status::Failed; items_[i].error=std::move(reason);
    if(!continueOnFailure_) pausePending_=true;
    return true;
}
void TaskQueue::engineIdle() {
    // Count a pass only after all teardown work succeeds. Failure, stop and
    // interruption must never silently decrement the remaining repetitions.
    const int index=find(settling_);
    if(waitingForIdle_ && index>=0 && items_[index].status==Status::Completed) {
        auto &item=items_[index];
        item.recoveryAttempts=0;
        if(++item.completedRuns<item.repeats) item.status=Status::Waiting;
    }
    waitingForIdle_=false; settling_.clear();
    if (pausePending_) { running_=false; pausePending_=false; }
}
void TaskQueue::stopWhenIdle() { pausePending_=true; if (active_.isEmpty() && !waitingForIdle_) { running_=false; pausePending_=false; } }
QString TaskQueue::statusName(Status status) {
    switch(status) {
    case Status::Waiting:return "WAITING"; case Status::Running:return "RUNNING";
    case Status::Paused:return "PAUSED"; case Status::Completed:return "COMPLETED";
    case Status::Failed:return "FAILED"; case Status::Skipped:return "SKIPPED";
    }
    return {};
}
QJsonObject TaskQueue::toJson() const {
    QJsonArray list;
    for (const auto &item:items_) {
        const auto stored = item.id==retrying_ || (item.id==active_ && item.status==Status::Waiting) ||
                            (item.id==settling_ && item.status==Status::Completed)
                                ? Status::Paused : item.status;
        list.append(QJsonObject{{"id",item.id},{"task",item.task},{"title",item.title},
            {"config",item.config},{"enabled",item.enabled},{"status",statusName(stored)},{"error",item.error},
            {"repeats",item.repeats},{"completed_runs",item.completedRuns},{"prerequisite",int(item.prerequisite)}});
    }
    return {{"schema",1},{"continue_on_failure",continueOnFailure_},{"items",list}};
}
bool TaskQueue::restore(const QJsonObject &data, QString *error) {
    auto fail=[&](QString reason) { if(error) *error=std::move(reason); return false; };
    if (running_ || !active_.isEmpty() || waitingForIdle_) return fail("队列运行时不能加载");
    if (data["schema"].toInt()!=1 || !data["items"].isArray()) return fail("队列格式不受支持");
    QVector<Item> items; QSet<QString> ids;
    for (const auto &value:data["items"].toArray()) {
        if (!value.isObject()) return fail("队列项目格式无效");
        auto object=value.toObject(); auto id=object["id"].toString(), task=object["task"].toString();
        if(id.isEmpty() || task.isEmpty() || ids.contains(id) || !object["config"].isObject()) return fail("队列项目缺少标识、任务或配置");
        ids.insert(id); const auto raw=object["status"].toString(); Status status;
        if(raw=="WAITING") status=Status::Waiting;
        else if(raw=="RUNNING" || raw=="PAUSED") status=Status::Paused;
        else if(raw=="COMPLETED") status=Status::Completed;
        else if(raw=="FAILED") status=Status::Failed;
        else if(raw=="SKIPPED") status=Status::Skipped;
        else return fail("队列项目状态无效");
        const int repeats=object.value("repeats").toInt(object.contains("repeats")?-1:1);
        const int completed=object.value("completed_runs").toInt(object.contains("completed_runs")?-1:status==Status::Completed?repeats:0);
        const int condition=object.value("prerequisite").toInt(object.contains("prerequisite")?-1:0);
        if(repeats<1 || repeats>999 || completed<0 || completed>repeats ||
           (status==Status::Completed)!=(completed==repeats) || condition<0 || condition>2)
            return fail("队列循环或前置条件无效");
        items.append({id,task,object["title"].toString(),object["config"].toObject(),object["enabled"].toBool(true),
                      status,object["error"].toString(),repeats,completed,Prerequisite(condition)});
    }
    items_=std::move(items); continueOnFailure_=data["continue_on_failure"].toBool(false);
    running_=false; pausePending_=false; waitingForIdle_=false; active_.clear(); settling_.clear(); retrying_.clear(); return true;
}
} // namespace okww::runtime
