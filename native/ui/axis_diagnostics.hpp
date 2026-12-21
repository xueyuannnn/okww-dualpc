#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>
#include <utility>

// Read-only review of AxisRunRecorder events. An input is not proof that a
// skill landed. In particular an input gap is never a confirmed in-game hit.
namespace okww::axis {

enum class Evidence { Recorded, Invalid, Gap, Incomplete };
struct Finding {
    Evidence evidence;
    int event = -1;     // original JSON index; never the sorted/shown row
    double at = -1.;    // no seek if the record does not supply a usable time
    double until = -1.;
    QString title, detail;
    bool timed() const { return at >= 0.; }
    QString position() const {
        if (!timed()) return QStringLiteral("无可靠时间");
        if (until > at)
            return QString("%1–%2 s").arg(at,0,'f',2).arg(until,0,'f',2);
        return QString("%1 s").arg(at,0,'f',2);
    }
    QString tag() const {
        switch (evidence) {
            case Evidence::Recorded: return QStringLiteral("记录明确");
            case Evidence::Invalid: return QStringLiteral("记录错误");
            case Evidence::Gap: return QStringLiteral("待复核");
            case Evidence::Incomplete: return QStringLiteral("记录不全");
        }
        return {};
    }
};

struct Review {
    double duration = 0.;
    QVector<double> times; // -1 for missing, non-numeric or out-of-range times
    QVector<int> order;    // stable playback ordering; source never rewritten
    QVector<Finding> findings;
    int eventAt(double t) const {
        const auto after = std::upper_bound(order.cbegin(),order.cend(),t,
            [this](double at,int i){return at < times[i];});
        return after==order.cbegin() ? -1 : *std::prev(after);
    }
};

inline bool usableClock(double t) {
    // An invalid or overflowing time cannot be mapped to a local video frame.
    return std::isfinite(t) && t>=0. &&
           t < double(std::numeric_limits<qint64>::max()) / 1000. - 3601.;
}

inline bool abnormalReason(const QString &reason) {
    // Never guess from a partial match in a sentence such as "未发生打断".
    static const QRegularExpression tag(
        QStringLiteral(R"(^(?:error|failed|failure|interrupt(?:ed)?|timeout|timed[ _-]?out|abort(?:ed)?|(?:战斗|任务|执行|技能)?(?:异常(?:中断|结束|退出)?|被打断|打断|中断|超时|错误|失败))(?:$|[：: ·,，/\-]))"),
        QRegularExpression::CaseInsensitiveOption);
    return tag.match(reason.trimmed()).hasMatch();
}

inline Review diagnose(const QJsonObject &run) {
    Review out;
    if (run.isEmpty()) return out;
    const auto events=run["events"].toArray();
    const auto party=run["party"].toArray();
    const int dropped=run["dropped_events"].toInt();
    const auto add=[&](Evidence kind,int index,double t,QString name,QString why,double until=-1.) {
        out.findings.push_back({kind,index,t,until,std::move(name),std::move(why)});
    };
    out.duration=run["duration"].toDouble(-1.);
    if(!usableClock(out.duration)) {
        out.duration=0.;
        for(const auto &entry:events) {
            const auto t=entry.toObject()["t"].toDouble(-1.);
            if(usableClock(t))out.duration=std::max(out.duration,t);
        }
        add(Evidence::Invalid,-1,-1.,"总时长无效","仅按最后一个有效事件定位，不改写原始时长。");
    }
    const int adjusted=run["clock_corrections"].toInt();
    if(adjusted>0)
        add(Evidence::Incomplete,-1,-1.,"时钟异常",
            QString("有 %1 次异常时间被修正，不据此推断打断。").arg(adjusted));
    if(dropped>0)
        add(Evidence::Incomplete,-1,-1.,"记录达到上限",
            QString("有 %1 条事件未记录，缺失时间未知，不据此推断打断。").arg(dropped));
    if(events.isEmpty()){
        add(Evidence::Incomplete,-1,-1.,"无事件","没有可用于定位或判断打断的事件。");
        return out;
    }

    struct Interval {int first,second;double seconds;};
    QVector<Interval> intervals;
    out.times.fill(-1.,events.size());
    out.order.reserve(events.size());
    int lastInput=-1, end=-1;
    int previous=-1;
    bool started=false, reportedEnd=false;
    for(int i=0;i<events.size();++i){
        const auto event=events[i].toObject();
        const auto type=event["type"].toString();
        const auto raw=event["t"];
        double t=raw.toDouble(-1.);
        const bool valid=usableClock(t)&&t<=out.duration;
        if(!valid) {
            const auto detail=raw.isDouble()
                ? QString("事件 #%1：%2 s 不在本局有效范围 0–%3 s 内。").arg(i+1).arg(t,0,'g',12).arg(out.duration,0,'g',12)
                : QString("事件 #%1：缺少有效的数字时间戳 t，无法定位。").arg(i+1);
            add(Evidence::Invalid,i,-1.,"时间戳无效",detail);
            lastInput=-1;
            previous=-1;
            t=-1.;
        }else{
            out.times[i]=t;
            out.order.append(i);
            if(previous>=0 && t<out.times[previous]){
                add(Evidence::Invalid,i,t,"时间戳倒退",
                    QString("事件 #%1 比前一条早 %2 s，回放按时间定位，JSON 保持原顺序。")
                        .arg(i+1).arg(out.times[previous]-t,0,'f',3));
                lastInput=-1;
            }
            previous=i;
        }
        if(type.isEmpty()){
            add(Evidence::Incomplete,i,t,"缺少事件类型",QString("事件 #%1 没有类型记录。").arg(i+1));
        }else if(type=="combat_start"){
            if(started)add(Evidence::Invalid,i,t,"重复开始","本局已有战斗开始标记。");
            started=true;
        }else if(type=="combat_end"){
            if(end>=0)add(Evidence::Invalid,i,t,"重复结束","本局已有战斗结束标记。");
            end=i;
            const auto reason=event["reason"].toString().trimmed();
            if(abnormalReason(reason)){
                add(Evidence::Recorded,i,t,"异常结束",reason);
                reportedEnd=true;
            }
        }else if(type=="switch"){
            const int slot=event["to"].toInt(-1);
            if(slot<1 || (!party.isEmpty()&&slot>party.size()))
                add(Evidence::Invalid,i,t,"切换目标无效",
                    QString("事件 #%1 的目标槽位不在该记录的队伍中。").arg(i+1));
        }else if(type=="interrupt" || type=="interrupted" || type=="error" || type=="timeout"){
            const auto message=event["reason"].toString(event["message"].toString(type));
            add(Evidence::Recorded,i,t,type.startsWith("interrupt") ? "记录标明打断" : "记录标明错误",message);
        }
        // Only consecutive usable inputs count. Switches, protection windows,
        // unknown events, broken clocks and missing data split the sample.
        const bool input=type=="skill_input"||type=="key_input"||type=="mouse_input";
        // v2 reads, evidence and logs may appear between two commands.
        // Compare release → next down, not the duration of an intended hold.
        if(valid && end<0 && (type=="screen_read" || type=="frame_evidence" ||
                               type=="frame_skipped" || type=="log"))continue;
        if(!input||!valid||end>=0){lastInput=-1;continue;}
        if(event["down"].isBool() && !event["down"].toBool()){lastInput=i;continue;}
        if(lastInput>=0 && t>out.times[lastInput]){
            const auto before=events[lastInput].toObject();
            const int left=before["slot"].toInt(),right=event["slot"].toInt();
            const auto a=before["character"].toString(), b=event["character"].toString();
            if((!left||!right||left==right)&&(a.isEmpty()||b.isEmpty()||a==b))
                intervals.push_back({lastInput,i,t-out.times[lastInput]});
        }
        lastInput=event["down"].isBool() ? -1 : i;
    }
    if(!started)add(Evidence::Incomplete,-1,-1.,"缺少开始标记","没有 combat_start，无法核对本局起点。");
    if(end<0)add(Evidence::Incomplete,-1,-1.,"缺少结束标记","没有 combat_end，无法确定实际中断时间。");
    else if(end+1<events.size())
        add(Evidence::Invalid,end+1,out.times[end+1],"结束后仍有事件","战斗结束标记不是记录的最后一项。");
    const auto reason=run["reason"].toString().trimmed();
    if(!reportedEnd&&abnormalReason(reason))
        add(Evidence::Recorded,end,out.times.value(end,-1.),"异常结束",reason);

    // A minimum of eight observed intervals permits two observations per
    // quartile. Require both a large outer-fence outlier and a material ratio
    // to this run's own cadence; never hard-code a supposed skill duration.
    if(!dropped && !adjusted && intervals.size()>=8){
        QVector<double> gaps;
        gaps.reserve(intervals.size());
        for(const auto &v:intervals)gaps.append(v.seconds);
        std::sort(gaps.begin(),gaps.end());
        const auto q1=gaps[gaps.size()/4], q3=gaps[3*gaps.size()/4];
        const auto limit=std::max(3.*q3,q3+3.*(q3-q1));
        for(const auto &interval:intervals) {
            if(interval.seconds<=limit)continue;
            add(Evidence::Gap,interval.first,out.times[interval.first],"疑似输入中断",
                QString("输入空档 %1 秒，本局阈值 %2 秒。也可能是等待或技能演出。")
                   .arg(interval.seconds,0,'f',3).arg(limit,0,'f',3),
                out.times[interval.second]);
        }
    }
    std::stable_sort(out.order.begin(),out.order.end(),[&](int a,int b){return out.times[a]<out.times[b];});
    std::stable_sort(out.findings.begin(),out.findings.end(),[](const Finding &a,const Finding &b){
        if(a.timed()!=b.timed())return a.timed();
        return a.at<b.at;
    });
    return out;
}
} // namespace okww::axis
