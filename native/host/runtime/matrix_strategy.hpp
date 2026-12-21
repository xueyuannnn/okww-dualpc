#pragma once
#include "endgame_plan.hpp"
#include <limits>

namespace okww::runtime::raid::matrix {

inline QString normalizeTitle(QString s){
    s=normal(s);
    s.remove(QRegularExpression("[\\s　]+"));
    static const QString traditional="強異應諧礎傷護聲燼擴連擊導電氣動滅壞斷專屬態";
    static const QString simplified="强异应谐础伤护声烬扩连击导电气动灭坏断专属态";
    for(int i=0;i<traditional.size();++i)s.replace(traditional[i],simplified[i]);
    return s;
}
using Titles=std::array<QString,4>;
// Never infer a card's position from online display ordering or partial OCR.
// Only a complete, unambiguous set of other cards proves a renamed/expired card.
struct Target {int slot=0;bool expired=false;};
inline Target target(const Plan &plan,int team,int round,const Titles &titles){
    const auto name=normalizeTitle(plan.circuitName(team,round));
    if(name.isEmpty())return {plan.circuitPosition(team,round),false};
    QSet<QString> seen;
    int at=0;
    for(int i=0;i<4;++i){
        const auto title=normalizeTitle(titles[i]);
        if(title.isEmpty()||seen.contains(title))return {};
        seen.insert(title);
        if(title==name)at=i+1;
    }
    if(at)return {at,false};
    return plan.matrix.fallback?Target{plan.circuit,true}:Target{};
}

enum class Evidence {Selected,Rejected,Unknown};
struct CardAttempt {
    int slot=0;
    bool confirmed=false;
    int attempts=0;
};
// Rejection means a matching fresh view proves the click failed. A timeout,
// stale frame, lost page, conflicting markers or ambiguous OCR never authorizes
// another selection. Even when every card is disabled this loop is bounded.
template<class Observe>
CardAttempt tryCards(int preferred,bool allowFallback,Observe &&observe){
    CardAttempt result;
    if(preferred<1||preferred>4)return result;
    for(int n=0;n<(allowFallback?4:1);++n){
        const int choice=(preferred-1+n)%4+1;
        ++result.attempts;
        const auto state=observe(choice);
        if(state==Evidence::Unknown)break;
        if(state==Evidence::Selected){result.slot=choice;result.confirmed=true;break;}
    }
    return result;
}

struct Role {
    int left=-1,level=-1;
    bool conflict=false;
};
struct Scan {
    bool stable=false;
    quint64 frame=0;
    QHash<QString,Role> roles;
    QStringList existing; // positively identified ordered in-game formation, if already set
    QSet<int> resisted;
    // Own level always comes from the ordinary tab. The 90-level template
    // cannot overwrite it. Both tabs debit a single canonical fatigue balance.
    void observe(const QString &id,int left,int level,bool fromTemplate=false){
        if(id.isEmpty()||id.startsWith('?'))return;
        auto &r=roles[id];
        if(left>=0&&left<=3){
            if(r.left>=0&&r.left!=left)r.conflict=true;
            r.left=left;
        }
        if(!fromTemplate&&level>=1&&level<=90){
            if(r.level>=0&&r.level!=level)r.conflict=true;
            r.level=level;
        }
    }
};
struct Pick {
    enum Status {Ready,Limit,Exhausted,Unconfirmed,NoTeams} status=Unconfirmed;
    int team=-1,round=0;
    QStringList ids;
    QSet<QString> asTemplates;
    quint64 frame=0;
    bool stable=false;
    bool ready()const{return status==Ready;}
    QString detail()const{
        switch(status){
        case Ready:return team<0?QString("自动补队"):QString("方案第 %1 队").arg(team+1);
        case Limit:return "已达到队数上限";
        case Exhausted:return "已无符合条件的可用队伍";
        case NoTeams:return "请先保存矩阵队伍，或开启自动补队";
        default:return "角色、等级或剩余疲劳未能确认，未继续出战";
        }
    }
};

class Session {
    Plan plan_;
    Directory roster_;
    QList<QStringList> saved_;
    bool stable_;
    quint64 lastResult_=0;
    int rounds_=0;
    QSet<int> completed_;
    QHash<QString,int> spent_,confirmedCeiling_;
    enum class Eligibility {Eligible,Blocked,Unknown};
    Eligibility check(const Scan &scan,const QString &id,bool &useTemplate)const{
        if(id.isEmpty()||id.startsWith('?'))return Eligibility::Unknown;
        if(spent_.value(id)>=plan_.limit(roster_,id))return Eligibility::Blocked;
        const auto r=scan.roles.value(id);
        if(r.conflict||r.left<0)return Eligibility::Unknown;
        if(!r.left)return Eligibility::Blocked;
        // Do not let a stale positive badge after settlement resurrect a role.
        if(r.left>confirmedCeiling_.value(id,3))return Eligibility::Unknown;
        useTemplate=plan_.matrix.templates.contains(id);
        if(!useTemplate){
            if(r.level<1)return Eligibility::Unknown;
            if(r.level<plan_.matrix.threshold){
                if(!plan_.matrix.useTemplate)return Eligibility::Blocked;
                useTemplate=true;
            }
        }
        return Eligibility::Eligible;
    }
    int rank(const Scan &scan,const QString &id)const{
        if(!plan_.matrix.avoidResist||scan.resisted.isEmpty())return 0;
        const int element=roster_.elements.value(id,-1);
        return element<0?1:scan.resisted.contains(element)?2:0;
    }

  public:
    Session(Plan plan,Directory roster,const QJsonObject &settings)
        :plan_(std::move(plan)),roster_(std::move(roster)),stable_(settings.value(matrixProtocolKey).toBool()){
        for(const auto &line:rows(settings.value("Team List").toString())){
            QStringList ids;
            for(const auto &name:members(line))ids<<roster_.canonical(name);
            saved_<<ids;
        }
    }
    bool stable()const{return stable_;}
    int rounds()const{return rounds_;}
    void skipRetainedRecord(const Pick &pick){
        if(pick.team>=0)completed_.insert(pick.team);
    }
    int spent(const QString &id)const{return spent_.value(id);}
    bool capped()const{return plan_.matrix.maxTeams&&rounds_>=plan_.matrix.maxTeams;}
    bool rosterComplete()const{return !plan_.matrix.autoFill&&completed_.size()==saved_.size();}
    QSet<QString> pending()const{
        if(plan_.matrix.autoFill)return QSet<QString>(roster_.ids.begin(),roster_.ids.end());
        QSet<QString> result;
        for(int i=0;i<saved_.size();++i)
            if(!completed_.contains(i))for(const auto &id:saved_[i])result.insert(id);
        return result;
    }
    Pick next(const Scan &scan)const{
        Pick result;
        result.frame=scan.frame;result.stable=stable_;result.round=rounds_;
        if(capped()){result.status=Pick::Limit;return result;}
        if(scan.stable!=stable_||!scan.frame||scan.frame<=lastResult_||!plan_.error.isEmpty())return result;
        if(saved_.isEmpty()&&!plan_.matrix.autoFill){result.status=Pick::NoTeams;return result;}
        bool incomplete=false;
        int best=std::numeric_limits<int>::max();
        for(int i=0;i<saved_.size();++i){
            if(completed_.contains(i))continue;
            const auto &ids=saved_[i];
            if(!scan.existing.isEmpty()&&ids!=scan.existing){incomplete=true;continue;}
            if(ids.isEmpty()||ids.size()>3||QSet<QString>(ids.begin(),ids.end()).size()!=ids.size()){incomplete=true;continue;}
            int penalty=0;bool blocked=false,unknown=false,hasCarry=false;
            QSet<QString> alternates;
            for(const auto &id:ids){
                bool trial=false;
                const auto state=check(scan,id,trial);
                if(state==Eligibility::Unknown)unknown=true;
                if(state==Eligibility::Blocked)blocked=true;
                if(trial)alternates.insert(id);
                if(roster_.jobs.value(id,-1)==0){
                    hasCarry=true;penalty=qMax(penalty,rank(scan,id));
                }
            }
            if(blocked)continue;
            if(unknown||(!scan.existing.isEmpty()&&!alternates.isEmpty())){incomplete=true;continue;}
            if(!hasCarry&&plan_.matrix.avoidResist&&!scan.resisted.isEmpty())penalty=1;
            if(penalty>=best)continue; // preserve configured order for ties
            best=penalty;result.team=i;result.ids=ids;result.asTemplates=std::move(alternates);
            result.status=Pick::Ready;
        }
        if(result.ready())return result;
        if(plan_.matrix.autoFill&&scan.existing.isEmpty()){
            // Explicit opt-in only. Never create a party using unobserved roles.
            std::array<QStringList,3> byJob;
            QSet<QString> trials;
            for(const auto &id:roster_.ids){
                const int job=roster_.jobs.value(id,-1);
                if(job<0||job>2)continue;
                bool trial=false;
                const auto state=check(scan,id,trial);
                if(state==Eligibility::Unknown){incomplete=true;continue;}
                if(state==Eligibility::Eligible){
                    if(trial)trials.insert(id);
                    byJob[job]<<id;
                }
            }
            std::stable_sort(byJob[0].begin(),byJob[0].end(),[&](const auto &a,const auto &b){return rank(scan,a)<rank(scan,b);});
            QStringList chosen;
            for(auto &job:byJob)if(!job.isEmpty())chosen<<job.takeFirst();
            for(const auto &job:byJob)for(const auto &id:job)if(chosen.size()<3)chosen<<id;
            if(chosen.size()==3){
                result.ids=chosen;result.status=Pick::Ready;
                for(const auto &id:chosen)if(trials.contains(id))result.asTemplates.insert(id);
                return result;
            }
        }
        result.status=incomplete?Pick::Unconfirmed:Pick::Exhausted;
        return result;
    }
    bool settle(const Scan &scan,const Pick &pick,quint64 frame,const QString &result){
        if(!result.contains(QRegularExpression("队伍得分|隊伍得分|当前总积分|當前總積分|下一队伍|下一隊伍|挑战结束|挑戰結束")))return false;
        return settleVerified(scan,pick,frame);
    }
    bool settleVerified(const Scan &scan,const Pick &pick,quint64 frame){
        if(plan_.matrix.prepareOnly||!pick.ready()||pick.round!=rounds_||pick.stable!=stable_||
           pick.frame!=scan.frame||frame<=pick.frame)return false;
        const auto expected=next(scan);
        if(!expected.ready()||expected.team!=pick.team||expected.ids!=pick.ids||expected.asTemplates!=pick.asTemplates)return false;
        if(pick.team>=0)completed_.insert(pick.team);
        for(const auto &id:pick.ids){
            ++spent_[id];confirmedCeiling_[id]=scan.roles.value(id).left-1;
        }
        ++rounds_;lastResult_=frame;
        return true;
    }
};
} // namespace okww::runtime::raid::matrix
