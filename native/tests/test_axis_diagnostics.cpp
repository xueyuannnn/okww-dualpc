#include "../ui/axis_diagnostics.hpp"
#include <QJsonDocument>
#include <QDebug>

// Standalone QtCore regression: no game, device, filesystem or network use.
using namespace okww::axis;
namespace {
QJsonObject event(const QString &type,double time) {return {{"type",type},{"t",time}};}
QJsonObject sequence(QJsonArray events,double duration) {
    return {{"events",events},{"duration",duration},{"party",QJsonArray{"A","B","C"}}};
}
QJsonObject cadence(double extra=0., bool breakBeforeGap=false, bool rotated=false) {
    QJsonArray events{event("combat_start",0.)};
    for(int n=1;n<=10;++n) {
        if(n==6 && breakBeforeGap)events.append(event("f_grace_start",5.2));
        auto key=event("skill_input",n+(n>5?extra:0.));
        key["slot"]=rotated&&n>5 ? 2 : 1;
        events.append(key);
    }
    events.append(event("combat_end",11.+extra));
    return sequence(events,11.+extra);
}
}
int main(){
    int checks=0;
#define CHECK(condition) do{if(!(condition)){qCritical()<<"FAILED line"<<__LINE__<<#condition;return 1;}++checks;}while(false)
    CHECK(diagnose({}).findings.isEmpty());
    const auto normal=diagnose(cadence());
    CHECK(normal.findings.isEmpty());
    CHECK(normal.order.size()==12);
    CHECK(normal.eventAt(.01)==0);
    CHECK(normal.eventAt(10.5)==10);
    CHECK(normal.eventAt(11.)==11);
    const auto gap=diagnose(cadence(7.));
    CHECK(gap.findings.size()==1);
    CHECK(gap.findings.first().evidence==Evidence::Gap);
    CHECK(gap.findings.first().at==5.);
    CHECK(gap.findings.first().until==13.);
    CHECK(gap.findings.first().event==5);
    CHECK(diagnose(cadence(7.,true)).findings.isEmpty());
    CHECK(diagnose(cadence(7.,false,true)).findings.isEmpty());
    CHECK(diagnose(sequence({event("combat_start",0),event("key_input",1),
                             event("key_input",60),event("combat_end",61)},61)).findings.isEmpty());
    auto cut=cadence(7.);
    cut["dropped_events"]=23;
    const auto incomplete=diagnose(cut);
    CHECK(incomplete.findings.size()==1);
    CHECK(incomplete.findings.first().evidence==Evidence::Incomplete);
    CHECK(!incomplete.findings.first().timed());
    auto records=sequence({event("combat_start",0),event("skill_input",3),
        event("key_input",2),event("mouse_input",2),event("combat_end",5)},5);
    const auto before=QJsonDocument(records).toJson();
    const auto reverse=diagnose(records);
    CHECK(reverse.findings.size()==1);
    CHECK(reverse.findings.first().at==2.);
    CHECK(reverse.findings.first().event==2);
    CHECK(reverse.eventAt(2.)==3);
    CHECK(reverse.eventAt(3.)==1);
    CHECK(before==QJsonDocument(records).toJson());
    const auto bad=diagnose(sequence({event("combat_start",0),
        QJsonObject{{"type","skill_input"},{"t","unavailable"}},
        event("key_input",-1),event("skill_input",8),event("combat_end",5)},5));
    CHECK(bad.findings.size()==3);
    CHECK(bad.order.size()==2);
    CHECK(bad.eventAt(0.)==0);
    CHECK(bad.times[1]<0.&&bad.times[2]<0.&&bad.times[3]<0.);
    for(const auto &f:bad.findings)CHECK(!f.timed());
    auto unbounded=records;unbounded.remove("duration");
    const auto partial=diagnose(unbounded);
    CHECK(partial.duration==5.);
    CHECK(partial.findings.last().event<0);
    auto end=event("combat_end",6.); end["reason"]="任务超时：未收到响应";
    auto ended=sequence({event("combat_start",0),end},6.);ended["reason"]=end["reason"];
    const auto reported=diagnose(ended);
    CHECK(reported.findings.size()==1);
    CHECK(reported.findings.first().evidence==Evidence::Recorded);
    CHECK(reported.findings.first().at==6.);
    CHECK(!abnormalReason("未被打断"));
    CHECK(!abnormalReason("离线示例 · 不含游戏画面"));
    CHECK(!abnormalReason("no timeout"));
    CHECK(abnormalReason("timeout"));
    CHECK(abnormalReason("interrupted: manual"));
    auto interrupted=event("interrupt",2.75);
    interrupted["reason"]="本局记录明确给出打断";
    const auto direct=diagnose(sequence({event("combat_start",0.),interrupted,event("combat_end",9.)},9.));
    CHECK(direct.findings.size()==1);
    CHECK(direct.findings.first().evidence==Evidence::Recorded);
    CHECK(direct.findings.first().event==1 && direct.findings.first().at==2.75);
    CHECK(direct.findings.first().detail==interrupted["reason"].toString());
    const auto repeated=diagnose(sequence({event("combat_start",0.),event("combat_start",.2),
        event("combat_end",.8),event("combat_end",1.),event("key_input",1.)},1.));
    CHECK(repeated.findings.size()==3);
    CHECK(repeated.findings[0].event==1&&repeated.findings[1].event==3&&repeated.findings[2].event==4);
    CHECK(repeated.eventAt(1.)==4);
    const auto empty=diagnose(sequence({},0.));
    CHECK(empty.findings.size()==1 && !empty.findings.first().timed());
    CHECK(empty.eventAt(0.)==-1);
    auto incompleteRun=sequence({event("combat_start",0),event("key_input",3.)},12.);
    incompleteRun["reason"]="error";
    const auto noEnd=diagnose(incompleteRun);
    CHECK(noEnd.findings.size()==2);
    for(const auto &f:noEnd.findings)CHECK(!f.timed());
    auto invalidSwitch=event("switch",3.);invalidSwitch["to"]=4;
    const auto role=diagnose(sequence({event("combat_start",0),invalidSwitch,event("combat_end",4.)},4.));
    CHECK(role.findings.size()==1);
    CHECK(role.findings.first().at==3.);
    CHECK(!usableClock(std::numeric_limits<double>::infinity()));
    CHECK(!usableClock(std::numeric_limits<double>::quiet_NaN()));
    CHECK(!usableClock(std::numeric_limits<double>::max()));
    QJsonArray large{event("combat_start",0.)};
    for(int i=1;i<=9999;++i)large.append(event("key_input",.02*i));
    large.append(event("combat_end",200.));
    const auto full=diagnose(sequence(large,200.));
    CHECK(full.findings.isEmpty());
    CHECK(full.order.size()==10001);
    CHECK(full.eventAt(200.)==10000);
    qInfo()<<"Axis diagnostics checks passed:"<<checks;
    return 0;
}
