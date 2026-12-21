#pragma once
#include <QString>
#include <QPointF>
#include <QRect>
#include <QStringList>
#include <QRegularExpression>
#include <optional>

namespace okww::runtime::raid::matrix {
enum class ProtocolSeen { Unknown, Stable, Singularity, Conflict };
struct ProtocolHeader {
    bool title=false;
    ProtocolSeen mode=ProtocolSeen::Unknown;
    bool matches(bool stable)const{
        return title&&mode==(stable?ProtocolSeen::Stable:ProtocolSeen::Singularity);
    }
};
inline ProtocolSeen readProtocolLabel(QString word){
    word=word.normalized(QString::NormalizationForm_KC).remove(QRegularExpression("\\s+"));
    // The decorative leading emblem and the adjacent grade are occasionally
    // merged into the left-hand protocol label by OCR. Admit only these
    // observed/icon-shaped extras, never prose that merely contains a mode.
    static const QRegularExpression glyphs("^(?:(?:试|試))?(稳态协议|穩態協議|奇点扩张|奇點擴張)(?:(?:三)?S{1,3})?$");
    static const QRegularExpression joined("^(?:阿)(稳态协议|穩態協議|奇点扩张|奇點擴張)(?:三)?S{1,3}$");
    auto match=glyphs.match(word);
    if(!match.hasMatch())match=joined.match(word);
    if(!match.hasMatch())return ProtocolSeen::Unknown;
    const auto name=match.captured(1);
    return name=="稳态协议"||name=="穩態協議"?ProtocolSeen::Stable:ProtocolSeen::Singularity;
}
template<class Lines>
ProtocolHeader readProtocolHeader(const Lines &lines,double width,double height){
    ProtocolHeader out;
    constexpr double right=.34,bottom=.176;
    static const QRegularExpression title("^(?:终焉矩阵|終焉矩陣|终焉矩陣)");
    for(const auto &line:lines){
        const auto pos=line.center();
        if(pos.x()<.015*width||pos.x()>right*width||
           pos.y()<.025*height||pos.y()>bottom*height)continue;
        auto word=line.text.normalized(QString::NormalizationForm_KC);
        word.remove(QRegularExpression("\\s+"));
        if(pos.y()<.114*height){
            const auto mark=title.match(word);
            if(mark.hasMatch()){out.title=true;word.remove(0,mark.capturedLength());}
        }
        if(pos.y()<.08*height&&word==line.text.normalized(QString::NormalizationForm_KC))continue;
        const auto mode=readProtocolLabel(word);
        if(mode!=ProtocolSeen::Unknown){
            if(out.mode!=ProtocolSeen::Unknown&&out.mode!=mode)out.mode=ProtocolSeen::Conflict;
            else out.mode=mode;
        }
    }
    return out;
}
inline QRect protocolNameCrop(int w,int h){
    // Four characters only: exclude the icon on the left and the SSS
    // decoration on the right. This is also valid for Stable Protocol.
    return {QPoint(qRound(w*.053),qRound(h*.090)),
            QPoint(qRound(w*.150)-1,qRound(h*.158)-1)};
}
template<class Lines,class Crop>
Lines matrixProtocolWords(Lines full,int width,int height,Crop &&crop){
    const auto header=readProtocolHeader(full,width,height);
    if(!header.title||header.mode==ProtocolSeen::Conflict)return full;
    const auto area=protocolNameCrop(width,height);
    if(area.isEmpty())return full;
    const auto focused=crop(area);
    for(const auto &line:focused){
        const auto name=line.text.normalized(QString::NormalizationForm_KC).remove(QRegularExpression("\\s+"));
        if(name=="奇点扩张"||name=="奇點擴張"||name=="稳态协议"||name=="穩態協議")
            full.append(line);
    }
    return full;
}
struct ProgressView {
    QString account, enemy;
    qint64 total=-1, partyScore=-1;
    int team=-1;
    bool stable=false;
    bool operator==(const ProgressView &)const=default;
};
// Repeated matching views can survive one frame of missing OCR. A positively
// different account invalidates the window, even if the original reappears.
class ProgressAgreement {
    std::optional<ProgressView> last_;
    QString expected_;
    bool conflict_=false;
  public:
    explicit ProgressAgreement(QString expected={}):expected_(std::move(expected)){}
    bool conflict()const{return conflict_;}
    std::optional<ProgressView> add(const std::optional<ProgressView> &view){
        if(conflict_||!view)return {};
        if((!expected_.isEmpty()&&view->account!=expected_)||(last_&&last_->account!=view->account)){
            conflict_=true;return {};
        }
        if(last_&&*last_==*view)return view;
        last_=view;return {};
    }
};
inline bool nextAfterMatrixSettlement(const ProgressView &before,const ProgressView &after,qint64 committed){
    return before.team>=1&&before.partyScore==0&&before.total>=0&&
           !before.account.isEmpty()&&before.account==after.account&&before.stable==after.stable&&
           after.team==before.team+1&&after.partyScore==0&&after.total>=qMax(before.total,committed)&&
           !after.enemy.isEmpty();
}
template<class Lines>
std::optional<ProgressView> readTeamProgress(const Lines &lines, double width, double height, bool stable, bool allowIncomplete=false,int *rawScoreReads=nullptr,QString fallbackAccount={}){
    if(rawScoreReads)*rawScoreReads=0;
    const auto one=[&](double l,double t,double r,double b,const char *pattern,int cap=0,int *count=nullptr){
        QString value;
        const QRegularExpression re(QString::fromUtf8(pattern));
        for(const auto &line:lines){
            auto center=line.center();
            if(center.x()<width*l||center.x()>width*r||center.y()<height*t||center.y()>height*b)continue;
            auto candidate=line.text.normalized(QString::NormalizationForm_KC);
            candidate.remove(QRegularExpression("\\s+"));
            const auto m=re.match(candidate);
            if(m.hasMatch()){
                if(count)++*count;
                if(!value.isEmpty())return QString{};
                value=m.captured(cap);
            }
        }
        return value;
    };
    if(!readProtocolHeader(lines,width,height).matches(stable)||
       !one(.25,.28,.77,.68,"^(确认|確認|取消|重置全部|放弃|放棄|退出确认|退出確認)$").isEmpty()||
       one(.44,.56,.57,.64,"^(角色编队|角色編隊)$").isEmpty()||
       one(.70,.86,.99,.95,"^(?:⚡?1)?前往$").isEmpty()||
       one(.033,.266,.22,.307,"^(总积分|總積分)$").isEmpty()||
       one(.033,.35,.23,.39,"^(当前队伍得分|當前隊伍得分)$").isEmpty())return {};
    ProgressView read;
    read.stable=stable;
    read.account=one(.75,.965,.999,.999,"^(?:特征码|特徵碼|UID)[:：]?([0-9]{8,12})$",1);
    if(read.account.isEmpty())read.account=std::move(fallbackAccount);
    read.enemy=one(.44,.096,.82,.17,"^Lv[.]?[0-9]{1,3}([\\p{Han}·・]{2,20})$",1);
    const auto total=one(.035,.306,.20,.35,"^[0-9]{1,9}$");
    const auto teamScore=one(.035,.392,.20,.45,"^[0-9]{1,9}$",0,rawScoreReads);
    const auto team=one(.465,.65,.535,.75,"^[\\[(【]?(0[1-9]|[1-9][0-9])[\\])】]?$",1);
    if(read.account.isEmpty()||(!allowIncomplete&&(read.enemy.isEmpty()||total.isEmpty()||teamScore.isEmpty()||team.isEmpty())))return {};
    if(!total.isEmpty())read.total=total.toLongLong();
    if(!teamScore.isEmpty())read.partyScore=teamScore.toLongLong();
    if(!team.isEmpty())read.team=team.toInt();
    return read;
}
inline std::optional<qint64> isolatedMatrixScore(const QStringList &lines){
    static const QRegularExpression digits("^(?:0|[1-9][0-9]{0,8})$");
    std::optional<qint64> answer;
    for(QString word:lines){
        word=word.normalized(QString::NormalizationForm_KC).trimmed();
        if(word.isEmpty())continue;
        if(answer||!digits.match(word).hasMatch())return {};
        answer=word.toLongLong();
    }
    return answer;
}
// In the final settlement the grade emblem sits immediately left of the
// gold digits, and can be read as a character prefixed to the score.
inline QRect stableFinalPartyScoreArea(int width,int height){
    return {QPoint(qRound(.081*width),qRound(.243*height)),
            QPoint(qRound(.260*width)-1,qRound(.315*height)-1)};
}
template<class ReadCrop>
std::optional<qint64> isolatedStableFinalPartyScore(int width,int height,ReadCrop &&crop){
    const auto area=stableFinalPartyScoreArea(width,height);
    if(area.isEmpty())return {};
    const auto first=isolatedMatrixScore(crop(area,2.));
    const auto second=isolatedMatrixScore(crop(area,3.));
    if(!first||!second||*first!=*second)return {};
    return first;
}
inline QRect matrixAccountArea(int width,int height){
    return {QPoint(qRound(.84*width),qRound(.964*height)),
            QPoint(qRound(.991*width)-1,height-1)};
}
inline QString isolatedMatrixAccount(const QStringList &lines){
    static const QRegularExpression mark("^(?:特征码|特徵碼|UID)[:：]?([0-9]{8,12})$");
    QString account;
    for(QString word:lines){
        word=word.normalized(QString::NormalizationForm_KC).remove(QRegularExpression("\\s+"));
        if(word.isEmpty())continue;
        const auto m=mark.match(word);
        if(!m.hasMatch()||!account.isEmpty())return {};
        account=m.captured(1);
    }
    return account;
}
inline QRect matrixScoreArea(int width,int height){
    return {QPoint(qRound(.042*width),qRound(.392*height)),
            QPoint(qRound(.215*width)-1,qRound(.451*height)-1)};
}
template<class Lines,class ReadCrop>
std::optional<ProgressView> readTeamProgressWithScore(const Lines &lines,int width,int height,
                                                      bool stable,bool allowIncomplete,ReadCrop &&crop){
    int rawScoreReads=0;
    auto read=readTeamProgress(lines,width,height,stable,true,&rawScoreReads);
    if(!read&&readProtocolHeader(lines,width,height).matches(stable)){
        // Check all menu labels before spending OCR on the account footer.
        // The sentinel is never returned; a real matching targeted read is required.
        const auto shell=readTeamProgress(lines,width,height,stable,true,nullptr,QStringLiteral("__only_for_screen_guard__"));
        if(shell&&shell->account=="__only_for_screen_guard__"&&shell->team>=1){
            const auto area=matrixAccountArea(width,height);
            const auto first=isolatedMatrixAccount(crop(area,1.6));
            const auto second=isolatedMatrixAccount(crop(area,2.));
            if(!first.isEmpty()&&first==second)
                read=readTeamProgress(lines,width,height,stable,true,&rawScoreReads,first);
        }
    }
    if(!read)return {};
    const bool identified=read->team>0&&read->total>=0&&!read->enemy.isEmpty();
    if(identified&&read->partyScore<0&&rawScoreReads==0){
        // Do not infer zero from a missing number. Read only the labeled score
        // cell, and require two unambiguous OCR scales to agree on each frame.
        const QRect area=matrixScoreArea(width,height);
        const auto first=isolatedMatrixScore(crop(area,2.));
        const auto second=isolatedMatrixScore(crop(area,3.));
        if(first&&second&&*first==*second&&*first<=read->total)read->partyScore=*first;
    }
    if(!allowIncomplete&&(!identified||read->partyScore<0))return {};
    return read;
}
template<class Lines>
bool matrixSettlementVisible(const Lines &lines,double w,double h,bool stable){
    const auto has=[&](double l,double t,double r,double b,const char *pattern){
        const QRegularExpression re(QString::fromUtf8(pattern));
        int found=0;
        for(const auto &line:lines){
            auto value=line.text.normalized(QString::NormalizationForm_KC);
            value.remove(QRegularExpression("\\s+"));
            const auto p=line.center();
            if(p.x()>=l*w&&p.x()<=r*w&&p.y()>=t*h&&p.y()<=b*h&&re.match(value).hasMatch())++found;
        }
        return found==1;
    };
    return readProtocolHeader(lines,w,h).matches(stable)&&
        has(.035,.19,.23,.25,"^(队伍得分|隊伍得分)$")&&
        has(.04,.32,.24,.381,"^(当前总积分|當前總積分)$")&&
        has(.04,.369,.24,.455,"^(挑战进度|挑戰進度)$")&&
        has(.63,.86,.79,.95,"^返回$");
}
// Only the Stable settlement with 4/4, Return and Rechallenge is final.
// A missed Next OCR alone is never evidence of a completed protocol.
template<class Lines>
std::optional<QPointF> completedStableSettlementReturn(const Lines &lines,double w,double h){
    if(!matrixSettlementVisible(lines,w,h,true))return {};
    int progress=0,retry=0;
    std::optional<QPointF> back;
    for(const auto &line:lines){
        const auto label=line.text.normalized(QString::NormalizationForm_KC).remove(QRegularExpression("\\s+"));
        const auto p=line.center();
        if(p.x()>=.23*w&&p.x()<=.35*w&&p.y()>=.385*h&&p.y()<=.446*h&&label=="4/4")++progress;
        if(p.x()<.55*w||p.x()>.99*w||p.y()<.86*h||p.y()>.95*h)continue;
        if(label=="下一队伍"||label=="下一隊伍")return {};
        if(p.x()>=.63*w&&p.x()<=.79*w&&label=="返回"){
            if(back)return {};
            back=p;
        }
        if(p.x()>=.82*w&&(label=="重新挑战"||label=="重新挑戰"))++retry;
    }
    return progress==1&&retry==1?back:std::nullopt;
}
template<class Lines>
bool matrixBlockingDialog(const Lines &lines,double w,double h){
    static const QRegularExpression direct("^(?:重新挑战|重新挑戰|重置(?:全部|挑战|挑戰|进度|進度)?|清空(?:记录|記錄)?|清除(?:记录|記錄)?|放弃(?:挑战)?|放棄(?:挑戰)?|消耗星[声聲])(?:[!！?？。])?$");
    static const QRegularExpression request("^(?:是否|确定要|確定要|请确认|請確認|确认要|確認要|你确定要|你確定要)(?:要|将|將|本次|现在|現在)?(?:覆[盖蓋]|重置|清空|清除|放弃|放棄|消耗星[声聲]|重新挑[战戰]).*");
    static const QRegularExpression explicitWarning("^(?:(?:选择|選擇)更新(?:将|將)重置|重置(?:后|後)(?:总|總)积分|重置(?:后|後)(?:总|總)積分|(?:退出|放弃|放棄)(?:确认|確認)).*");
    QList<QPointF> cancel,confirm;
    for(const auto &line:lines){
        const QPointF at(line.center().x()/w,line.center().y()/h);
        if(at.x()<.14||at.x()>.91||at.y()<.12||at.y()>.92)continue;
        auto value=line.text.normalized(QString::NormalizationForm_KC);
        value.remove(QRegularExpression("\\s+"));
        if(at.y()<=.75&&(direct.match(value).hasMatch()||request.match(value).hasMatch()||
            explicitWarning.match(value).hasMatch()))return true;
        if(at.y()<.48)continue;
        if(value=="取消")cancel<<at;
        if(value=="确认"||value=="確認"||value=="确定"||value=="確定")confirm<<at;
    }
    for(const auto &c:cancel)for(const auto &k:confirm)
        if(k.x()>c.x()+.065&&qAbs(k.y()-c.y())<.045)return true;
    return false;
}
struct RecordPrompt {
    QPointF cancel;
    qint64 originalTotal=-1;
    int team=-1;
    QString account;
};
template<class Lines>
std::optional<RecordPrompt> keepMatrixRecord(const Lines &lines,double w,double h,bool stable){
    struct Match {QString value;QPointF at;};
    const auto one=[&](double l,double t,double r,double b,const QString &pattern,int n=0)->std::optional<Match>{
        std::optional<Match> found;
        const QRegularExpression re(pattern);
        for(const auto &line:lines){
            const auto p=line.center();
            if(p.x()<l*w||p.x()>r*w||p.y()<t*h||p.y()>b*h)continue;
            auto value=line.text.normalized(QString::NormalizationForm_KC);
            value.remove(QRegularExpression("\\s+"));
            const auto match=re.match(value);
            if(!match.hasMatch())continue;
            if(found)return {};
            found=Match{match.captured(n),p};
        }
        return found;
    };
    const QString mode=stable?"(?:稳态协议|穩態協議)":"(?:奇点扩张|奇點擴張)";
    const auto target=one(.28,.16,.75,.24,"^是否覆[盖蓋]"+mode+"[队隊][伍]([1-9][0-9]?)的[记記][录錄][?？]$",1);
    const auto cancel=one(.51,.80,.65,.89,"^取消$");
    const auto oldTotal=one(.52,.657,.628,.718,"^[0-9]{1,9}$");
    if(!target||!cancel||!oldTotal||
       !one(.055,.085,.25,.14,"^成[绩績][确確][认認]$")||
       !one(.08,.235,.28,.32,"^原[记記][录錄]$")||
       !one(.51,.235,.72,.32,"^新[记記][录錄][!！]?$")||
       !one(.105,.55,.72,.635,"^(?:[选择選擇]+更新将|[选择選擇]+更新將)重置当前队伍和后续所有队伍记录$|^(?:選擇更新將)重置當前隊伍和後續所有隊伍記錄$")||
       !one(.75,.80,.87,.89,"^(确认|確認)$"))return {};
    const auto account=one(.75,.962,.999,.999,"^(?:特征码|特徵碼|UID)[:：]?([0-9]{8,12})$",1);
    return RecordPrompt{cancel->at,oldTotal->value.toLongLong(),target->value.toInt(),account?account->value:QString{}};
}
inline bool freshTeamAfterRecord(const ProgressView &menu,int team,qint64 total,const QString &account){
    return !account.isEmpty()&&menu.account==account&&team>0&&menu.team==team+1&&
        menu.partyScore==0&&menu.total==total;
}
enum class ReturnedProgress { Stop, RetrySame, Scored };
inline ReturnedProgress returnedProgress(const ProgressView &before,const ProgressView &after){
    if(before.account.isEmpty()||before.account!=after.account||before.stable!=after.stable||
       before.team<1||after.team<before.team||after.team>before.team+1||before.total<0||after.total<0)
        return ReturnedProgress::Stop;
    if(before==after)return ReturnedProgress::RetrySame;
    if(after.total>before.total&&after.partyScore>0&&after.total-before.total==after.partyScore&&
       (after.team==before.team+1||after.enemy!=before.enemy))
        return ReturnedProgress::Scored;
    return ReturnedProgress::Stop;
}
} // namespace okww::runtime::raid::matrix
