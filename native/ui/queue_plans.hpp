#pragma once
#include "runtime/task_queue.hpp"

namespace okww::queue_plans {
// The editable plan (a reusable recipe) and the progress journal have different
// semantics. Loading a plan or restarting the app must never replay a completed
// or partially dispatched item. The explicit reset command uses the recipe.
inline const QString activeKey="queue_active_plan";
inline const QString draftKey="queue_draft";
inline const QString plansKey="queue_plans";
inline const QString workingKey="queue_working_edit";

inline int indexOf(const QJsonArray &plans,const QString &name) {
    if(name.isEmpty())return -1;
    for(int i=0;i<plans.size();++i)
        if(plans[i].toObject().value("name").toString()==name)return i;
    return -1;
}
inline QJsonObject recipe(QJsonObject session) {
    auto rows=session["items"].toArray();
    for(int i=0;i<rows.size();++i) {
        auto row=rows[i].toObject();
        row["status"]="WAITING"; row["completed_runs"]=0; row["error"]="";
        rows[i]=row;
    }
    session["items"]=rows;
    return session;
}
inline bool load(const QJsonObject &prefs, runtime::TaskQueue &target, QString *error) {
    const auto name=prefs.value(activeKey).toString();
    if(name.isEmpty()) {
        if(!prefs.contains(draftKey))return target.restore(runtime::TaskQueue{}.toJson(),error);
        return target.restore(prefs[draftKey].toObject(),error);
    }
    const auto plans=prefs[plansKey].toArray();
    const int index=indexOf(plans,name);
    if(index<0) {if(error)*error="选中的队列方案不存在";return false;}
    const auto plan=plans[index].toObject();
    const auto definition=plan.value("queue").toObject();
    if(plan.contains("session")) {
        const auto session=plan.value("session").toObject();
        if(recipe(session)!=definition) {if(error)*error="队列进度和方案不匹配";return false;}
        return target.restore(session,error);
    }
    return target.restore(definition,error);
}
// A failed restore must not leave subsequent edits targeting a broken named
// plan. Keep it untouched and fall back to the independent temporary queue.
// Preserve even unreadable drafts alongside an empty replacement, in memory;
// normal atomic saves publish the recovery copy and any later edits together.
inline void recover(QJsonObject &prefs, runtime::TaskQueue &target) {
    prefs.remove(activeKey);
    if(load(prefs,target,nullptr))return;
    QString key="queue_unreadable_draft";
    for(int n=1;prefs.contains(key);++n)key="queue_unreadable_draft_"+QString::number(n);
    prefs[key]=prefs.take(draftKey);
    target.restore(runtime::TaskQueue{}.toJson());
}
// Operate on a candidate copy; only publish after the atomic write succeeds.
inline bool stage(QJsonObject &prefs, const QJsonObject &session) {
    const auto name=prefs.value(activeKey).toString();
    if(name.isEmpty()) {prefs[draftKey]=session;return true;}
    auto plans=prefs[plansKey].toArray();
    const int index=indexOf(plans,name);
    if(index<0)return false;
    auto plan=plans[index].toObject();
    const auto definition=recipe(session);
    plan["queue"]=definition;
    if(session==definition)plan.remove("session");else plan["session"]=session;
    plans[index]=plan;
    prefs[plansKey]=plans;
    return true;
}
// Keep uncommitted edits recoverable without rewriting a named recipe.
inline bool journal(QJsonObject &prefs,const QJsonObject &session){
    const auto name=prefs[activeKey].toString();
    if(name.isEmpty())return stage(prefs,session);
    auto plans=prefs[plansKey].toArray();
    const int index=indexOf(plans,name);
    if(index<0)return false;
    if(plans.at(index).toObject().value("queue").toObject()==recipe(session)){
        prefs.remove(workingKey);return stage(prefs,session);
    }
    prefs[workingKey]=QJsonObject{{"owner",name},{"queue",session}};
    return true;
}
inline bool loadWorking(const QJsonObject &prefs,runtime::TaskQueue &target,QString *error){
    const auto working=prefs[workingKey].toObject();
    if(!working.isEmpty()&&working["owner"]==prefs[activeKey]&&
       indexOf(prefs[plansKey].toArray(),working["owner"].toString())>=0&&
       target.restore(working["queue"].toObject(),nullptr))return true;
    return load(prefs,target,error);
}
inline bool saveNamed(QJsonObject &prefs,const QString &name,const QJsonObject &session){
    if(name.trimmed()!=name||name.isEmpty()||name.size()>80)return false;
    auto plans=prefs[plansKey].toArray();
    const int index=indexOf(plans,name);
    auto plan=index<0?QJsonObject{}:plans.at(index).toObject();
    const auto definition=recipe(session);
    plan["name"]=name;plan["queue"]=definition;
    if(index>=0&&session!=definition)plan["session"]=session;else plan.remove("session");
    if(index<0)plans.append(plan);else plans[index]=plan;
    if(prefs[activeKey].toString().isEmpty())prefs.remove(draftKey);
    prefs[plansKey]=plans;prefs[activeKey]=name;prefs.remove(workingKey);
    return true;
}
} // namespace okww::queue_plans
