#pragma once
#include "matrix_screen.hpp"
#include "matrix_return.hpp"
#include "matrix_resume.hpp"
#include "seasonal_intel.hpp"
#include <functional>
#include <optional>
#include <type_traits>
#include <QLineF>

namespace okww::runtime::raid::matrix {

// Same flow for the real TaskContext and the offline Qt fixture. There is
// neither a background click loop nor a hidden simulator in the live path.
template<class Context,class Failure>
class Run {
    Context &c_;
    const Plan &plan_;
    const Directory &dir_;
    Session session_;
    Faces faces_;
    intel::Data intel_;
    qint64 score_=0;
    bool completeScore_=true;
    const QRegularExpression stable_{"稳态协议|穩態協議"},singular_{"奇点扩张|奇點擴張"};
    const QRegularExpression begin_{"^(?:开始挑战|開始挑戰|继续挑战|繼續挑戰)$"};
    const QRegularExpression go_{"^(?:⚡?1)?前往$"},confirm_{"^(?:确认|確認|确定|確定)$"};
    const QRegularExpression next_{"^(?:下一队伍|下一隊伍)$"};
    const QRegularExpression result_{"^(?:队伍得分|隊伍得分|当前总积分|當前總積分)(?:\\s*[:：]?\\s*[0-9,，]+)?$|^(?:下一队伍|下一隊伍|挑战结束|挑戰結束)$"};
    const QRegularExpression title_{"终焉矩阵|終焉矩陣|终焉矩陣"};
    const QRegularExpression list_{"角色编队|角色編隊"};

    void info(const QString &key,const QString &message){
        if(c_.info)c_.info(key,message);
    }
    [[noreturn]] static void halt(const QString &reason){throw Failure("终焉矩阵："+reason);}
    static QString tight(QString s){
        return s.normalized(QString::NormalizationForm_KC).remove(QRegularExpression("\\s+"));
    }
    template<class Lines> static QString join(const Lines &lines){
        QStringList result;
        for(const auto &line:lines)result<<line.text.trimmed();
        return result.join(' ');
    }
    QString read(double l,double t,double r,double b){
        return tight(join(c_.text(l,t,r,b)));
    }
    std::optional<QPointF> button(double l,double t,double r,double b,const QRegularExpression &re){
        std::optional<QPointF> p;
        for(const auto &line:c_.text(l,t,r,b)){
            if(!re.match(tight(line.text)).hasMatch())continue;
            if(p)return std::nullopt;
            p=line.center();
        }
        return p;
    }
    void fresh(){
        const auto before=c_.frameVersion;
        for(int i=0;i<5;++i){
            c_.execution.checkpoint();c_.refresh();
            if(c_.frameVersion>before&&supportedFrame(c_.frame))return;
            c_.sleep(.12);
        }
        halt("未取得新的 16:9 游戏画面，已停止。");
    }
    QString heading(){return read(0,0,.42,.17);}
    auto protocolWords(){
        return matrixProtocolWords(c_.text(0.,0.,1.,1.),c_.frame.cols,c_.frame.rows,[&](const QRect &area){
            return c_.textScaled(area,.78,1.6);
        });
    }
    ProtocolHeader protocolHeader(){
        if(!supportedFrame(c_.frame))return {};
        // Full-frame OCR preserves the colored protocol line that the old
        // narrow crop misses next to the left-side trim. Gate by coordinates.
        return readProtocolHeader(protocolWords(),c_.frame.cols,c_.frame.rows);
    }
    void checkDialog(){
        // Skill descriptions may mention that combo counters are not reset.
        // A reset keyword inside ordinary page text is not a modal action.
        if(matrixBlockingDialog(c_.text(0.,0.,1.,1.),c_.frame.cols,c_.frame.rows))
            halt("检测到未授权的确认或重置提示，未操作。");
    }
    void waitTitle(const QRegularExpression &re){
        for(int i=0;i<10;++i){
            fresh();
            if(heading().contains(re)){checkDialog();return;}
            c_.sleep(.25);
        }
        halt("页面没有按预期切换，未继续点击。");
    }
    bool isTeam(){
        return protocolHeader().matches(session_.stable())&&button(.70,.85,.99,.95,go_).has_value();
    }
    void waitTeam(){
        for(int i=0;i<14;++i){
            fresh();checkDialog();
            if(isTeam())return;
            c_.sleep(.33);
        }
        halt("未确认目标协议的队伍画面。");
    }
    std::optional<ProgressView> progress(bool allowIncomplete=false){
        if(!supportedFrame(c_.frame))return {};
        return readTeamProgressWithScore(protocolWords(),c_.frame.cols,c_.frame.rows,
            session_.stable(),allowIncomplete,[&](const QRect &area,double scale){
                QStringList reads;
                for(const auto &line:c_.textScaled(area,.72,scale))reads<<line.text;
                return reads;
            });
    }
    std::optional<ProgressView> stableProgress(bool allowIncomplete=false,const QString &expected={}){
        ProgressAgreement samples(expected);
        for(int i=0;i<5;++i){
            if(i){c_.sleep(.16);fresh();}
            checkDialog();
            if(const auto agreed=samples.add(progress(allowIncomplete)))return agreed;
            if(samples.conflict())hold("核实到当前账号与本次任务不一致，未继续。");
        }
        return {};
    }
    [[noreturn]] static void hold(const QString &why){halt("保留现场："+why);}
    struct SettlementNext {
        QString account;
        qint64 total, score;
        QPointF button;
        bool agrees(const SettlementNext &other)const{
            return account==other.account&&total==other.total&&score==other.score&&
                QLineF(button,other.button).length()<cappedDrift;
        }
        static constexpr double cappedDrift=16.;
    };
    std::optional<SettlementNext> settlementNext(bool finalStable=false){
        if(finalStable&&!session_.stable())return {};
        const auto lines=protocolWords();
        const int w=c_.frame.cols,h=c_.frame.rows;
        if(matrixBlockingDialog(lines,w,h)||!matrixSettlementVisible(lines,w,h,session_.stable()))return {};
        const auto total=matrixResultNumber(join(lines),true);
        auto score=matrixResultNumber(join(lines),false);
        std::optional<QPointF> next=finalStable?completedStableSettlementReturn(lines,w,h):std::nullopt;
        if(finalStable&&next&&total&&!score){
            score=isolatedStableFinalPartyScore(w,h,[&](const QRect &area,double scale){
                QStringList words;
                for(const auto &line:c_.textScaled(area,.72,scale))words<<line.text;
                return words;
            });
        }
        if(!total||!score||*score>*total)return {};
        QStringList footer;
        for(const auto &line:lines){
            const auto p=line.center();
            if(!finalStable&&p.x()>=.82*w&&p.x()<=.98*w&&p.y()>=.86*h&&p.y()<=.95*h&&
               next_.match(tight(line.text)).hasMatch()){
                if(next)return {};
                next=p;
            }
            if(p.x()>=.82*w&&p.y()>=.964*h&&p.y()<h&&
               tight(line.text).contains(QRegularExpression("^(?:特征码|特徵碼|UID)")))
                footer<<line.text;
        }
        if(!next)return {};
        QString account=isolatedMatrixAccount(footer);
        if(account.isEmpty()&&footer.size()<=1){
            const auto area=matrixAccountArea(w,h);
            auto focused=[&](double scale){
                QStringList words;
                for(const auto &line:c_.textScaled(area,.72,scale))words<<line.text;
                return isolatedMatrixAccount(words);
            };
            const auto first=focused(1.6), second=focused(2.);
            if(!first.isEmpty()&&first==second)account=first;
        }
        if(account.isEmpty())return {};
        return SettlementNext{account,*total,*score,*next};
    }
    void finishStableResult(const SettlementNext &first,const QString &knownAccount,qint64 previousTotal){
        const auto eligible=[&](const SettlementNext &read){
            return (knownAccount.isEmpty()||knownAccount==read.account)&&read.total>=previousTotal;
        };
        std::optional<SettlementNext> previous,second;
        if(eligible(first))previous=first;
        else info("矩阵结算复核",QString("首帧账号匹配=%1，累计读数 %2，出战前 %3；等待新画面。")
            .arg(knownAccount.isEmpty()||knownAccount==first.account?"是":"否").arg(first.total).arg(previousTotal));
        // Final result text can still be fading in on the first readable frame.
        // A transient read never authorizes input: require two consecutive,
        // newly captured eligible readings of this same 4/4 page and return.
        for(int i=0;i<8;++i){
            const auto frame=c_.frameVersion;
            c_.sleep(.30);fresh();checkDialog();
            const auto current=settlementNext(true);
            if(c_.frameVersion<=frame||!current||!eligible(*current)){previous.reset();continue;}
            if(previous&&previous->agrees(*current)){second=current;break;}
            previous=current;
        }
        if(!second)hold("稳态最终 4/4 的账号、累计积分或返回按钮未取得两帧一致读数，未点击返回。");
        score_=second->total;completeScore_=true;
        info("矩阵累计积分",QString::number(score_));
        info("终焉矩阵",QString("稳态协议 4/4 已完成；本队 %1 分，累计 %2 分。").arg(second->score).arg(score_));
        if(plan_.matrix.prepareOnly)return;
        c_.click(second->button,1.0);
        int gone=0;
        for(int i=0;i<8;++i){
            fresh();checkDialog();
            const auto words=protocolWords();
            if(!matrixSettlementVisible(words,c_.frame.cols,c_.frame.rows,true)){
                if(++gone>=2){info("终焉矩阵","已从稳态最终结算返回，未重新挑战。");return;}
            }else gone=0;
            c_.sleep(.22);
        }
        hold("稳态最终成绩已保存，但未确认离开结算；不会重按或重新挑战。");
    }
    // Retry only while the very same verified result/button is still visible.
    // A modal or new screen is never clicked on the strength of a stale point.
    void retrySettlementNext(const SettlementNext &original){
        int same=0;
        for(int i=0;i<12;++i){
            fresh();
            if(recordPrompt()||isTeam())return;
            checkDialog();
            if(const auto current=settlementNext();current&&original.agrees(*current)){
                if(++same>=2&&i>=3){
                    info("矩阵战后接续","仍是同一结算和积分，复核后再次点击下一队伍。");
                    c_.click(current->button,1.2);
                    return;
                }
            }else same=0;
            c_.sleep(.25);
        }
    }
    std::optional<RecordPrompt> recordPrompt(){
        return keepMatrixRecord(c_.text(0.,0.,1.,1.),c_.frame.cols,c_.frame.rows,session_.stable());
    }
    std::optional<ProgressView> keepOldRecord(QString knownAccount,int knownTeam=-1){
        auto first=recordPrompt();
        if(!first)return {};
        if(knownTeam>0&&first->team!=knownTeam)hold("覆盖提示的队伍不是本次队伍，未点击。");
        if(!knownAccount.isEmpty()&&!first->account.isEmpty()&&knownAccount!=first->account)
            hold("账号已变化，未操作覆盖提示。");
        if(knownAccount.isEmpty())knownAccount=first->account;
        fresh();
        const auto second=recordPrompt();
        if(!second||first->team!=second->team||first->originalTotal!=second->originalTotal||
           first->account!=second->account||QLineF(first->cancel,second->cancel).length()>12.)
            hold("未复核成绩确认画面，未点击。");
        c_.click(second->cancel,.8);
        for(int n=0;n<7;++n){
            fresh();
            if(const auto menu=stableProgress();menu&&freshTeamAfterRecord(*menu,first->team,first->originalTotal,knownAccount)){
                info("矩阵保留原成绩",QString("第 %1 队未覆盖，已切到第 %2 队").arg(first->team).arg(menu->team));
                return menu;
            }
            c_.sleep(.30);
        }
        hold("已取消覆盖，但未复核下一队与原积分，未开战。");
    }
    bool openMode(bool resumeOnly=false){
        fresh();
        auto header=protocolHeader();
        if(!header.title&&!heading().contains(title_)){
            // In the guide there are TWO identically labelled destinations.
            // Pair each with the immediately preceding mode title, not the first Go.
            auto lines=c_.text(.36,.12,.99,.97);
            std::sort(lines.begin(),lines.end(),[](const auto &a,const auto &b){return a.center().y()<b.center().y();});
            int group=-1;
            std::optional<QPointF> destination;
            for(const auto &line:lines){
                const auto s=tight(line.text);
                if(s.contains(stable_)&&s.contains(singular_))halt("协议名称重叠，无法确认入口。");
                if(s.contains(stable_))group=1;
                if(s.contains(singular_))group=0;
                if(group==int(session_.stable())&&go_.match(s).hasMatch()){
                    if(destination)halt("检测到多个相同协议入口。");
                    destination=line.center();
                }
            }
            if(!destination)halt("索拉指南中未找到与目标协议对应的前往按钮。");
            c_.click(*destination,1.5);
            for(int i=0;i<40;++i){
                fresh();header=protocolHeader();
                if(header.title&&header.mode!=ProtocolSeen::Unknown)break;
                c_.sleep(.5);
            }
        }
        for(int n=0;n<3&&(!header.title||header.mode==ProtocolSeen::Unknown);++n){
            c_.sleep(.23);fresh();header=protocolHeader();
        }
        if(!header.title||header.mode==ProtocolSeen::Unknown||header.mode==ProtocolSeen::Conflict)
            hold("未识别到明确的矩阵协议，未启动或重置。");
        if(!header.matches(session_.stable()))
            hold(QString("游戏当前是「%1」，保存任务是「%2」，未启动。")
                 .arg(header.mode==ProtocolSeen::Stable?"稳态协议":"奇点扩张",session_.stable()?"稳态协议":"奇点扩张"));
        checkDialog();
        if(isTeam())return true;
        const auto start=button(.45,.84,.99,.96,resumeOnly?
            QRegularExpression("^(继续挑战|繼續挑戰)$"):begin_);
        if(resumeOnly&&!start)hold("未核对到继续挑战入口，不会开始新局。");
        if(!start){
            auto completed=[&] {
                return completedStableOverview([&](double l,double t,double r,double b,double scale){
                    QStringList lines;
                    if(scale<=1.)for(const auto &line:c_.text(l,t,r,b))lines<<line.text;
                    else{
                        const QRect area(QPoint(qRound(l*c_.frame.cols),qRound(t*c_.frame.rows)),
                                         QPoint(qRound(r*c_.frame.cols)-1,qRound(b*c_.frame.rows)-1));
                        for(const auto &line:c_.textScaled(area,.72,scale))lines<<line.text;
                    }
                    return lines;
                });
            };
            if(session_.stable()&&completed()){
                fresh();checkDialog();
                if(completed()){
                    info("终焉矩阵","稳态协议已有 4/4 完成纪录，跳过本次任务；未重开或重置。");
                    return false;
                }
            }
            halt("未确认开始挑战入口，不会点击重新挑战或重置全部。");
        }
        c_.click(*start,1.);
        waitTeam();return true;
    }
    void assertList(){
        if(!heading().contains(list_))halt("角色编队页不可见。");
    }
    void showTab(int desired){
        assertList();
        if(tab(c_.frame)!=desired){
            const QRegularExpression pattern(desired==2?"^模板角色$":"^(?:角色选择|角色選擇)$");
            const auto point=button(.045,.10,.40,.17,pattern);
            if(!point)halt("未识别角色列表的目标页签。");
            c_.click(*point,.6);fresh();assertList();
            if(tab(c_.frame)!=desired)halt("无法确认本体或模板页签，未选人。");
        }
    }
    int digit(const Card &card,bool level){
        const auto box=level?rect(c_.frame,card.x+55,card.y+186,131,40):
                             rect(c_.frame,card.x+112,card.y+128,74,52);
        if(!level){
            // The lightning icon is not a digit. Keep it out of the first crop.
            const auto digitOnly=rect(c_.frame,card.x+150,card.y+140,30,39);
            const int exact=parseNumber(join(c_.textScaled(digitOnly,.78,4.)),false);
            if(exact>=0)return exact;
        }
        return parseNumber(join(c_.textScaled(box,.78,3.5)),level);
    }
    void scroll(int amount,int desired){
        c_.input.scroll(amount,QPointF(c_.frame.cols*.22,c_.frame.rows*.52));
        c_.sleep(.52);fresh();assertList();
        if(tab(c_.frame)!=desired)halt("角色列表页签在滚动时发生变化。");
    }
    template<class Use>
    bool visit(int desired,Use &&use,bool includeDepleted=false){
        showTab(desired);
        scroll(48,desired);
        for(int reset=0;reset<2;++reset){
            const auto marker=scrollMarker(c_.frame);
            if(!marker||*marker<45)break;
            scroll(36,desired);
        }
        QString previous;
        std::optional<int> previousMarker;
        int unchanged=0;
        for(int page=0;page<24;++page){
            c_.execution.checkpoint();
            const auto visible=cards(c_.frame,faces_);
            if constexpr(requires { c_.profile.dataDirectory(); }) if(qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1"&&page<5){
                evidence(c_.profile.dataDirectory(),c_.frame,session_.stable(),page+1,false);
            }
            QString stamp;
            for(const auto &card:visible){
                stamp+=card.id+":"+QString::number(card.y)+";";
                if(use(card,false))return true;
            }
            if(includeDepleted){
                const auto faint=depletedCards(c_.frame,faces_,c_.text(.040,.174,.392,.894),
                    [&](const QRect &area){return parseNumber(join(c_.textScaled(area,.78,4.)),false);});
                for(const auto &card:faint)if(use(card,true))return true;
            }
            const auto marker=scrollMarker(c_.frame);
            if(stamp==previous&&marker&&previousMarker&&std::abs(*marker-*previousMarker)<=2)++unchanged;
            else unchanged=0;
            if(unchanged>=2)break;
            previous=stamp;previousMarker=marker;scroll(-3,desired);
        }
        return false;
    }
    QStringList readFormation(const QStringList &expected={},bool verify=false){
        if(!session_.stable())return team(c_.frame,faces_);
        QStringList previous;
        int consecutive=0;
        for(int i=0;i<6;++i){
            if(i){c_.sleep(.18);fresh();}
            checkDialog();
            if(!isTeam())return {};
            const auto seen=team(c_.frame,faces_);
            if(seen.size()!=3||(verify&&!matchesTeam(seen,expected))){
                previous.clear();consecutive=0;continue;
            }
            consecutive=previous==seen?consecutive+1:1;
            previous=seen;
            if(consecutive>=2)return seen;
        }
        return {};
    }
    Scan inspect(){
        if(!isTeam())halt("队伍画面已变化。");
        Scan scan;scan.stable=session_.stable();
        scan.resisted=resistances(read(.44,.06,.70,.21));
        if(scan.resisted.isEmpty()&&intel_.active()){
            const auto title=read(.36,.03,.98,.38);
            const int protocol=session_.stable()?1:2;
            const auto prefix=QString::number(protocol)+"/";
            QSet<int> shownRounds;
            static const QRegularExpression roundPattern("第\\s*([1-9][0-9]?)\\s*[轮輪]");
            auto matches=roundPattern.globalMatch(title);
            while(matches.hasNext())shownRounds.insert(matches.next().captured(1).toInt());
            std::optional<QSet<int>> fallback;
            if(shownRounds.size()==1)fallback=intel_.confirmedHigh(intel::key(protocol,*shownRounds.constBegin()));
            if(shownRounds.isEmpty()){
                QSet<int> identified;
                bool ambiguous=false;
                for(auto it=intel_.rows.cbegin();it!=intel_.rows.cend();++it)if(it.key().startsWith(prefix))
                    for(const auto &foe:it.value())if(foe.name.size()>=3&&title.contains(tight(foe.name))){
                        identified.insert(foe.id);
                        if(!foe.known||(fallback&&*fallback!=foe.resisted))ambiguous=true;
                        else fallback=foe.resisted;
                    }
                if(ambiguous||identified.size()!=1)fallback.reset();
            }
            if(fallback){
                scan.resisted=*fallback;
                info("矩阵敌人资料","画面未读到明确抗性，采用本期关卡资料");
            }
        }
        const auto shown=readFormation();
        if(shown.size()!=3)halt("未能核实当前队伍。为保留现有配置，请先选空队。");
        bool gap=false;
        const auto known=session_.pending();
        for(const auto &id:shown){
            if(id.isEmpty()){gap=true;continue;}
            if(gap||!known.contains(id)||scan.existing.contains(id))
                halt("已有编队不完整或不在当前计划，未覆盖。");
            scan.existing<<id;
        }
        c_.clickRelative(1535./2560.,1008./1440.,.85);waitTitle(list_);
        const auto pendingIds=session_.pending();
        QSet<QString> seen;
        visit(0,[&](const Card &card,bool depleted){
            if(!pendingIds.contains(card.id))return false;
            const int left=depleted?0:digit(card,false);
            const int level=left==0?-1:digit(card,true);
            if(qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1")
                info("矩阵读数",QString("%1：疲劳 %2 / 等级 %3").arg(card.id).arg(left).arg(level));
            scan.observe(card.id,left,level);
            if(left==0||(left>0&&(level>0||plan_.matrix.templates.contains(card.id))))seen.insert(card.id);
            return seen.size()==pendingIds.size();
        },true);
        scan.frame=c_.frameVersion;
        int zero=0;
        for(const auto &role:scan.roles)if(role.left==0&&!role.conflict)++zero;
        info("矩阵疲劳",QString("本轮已确认 %1 / %2 人，其中 %3 人已耗尽").arg(seen.size()).arg(pendingIds.size()).arg(zero));
        return scan;
    }
    void select(const Pick &pick,const Scan &scan){
        for(const auto &id:pick.ids){
            bool sawRole=false;
            const bool trial=pick.asTemplates.contains(id);
            const auto expected=scan.roles.value(id);
            const bool selected=visit(trial?2:0,[&](const Card &card,bool){
                if(card.id!=id)return false;
                sawRole=true;
                const int left=digit(card,false),level=digit(card,true);
                // A scrolled card may show its portrait but clip the level label.
                // Look for a fully readable occurrence; keep both checks mandatory.
                if(left<=0||left!=expected.left||level!=(trial?90:expected.level))
                    return false;
                c_.clickRelative((card.x+90.)/2560.,(card.y+106.)/1440.,.55);
                fresh();assertList();
                if(tab(c_.frame)!=(trial?2:0))halt("选人页签发生变化。");
                const auto detail=read(.415,.10,.62,.16);
                if(!detail.isEmpty()&&Faces::atlasId(dir_,detail,true)!=id)halt("角色详情与目标角色不符。");
                return true;
            });
            if(!selected&&sawRole)halt(dir_.display.value(id)+" 的等级或剩余次数未通过复核，未点选。");
            if(!selected)halt("未找到"+dir_.display.value(id)+(trial?"的 90 级模板。":"的本体卡。"));
        }
        assertList();checkDialog();
        const auto confirm=button(.75,.85,.99,.97,confirm_);
        if(!confirm)halt("未识别编队确认按钮。");
        c_.click(*confirm,.85);waitTeam();
        if(!matchesTeam(readFormation(pick.ids,true),pick.ids))hold("已编队的人物或顺序无法确认，未开始挑战。");
    }
    Titles titles(){
        Titles names;
        for(int i=0;i<4;++i){
            const double midpoint=(382.+624.*i)/2560.;
            names[i]=read(midpoint-.115,.37,midpoint+.115,.43);
        }
        return names;
    }
    int equipped(){
        int selected=0;
        for(const auto &line:c_.text(.02,.15,.99,.24)){
            if(!tight(line.text).contains(QRegularExpression("已选择|已選擇")))continue;
            const double x=line.center().x()/c_.frame.cols;
            const int n=qRound((x*2560.-382.)/624.);
            if(selected||n<0||n>3||std::abs(x*2560.-382.-624.*n)>302)return -1;
            selected=n+1;
        }
        return selected;
    }
    void circuit(const Pick &pick){
        if(!isTeam())halt("回路选择前队伍界面已变化。");
        c_.clickRelative(2232./2560.,1008./1440.,.85);
        waitTitle(QRegularExpression("增幅回路"));
        const auto labels=titles();
        const auto targetCard=target(plan_,pick.team,pick.round,labels);
        if(!targetCard.slot)halt("回路名称不匹配或识别不完整。请核对本期卡名或按位置配置。");
        if(!plan_.circuitName(pick.team,pick.round).isEmpty()){
            c_.sleep(.22);fresh();
            if(!heading().contains("增幅回路")||titles()!=labels)halt("两次读取的回路卡名不一致。");
        }
        if(targetCard.expired)info("矩阵回路","已完整读取四张新卡，原卡名不再匹配，使用默认位置。");
        const int current=equipped();
        bool keep=false;
        const auto chosen=tryCards(targetCard.slot,plan_.matrix.fallback,[&](int slot){
            if(current<0||!heading().contains("增幅回路"))return Evidence::Unknown;
            checkDialog();
            const auto before=pending(c_.frame);
            if(before<0)return Evidence::Unknown;
            if(current==slot){keep=true;return Evidence::Selected;}
            if(before==slot)return Evidence::Selected;
            c_.clickRelative((382.+624.*(slot-1))/2560.,.55,.77);
            for(int check=0;check<2;++check){
                fresh();
                if(!heading().contains("增幅回路"))return Evidence::Unknown;
                checkDialog();
                const int after=pending(c_.frame);
                if(after==slot)return Evidence::Selected;
                if(after<0||after!=before||equipped()!=current||titles()!=labels)return Evidence::Unknown;
                c_.sleep(.30);
            }
            // Without matching card names on fresh frames, lack of visual
            // response cannot establish that the click was actually rejected.
            if(std::any_of(labels.begin(),labels.end(),[](const auto &s){return s.isEmpty();}))return Evidence::Unknown;
            info("矩阵回路",QString("第 %1 张未选中").arg(slot));
            return Evidence::Rejected;
        });
        if(!chosen.confirmed)halt("无法确认回路选择，未进入战斗。");
        if(keep)c_.key("esc",.8);
        else{
            const auto confirm=button(.75,.85,.99,.95,confirm_);
            if(!confirm||pending(c_.frame)!=chosen.slot)halt("回路状态或确认按钮不明确。");
            c_.click(*confirm,.85);
        }
        waitTeam();
        info("矩阵回路",QString("%1 · 第 %2 张 %3").arg(pick.detail()).arg(chosen.slot).arg(labels[chosen.slot-1]));
    }
    struct LaunchEvidence {
        std::optional<ProgressView> progress;
        QPointF button;
    };
    LaunchEvidence confirmLaunch(const Pick &pick,const std::optional<ProgressView> &baseline,
                                 const QString &account,bool requireProgress){
        // Re-check portraits, circuit, progress and button on the same frames.
        // A frame with incomplete evidence never authorizes an input.
        std::optional<ProgressView> anchor;
        bool sawProgress=false;
        int streak=0;
        std::optional<ProgressView> previous;
        QPointF previousButton;
        QString why="未识别到正确协议的编队页或「前往」按钮";
        const int samples=session_.stable()?10:5;
        int gap=0;
        for(int i=0;i<samples;++i){
            if(i)c_.sleep(.18);
            fresh();checkDialog();
            const auto seen=progress();
            if(seen){
                sawProgress=true;
                if((!account.isEmpty()&&seen->account!=account)||(baseline&&seen->account!=baseline->account)||
                   (anchor&&seen->account!=anchor->account))
                    hold("出战前账号与本次任务不一致，未点击前往。");
                if(seen->partyScore!=0)
                    hold("当前队伍已有成绩，未点击前往，也未覆盖成绩。");
                const auto sameSlot=[&](const ProgressView &v){
                    return seen->team==v.team&&seen->enemy==v.enemy&&seen->total==v.total&&seen->stable==v.stable;
                };
                if((baseline&&!sameSlot(*baseline))||(anchor&&!sameSlot(*anchor)))
                    hold("出战前队号、敌人或累计积分与编队前不一致，未点击前往。");
                anchor=seen;
            }
            const auto go=protocolHeader().matches(session_.stable())?button(.70,.85,.99,.95,go_):std::nullopt;
            const auto roster=go?team(c_.frame,faces_):QStringList{};
            if(!go)why="未识别到正确协议的编队页或「前往」按钮";
            else if(!matchesTeam(roster,pick.ids))why="角色头像未确认与方案及顺序一致";
            else if(!filled(c_.frame))why="未确认已装备增幅回路";
            else if(!seen&&(requireProgress||sawProgress))why="未复核同账号的未出战队伍";
            else{
                streak=streak&&previous==seen&&QLineF(previousButton,*go).length()<16.?streak+1:1;
                previous=seen;previousButton=*go;gap=0;
                if(streak>=2&&(seen||i==samples-1)){
                    if(i>1)info("矩阵出战复核","短暂识别不稳后已复核队伍、回路和前往按钮。");
                    return LaunchEvidence{seen,*go};
                }
                why="出战证据未连续一致";
                continue;
            }
            // One frame with an unavailable portrait or score is not a changed lineup.
            // Never approve from that frame: the click still requires fresh, complete
            // matching evidence, and any known wrong slot discards the first sample.
            if(session_.stable()&&streak&&go&&filled(c_.frame)&&
               (roster.isEmpty()||(matchesTeam(roster,pick.ids)&&!seen))&&++gap==1)continue;
            streak=0;gap=0;
        }
        hold(why+"，未点击前往。");
    }
    void capture(bool result,bool pendingResult=false){
        if(!plan_.matrix.capture)return;
        const auto path=evidence(c_.runtimeDataDir,c_.frame,session_.stable(),session_.rounds()+(!result||pendingResult?1:0),result);
        info("矩阵截图",path.isEmpty()?"写入失败，未保存":path);
    }
  public:
    Run(Context &context,const Plan &plan,const Directory &dir,const QJsonObject &settings,intel::Data data={})
        :c_(context),plan_(plan),dir_(dir),session_(plan,dir,settings),intel_(std::move(data)){}
    template<class Open,class Combat>
    void run(Open &&open,Combat &&combat,const QString &atlas=Faces::directory(),
             std::function<bool()> reopen={},int retries=1,QString resumedAccount={},qint64 resumedTotal=-1){
        fresh();
        if(const auto final=settlementNext(true)){
            finishStableResult(*final,resumedAccount,resumedTotal);
            return;
        }
        if(session_.pending().isEmpty())halt("请先保存队伍，或在「自动矩阵」开启自动补队。");
        if(faces_.load(dir_,atlas,true,true,session_.stable())<3)halt("没有可验证的角色头像。请在设置中更新角色图鉴。");
        const auto kept=resumedAccount.isEmpty()?keepOldRecord({}):std::nullopt;
        QString account=kept?kept->account:QString{};
        if(!kept){
            if(const auto pending=settlementNext()){
                if(!resumedAccount.isEmpty()&&(pending->account!=resumedAccount||pending->total<resumedTotal))
                    hold("接续结算的账号或累计成绩不符，未点击。");
                c_.sleep(.20);fresh();checkDialog();
                const auto second=settlementNext();
                if(!second||!pending->agrees(*second))hold("结算画面未复核，未点击。");
                c_.click(second->button,1.2);
                retrySettlementNext(*second);
                const auto menu=stableProgress(false,pending->account);
                if(!menu||menu->partyScore!=0||menu->total<pending->total)
                    hold("结算后未核对到同账号下一支未出战的队伍；保留成绩，未重打。");
                account=menu->account;score_=menu->total;
                info("矩阵战后接续",QString("已从结算接到第 %1 队，累计 %2 分").arg(menu->team).arg(menu->total));
            }else{
                if(!resumedAccount.isEmpty())hold("接续后未核对到同账号结算，未重新开始。");
                const auto lines=protocolWords();
                const auto h=readProtocolHeader(lines,c_.frame.cols,c_.frame.rows);
                if(h.mode!=ProtocolSeen::Unknown&&h.mode!=ProtocolSeen::Conflict&&
                   matrixSettlementVisible(lines,c_.frame.cols,c_.frame.rows,h.mode==ProtocolSeen::Stable))
                    hold("仍在结算页，但目标协议、成绩或下一队伍尚未核对，未离开结算。");
                if(!open())halt("未能打开终焉矩阵入口。");
                if(!openMode())return;
            }
        }
        int attempts=0;
        std::optional<ProgressView> retryReference;
        auto reenter=[&](const ProgressView &observed){
            if(!reopen||attempts>=retries)hold("退出重进次数已到上限。");
            ++attempts;
            info("终焉矩阵","已核对同账号副本菜单，退出后只从继续挑战返回，不重开或重置。");
            bool opened=false;
            try{opened=reopen()&&openMode(true);}catch(const Failure &){opened=false;}
            if(!opened)hold("无法从安全出口重新进入当前进度。");
            const auto confirmed=stableProgress(false,observed.account);
            if(!confirmed)hold("退出重进后仍未得到两张一致的队伍画面，未继续。");
            return *confirmed;
        };
        while(true){
            const auto menu=stableProgress(true,account);
            if(!account.isEmpty()&&!menu)hold("下一队画面未取得两次一致的读数，未使用上一次成绩或编队。");
            if(menu&&menu->partyScore>0){
                // This is the recorded team, not an empty next slot. Go would
                // replay it and require overwriting the current and later records.
                const auto forward=reenter(*menu);
                if(!freshTeamAfterRecord(forward,menu->team,menu->total,menu->account))
                    hold(QString("第 %1 队已有成绩。已尝试继续当前进度，游戏未切到空的第 %2 队；未重打。").arg(menu->team).arg(menu->team+1));
                account=forward.account;
                continue;
            }
            const auto scan=inspect();
            const auto pick=session_.next(scan);
            if(!pick.ready()){
                assertList();c_.key("esc",.7);
                if(pick.status==Pick::Exhausted||pick.status==Pick::Limit){info("终焉矩阵",pick.detail());return;}
                if(!scan.existing.isEmpty())halt("已有编队未匹配可用的已保存方案，未覆盖。");
                halt(pick.detail());
            }
            info("矩阵选队",pick.detail()+" · "+pick.ids.join(" / "));
            if(scan.existing.isEmpty())select(pick,scan);
            else{
                assertList();c_.key("esc",.75);waitTeam();
                if(!matchesTeam(readFormation(pick.ids,true),pick.ids))hold("已有编队无法再次确认，未覆盖。");
                info("矩阵选队","已复核并沿用同一支已保存的队伍");
            }
            circuit(pick);
            const auto launch=confirmLaunch(pick,menu,account,
                menu.has_value()||!account.isEmpty()||(reopen&&!scan.existing.isEmpty()));
            const auto &before=launch.progress;
            if(before)account=before->account;
            if(retryReference&&(!before||returnedProgress(*retryReference,*before)!=ReturnedProgress::RetrySame))
                hold("重进后进度已变，未重复开打。");
            retryReference.reset();
            capture(false);
            if(plan_.matrix.prepareOnly){info("终焉矩阵","已完成下一队编队与回路配置，未开打。");return;}
            if(before)PrestartWitness::record(c_.runtimeDataDir,*before);
            c_.click(launch.button,1.5);fresh();checkDialog();
            if(isTeam())halt("挑战尚未进入，未触发战斗。");
            quint64 checked=0;
            int consecutive=0;
            std::optional<ProgressView> lastProgress;
            auto caughtUp=[&]{
                if(!before||c_.frameVersion<=checked)return consecutive>=2;
                checked=c_.frameVersion;
                const auto visible=progress();
                if(!visible||returnedProgress(*before,*visible)!=ReturnedProgress::Scored){
                    consecutive=0;lastProgress.reset();return false;
                }
                consecutive=lastProgress&&*lastProgress==*visible?consecutive+1:1;
                lastProgress=visible;
                return consecutive>=2;
            };
            const auto marker=[&]{
                if constexpr(std::is_invocable_v<Combat,const QRegularExpression &,std::function<bool()>>)
                    return combat(result_,std::function<bool()>(caughtUp));
                else return combat(result_);
            }();
            auto after=marker.isEmpty()?stableProgress(true):std::nullopt;
            bool returned=before&&after&&returnedProgress(*before,*after)==ReturnedProgress::Scored;
            if(marker.isEmpty()&&!returned){
                if(!before||!after||before->account!=after->account||!reopen)
                    hold("未确认结算或账号，无法安全退出重进。");
                const auto observed=*after;
                after=reenter(observed);
                returned=returnedProgress(*before,*after)==ReturnedProgress::Scored;
                if(!returned){
                    if(returnedProgress(*before,*after)!=ReturnedProgress::RetrySame)
                        hold("重进后仍无法确认结算，未计次或重新挑战。");
                    retryReference=*before;
                    continue;
                }
            }
            const auto summary=join(c_.text(0.,0.,1.,1.));
            std::optional<qint64> verifiedMenuTotal;
            if(returned){
                if(!session_.settleVerified(scan,pick,c_.frameVersion))hold("积分已变化但无法核对本队，未重复计次。");
                info("矩阵战后接续","同账号积分和敌方进度已推进，已补记本队成绩。");
            }else{
                capture(true,true);
                if(const auto final=settlementNext(true)){
                    if(!session_.settleVerified(scan,pick,c_.frameVersion))hold("稳态最终结算已读到，但本队记账未复核。");
                    info("矩阵已出战队伍",QString::number(session_.rounds()));
                    finishStableResult(*final,before?before->account:account,before?before->total:score_);
                    return;
                }
                const auto next=button(.55,.85,.99,.96,next_);
                if(next){
                    const auto guard=before?settlementNext():std::nullopt;
                    if(guard&&guard->account!=before->account)hold("结算账号与出战前不一致，未点击。");
                    c_.click(*next,1.2);fresh();
                    if(guard)retrySettlementNext(*guard);
                    if(const auto keep=keepOldRecord(account,before?before->team:-1)){
                        session_.skipRetainedRecord(pick);
                        score_=keep->total;completeScore_=true;
                        info("矩阵累计积分",QString::number(score_));
                        account=keep->account;attempts=0;
                        if(session_.rosterComplete())break;
                        continue;
                    }
                }
                if(!session_.settle(scan,pick,c_.frameVersion,summary))hold("未确认结算，未计次。");
                if(!next&&!session_.capped()&&!session_.rosterComplete()&&!tight(summary).contains(QRegularExpression("挑战结束|挑戰結束"))){
                    // Keep the score evidence, but do not guess a navigation target.
                    info("矩阵已出战队伍",QString::number(session_.rounds()));
                    halt("未找到下一队伍，保留当前结算页面。");
                }
                if(next){
                    if(before){
                        // Re-read the authoritative lineup before scanning
                        // fatigue. A new round may add bonus points, but it may
                        // not alter account/protocol, move backwards or reuse
                        // the team that just finished.
                        const auto committed=matrixResultNumber(summary,true).value_or(before->total);
                        bool advanced=false;
                        for(int i=0;i<8;++i){
                            fresh();checkDialog();
                            if(const auto ready=stableProgress(false,before->account);ready&&nextAfterMatrixSettlement(*before,*ready,committed)){
                                info("矩阵战后接续",QString("第 %1 队已结算；已复核第 %2 队未出战，累计 %3 分")
                                    .arg(before->team).arg(ready->team).arg(ready->total));
                                verifiedMenuTotal=ready->total;advanced=true;break;
                            }
                            c_.sleep(.30);
                        }
                        if(!advanced)hold("已结算，但未核对到同账号下一支未出战的队伍；保留成绩，未重打。");
                    }else waitTeam();
                }
            }
            attempts=0;
            if(returned)capture(true);
            if(returned){score_=after->total;completeScore_=true;}
            else if(verifiedMenuTotal){score_=*verifiedMenuTotal;completeScore_=true;}
            else if(const auto total=matrixResultNumber(summary,true)){score_=*total;completeScore_=true;}
            else if(const auto points=matrixResultNumber(summary,false))score_+=*points;
            else completeScore_=false;
            info("矩阵已出战队伍",QString::number(session_.rounds()));
            info("矩阵累计积分",completeScore_?QString::number(score_):QString("未完整识别"));
            if(session_.capped()||session_.rosterComplete())break;
            if(returned){
                // The game can retain the previous formation after returning.
                // Never re-enter it as the next squad just because Go is visible.
                if(matchesTeam(team(c_.frame,faces_),pick.ids)){
                    const auto reopened=reenter(*after);
                    if(reopened.total!=after->total||matchesTeam(team(c_.frame,faces_),pick.ids))
                        hold("已保留本队成绩，但未核对到下一队，未重打。");
                }
                continue;
            }
            if(tight(summary).contains(QRegularExpression("挑战结束|挑戰結束")))break;
        }
        info("终焉矩阵",QString("已确认 %1 队结算").arg(session_.rounds()));
    }
};
} // namespace okww::runtime::raid::matrix

