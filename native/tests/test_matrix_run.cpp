#include "runtime/matrix_run.hpp"
#include "runtime/endgame_policy.hpp"
#include <QtTest>
#include <stdexcept>

using namespace okww::runtime::raid;
using namespace okww::runtime::raid::matrix;
namespace {
struct Stop : std::runtime_error {
    explicit Stop(const QString &reason):std::runtime_error(reason.toStdString()){}
};
struct Word {
    QString text;
    QPointF point;
    QPointF center()const{return point;}
};
struct Replay {
    // A scripted screen, never a game client: real image matching + fake OCR,
    // fake clicks and an inert combat callback. The production flow is reused.
    enum View {Guide,Main,Team,List,Circuits,Arena,Result} view=Guide;
    struct {void checkpoint(){}} execution;
    struct {void scroll(int,QPointF){}} input;
    QTemporaryDir sandbox;
    QString runtimeDataDir=sandbox.path();
    Directory roster;
    QJsonObject settings{{matrixProtocolKey,false},{"Team List","P0,P1,P2;P3,P4,P2;P5,P6,P7"}};
    std::function<void(QString,QString)> info;
    QMap<QString,QString> messages;
    std::array<cv::Mat,8> heads;
    std::array<int,8> fatigue{1,1,2,1,1,1,1,1},levels{90,60,90,90,90,90,90,90};
    QList<int> picked,trials,attempts,equipped;
    QList<QList<int>> played;
    bool stable=false,changedMode=false,stale=false,noScore=false,ambiguous=false;
    bool unread=false,deplete=false,guideWrong=false,wrongTeam=false,noNext=false,danger=false;
    bool finishedOverview=false,progressMissing=false,clippedTitle=false;int progress=4,beginClicks=0;
    int tabId=0,selected=0,blocked=0,entered=0,navigate=0,width=1280;
    QString detail;
    int recoveryCase=-1, reopenCount=0;
    QString account="123456789",enemy="达妮娅";
    int total=7725,partyScore=0,teamIndex=3;
    bool verifiedHandoff=false, afterResultAccountChanges=false;
    int ignoreNext=0,nextClicks=0;
    int finalProgress=0,finalBacks=0,resultFrames=0,finalReadFault=0;
    int preflightFault=0,preflightFrame=0;
    bool preflight=false;
    quint64 frameVersion=0;
    cv::Mat frame;
    QString profile()const{return (stable!=changedMode)?"稳态协议":"奇点扩张";}
    bool init(){
        if(!sandbox.isValid()||!QDir(sandbox.path()).mkpath("images"))return false;
        QJsonArray labels,index;
        const QString url="https://api-v2.encore.moe/api/zh-Hans/character";
        for(int i=0;i<8;++i){
            const QString id="P"+QString::number(i);
            labels<<QJsonObject{{"id",id},{"name",id},{"role",i==0||i==3||i==5?0:i==2||i==7?2:1},{"element",i==0?2:1}};
            cv::Mat pattern(18,18,CV_8UC3);
            cv::RNG rng(10001+i*173);rng.fill(pattern,cv::RNG::UNIFORM,5,246);
            cv::resize(pattern,heads[i],{180,180},0,0,cv::INTER_LINEAR);
            std::vector<uchar> encoded;
            if(!cv::imencode(".png",heads[i],encoded))return false;
            const auto bytes=QByteArray(reinterpret_cast<const char*>(encoded.data()),qsizetype(encoded.size()));
            const auto hash=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
            QFile picture(runtimeDataDir+"/images/"+hash+".asset");
            if(!picture.open(QIODevice::WriteOnly)||picture.write(bytes)!=bytes.size())return false;
            index<<QJsonObject{{"id",2000+i},{"name",id},{"source",url+"/"+QString::number(2000+i)+"?v=Live"},
                               {"checked",1},{"faceHash",hash}};
        }
        roster=Directory(labels);
        QFile manifest(runtimeDataDir+"/index.json");
        if(!manifest.open(QIODevice::WriteOnly))return false;
        manifest.write(QJsonDocument(QJsonObject{{"schema",1},{"source",url+"?v=Live"},{"entries",index}}).toJson());
        info=[this](QString k,QString v){
            messages[k]=v;
            if(k=="矩阵回路"&&view==Team&&preflightFault&&played.size()==1){preflight=true;preflightFrame=0;}
        };
        return true;
    }
    void refresh(){
        if(!stale){++frameVersion;if(view==Result)++resultFrames;}
        frame=cv::Mat(width*9/16,width,CV_8UC3,cv::Scalar::all(32));
        auto portrait=[&](int id,int x,int y,int d){
            auto target=part(frame,x,y,d,d);cv::resize(heads[id],target,target.size(),0,0,cv::INTER_AREA);
        };
        if(view==List){
            part(frame,tabId?720:164,178,222,40).setTo(cv::Scalar::all(246));
            for(int i=0;i<8;++i){
                const int x=142+(i%4)*212,y=270+254*(i/4);
                portrait(i,x,y,180);
                part(frame,x,y+180,180,4).setTo(cv::Scalar::all(248));
            }
        }
        if(view==Team){
            if(preflight)++preflightFrame;
            for(int j=0;j<picked.size();++j){
                const int x=std::array<int,3>{1535,1708,1883}[j]-74;
                portrait(wrongTeam||(preflight&&preflightFault==2&&j==1)?7:picked[j],x,934,148);
                if(preflight&&preflightFault==1&&preflightFrame==2&&j==1)
                    part(frame,x,934,148,148).setTo(cv::Scalar::all(210));
            }
            if(selected&&!(preflight&&preflightFault==3))part(frame,2185,960,95,98).setTo(cv::Scalar::all(248));
        }
        if(view==Circuits&&selected){
            part(frame,85+624*(selected-1),405,6,581).setTo(cv::Scalar::all(252));
            if(ambiguous)part(frame,85+624*(selected%4),405,6,581).setTo(cv::Scalar::all(252));
        }
    }
    QList<Word> text(double l,double t,double r,double b){
        QList<Word> words;
        auto add=[&](QString s,double x,double y){
            if(x>=l&&x<=r&&y>=t&&y<=b)words.append({s,QPointF(x*frame.cols,y*frame.rows)});
        };
        if(view==Guide){
            add("周期挑战",.10,.06);add("稳态协议",.58,.24);add("前往",.88,.39);
            if(!guideWrong){add("奇点扩张",.58,.61);add("前往",.88,.82);}
        }
        if(view==Team||view==Main){
            if(clippedTitle){
                add("终焉矩阵",.08,.062);
                if(l==0.&&t==0.&&r==1.&&b==1.)add("试"+profile(),.123,.123);
            }else add("终焉矩阵 "+profile(),.15,.06);
            if(view==Main){
                if(finishedOverview){
                    add("重置全部",.62,.90);add("重新挑战",.87,.90);
                    if(!progressMissing)add("当前进度",.08,.681);
                    add("当前累计积分",.18,.51);add("挑战记录",.88,.174);
                    if(danger)add("重置全部",.42,.50);
                }else add(reopenCount?"继续挑战":"开始挑战",.87,.90);
            }
            if(view==Team){
                add("前往",.87,.90);add("热熔抗性",.53,.13);
                if(recoveryCase>=0||verifiedHandoff){
                    add("终焉矩阵",.08,.06);add(profile(),.12,.122);
                    add("Lv.100 "+enemy,.52,.134);
                    add("总积分",.08,.288);add(QString::number(total),.09,.327);
                    add("当前队伍得分",.10,.371);add(QString::number(preflight&&preflightFault==4?100:partyScore),.09,.411);
                    add("角色编队",.48,.598);add(QString("(%1]").arg(teamIndex,2,10,QChar('0')),.50,.70);add("特征码："+account,.93,.987);
                }
                if(danger)add("重置全部",.42,.50);
            }
        }
        if(view==List){
            add("角色编队",.12,.06);add("角色选择",.11,.136);add("模板角色",.32,.136);
            add("确认",.865,.91);if(!detail.isEmpty())add(detail,.49,.13);
        }
        if(view==Circuits){
            add("增幅回路",.10,.07);add("确认",.865,.91);
            const QStringList titles{"通用强化","异象强化","谐度破坏","基础伤害"};
            for(int i=0;i<4;++i)if(!unread||i!=1)add(titles[i],(382.+624.*i)/2560.,.40);
        }
        if(view==Result&&!noScore){
            if(verifiedHandoff){
                add("终焉矩阵",.08,.06);add(profile(),.12,.122);
                const bool badTotal=finalReadFault==1&&resultFrames<=2;
                const bool wrongAccount=finalReadFault==2||(finalReadFault==3&&resultFrames<=2);
                add("队伍得分",.08,.22);add("100",.09,.28);
                add("当前总积分",.10,.352);add(QString::number(badTotal?total/10:total+100),.28,.352);
                add("挑战进度",.10,.40);add("返回",.71,.90);
                add("特征码："+(wrongAccount?QStringLiteral("987654321"):account),.93,.987);
            }else add("当前总积分 "+QString::number(played.size()*100),.20,.38);
            if(finalProgress){
                add(QString("%1/4").arg(finalProgress),.292,.404);
                add("重新挑战",.89,.90);
            }else if(!noNext)add("下一队伍",.87,.90);
        }
        return words;
    }
    QList<Word> textScaled(QRect box,double,double){
        if((view==Main||view==Team||view==Result)&&box.center().x()<frame.cols*.16&&box.center().y()<frame.rows*.17)
            return {{profile(),QPointF(box.center())}};
        if(view==Main&&finishedOverview)
            return {{QString("%1/4").arg(progress),QPointF(box.center())}};
        const double x=box.center().x()*2560./frame.cols,y=box.center().y()*1440./frame.rows;
        const int row=y>=500?1:0,col=qRound((x-142.-125.)/212.);
        const int id=4*row+col;
        if(col<0||col>=4)throw Stop("invalid card coordinates");
        const bool isLevel=y-(270.+254.*row)>180;
        const auto s=isLevel?QString("Lv.%1").arg(tabId?90:levels[id]):QString::number(fatigue[id]);
        return {{s,{}}};
    }
    void sleep(double){}
    void key(QString k,double){
        if(k!="esc"||(view!=List&&view!=Circuits))throw Stop("unexpected key");
        view=Team;
    }
    void clickRelative(double x,double y,double){
        if(view==Team&&x<.70&&y<.8){view=List;tabId=0;detail.clear();return;}
        if(view==Team&&x>.80&&y<.8){view=Circuits;return;}
        if(view==List){
            const int id=qRound((x*2560-232.)/212.)+(y*1440>500?4:0);
            if(id<0||id>=8||picked.size()>=3)throw Stop("unexpected role click");
            picked<<id;
            if(tabId)trials<<id;
            detail="P"+QString::number(id);
            return;
        }
        if(view==Circuits){
            const int id=qRound((x*2560.-382.)/624.)+1;
            attempts<<id;
            if(id!=blocked)selected=id;
            return;
        }
        throw Stop("unexpected coordinate click");
    }
    void click(QPointF p,double){
        const double x=p.x()/frame.cols,y=p.y()/frame.rows;
        if(view==Guide){
            if((y<.50)!=stable)throw Stop("wrong protocol");
            ++navigate;view=Main;return;
        }
        if(view==Main){++beginClicks;view=Team;return;}
        if(view==List){
            if(y<.20){tabId=x<.2?0:2;return;}
            if(picked.size()!=3)throw Stop("incomplete team");
            view=Team;return;
        }
        if(view==Circuits&&selected){equipped<<selected;view=Team;return;}
        if(view==Team&&y>.85&&picked.size()==3&&selected){
            preflight=false;++entered;view=Arena;return;
        }
        if(view==Result){
            if(finalProgress){
                if(x>=.80)throw Stop("clicked Rechallenge on final result");
                ++finalBacks;view=Main;finishedOverview=true;return;
            }
            ++nextClicks;
            if(ignoreNext-->0)return;
            for(const int id:picked)--fatigue[id];
            if(deplete)fatigue[0]=0;
            if(verifiedHandoff){
                ++teamIndex;total+=100+(teamIndex==6?400:0);
                if(afterResultAccountChanges)account="987654321";
            }
            selected=0;picked.clear();view=Team;return;
        }
        throw Stop("unexpected button click");
    }
    QString run(const Plan &plan){
        settings[matrixProtocolKey]=stable;
        Run<Replay,Stop> flow(*this,plan,roster,settings);
        try{
            flow.run([]{return true;},[&](const QRegularExpression &){
                if(view!=Arena)throw Stop("not in arena");
                played<<picked;
                if(recoveryCase>=0){
                    view=Team;
                    if(recoveryCase==0||(recoveryCase==1&&entered==2)||recoveryCase==3){
                        enemy="无冠者";partyScore=recoveryCase==3?5999:5539;total=13264;
                    }
                    refresh();return QString{};
                }
                view=Result;refresh();
                return noScore?QString{}:QString("当前总积分");
            },runtimeDataDir,recoveryCase<0?std::function<bool()>{}:std::function<bool()>([&]{
                ++reopenCount;
                if(recoveryCase==2)account="987654321";
                view=Guide;refresh();return true;
            }));
        }catch(const Stop &e){return QString::fromUtf8(e.what());}
        return {};
    }
};
}
class MatrixRunTests final:public QObject {
    Q_OBJECT
  private slots:
    void protocolUsesFullFrameWhenCroppedTitleDropsColorLine(){
        for(int test=0;test<4;++test){
            Replay r;QVERIFY(r.init());r.view=Replay::Team;r.stable=(test&1)!=0;r.clippedTitle=true;r.changedMode=test>=2;
            Plan plan("MatrixTask");plan.matrix.prepareOnly=true;
            auto issue=r.run(plan);
            QVERIFY2(issue.isEmpty()==(test<2),qPrintable(issue));
            if(test>=2)QVERIFY(issue.contains("保存任务"));
            QCOMPARE(r.entered,0);
            QCOMPARE(r.navigate,0);
            QCOMPARE(r.beginClicks,0);
        }
    }
    void matrixProtocolUsesExactSeparateCropWithoutOverridingConflict(){
        const QList<Word> full{{"终焉矩阵",{.085,.06}},{"奇点扩张玩法",{.115,.123}}};
        const QList<Word> exact{{"奇点扩张",{.105,.121}}};
        auto read=[&](const QList<Word> &f,const QList<Word> &r){
            auto scale=[](QList<Word> items){
                for(auto &w:items)w.point=QPointF(w.point.x()*1920.,w.point.y()*1080.);
                return items;
            };
            return readProtocolHeader(matrixProtocolWords(scale(f),1920,1080,[&](const QRect &){return scale(r);}),1920,1080);
        };
        QVERIFY(read(full,exact).matches(false));
        QVERIFY(!read(full,{{"奇点扩张提示",{.105,.121}}}).matches(false));
        auto wrong=full;wrong<<Word{"稳态协议",{.12,.13}};
        QVERIFY(read(wrong,exact).mode==ProtocolSeen::Conflict);
        auto noTitle=full;noTitle.removeFirst();
        QVERIFY(!read(noTitle,exact).matches(false));
    }
    void conflictingOrMisplacedProtocolNeverAuthorizes(){
        const QList<Word> both{{"终焉矩阵",{.09,.063}},{"试奇点扩张",{.13,.12}},{"稳态协议",{.22,.125}}};
        QVERIFY(readProtocolHeader(both,1.,1.).mode==ProtocolSeen::Conflict);
        const QList<Word> misplaced{{"终焉矩阵",{.09,.063}},{"试奇点扩张",{.51,.12}}};
        QVERIFY(!readProtocolHeader(misplaced,1.,1.).matches(false));
        const QList<Word> standalone{{"试奇点扩张",{.13,.12}}};
        QVERIFY(!readProtocolHeader(standalone,1.,1.).matches(false));
    }
    void stableFinalResultReturnsInsteadOfRechallengeDuringRunOrStartup(){
        for(int variant=0;variant<4;++variant){
            Replay r;QVERIFY(r.init());r.stable=true;r.verifiedHandoff=true;r.finalProgress=variant==3?3:4;
            r.total=6095;
            if(variant!=0)r.view=Replay::Result;
            Plan p("MatrixTask");p.matrix.prepareOnly=variant==2;
            const auto result=r.run(p);
            QCOMPARE(r.entered,variant==0?1:0);
            QCOMPARE(r.finalBacks,variant<=1?1:0);
            QCOMPARE(r.nextClicks,0);
            if(variant==3)QVERIFY2(result.contains("仍在结算页"),qPrintable(result));
            else{
                QVERIFY2(result.isEmpty(),qPrintable(result));
                QCOMPARE(r.messages["矩阵累计积分"],QString("6195"));
            }
        }
    }
    void finalStableRereadsTransientOcrButNeverReturnsForWrongAccount(){
        for(int variant:{1,2,3}){
            Replay r;QVERIFY(r.init());r.stable=true;r.verifiedHandoff=true;
            r.finalProgress=4;r.finalReadFault=variant;r.total=10097;
            const auto outcome=r.run(Plan("MatrixTask"));
            QCOMPARE(r.entered,1);QCOMPARE(r.nextClicks,0);
            QCOMPARE(r.finalBacks,variant==2?0:1);
            if(variant==2)QVERIFY(outcome.contains("未点击返回"));
            else{
                QVERIFY2(outcome.isEmpty(),qPrintable(outcome));
                QCOMPARE(r.messages["矩阵累计积分"],QString("10197"));
                QVERIFY(r.resultFrames>=4);
            }
        }
    }
    void finishedStableOverviewKeepsPriorResultsWithoutInput(){
        for(const int variant:{0,1,2,3,4}){
            Replay r;QVERIFY(r.init());r.view=Replay::Main;r.stable=variant!=3;
            r.finishedOverview=true;r.progress=variant==1?3:4;r.progressMissing=variant==2;r.danger=variant==4;
            Plan plan("MatrixTask");
            const auto issue=r.run(plan);
            QCOMPARE(issue.isEmpty(),variant==0);
            QCOMPARE(r.beginClicks,0);
            QCOMPARE(r.entered,0);
            QVERIFY(r.played.isEmpty());
            if(variant==0)QVERIFY(r.messages["终焉矩阵"].contains("4/4"));
        }
    }
    void twoProtocolEntryAndFreshFatigue(){
        for(bool stable:{false,true}){
            Replay r;QVERIFY(r.init());r.stable=stable;r.deplete=true;r.width=stable?1920:1280;
            Plan plan("MatrixTask");plan.matrix.names[1]="諧度破坏";plan.byTeam[2]=2;plan.matrix.templates={"P7"};
            plan.matrix.capture=true;
            const auto issue=r.run(plan);QVERIFY2(issue.isEmpty(),qPrintable(issue));
            QCOMPARE(r.navigate,1);QCOMPARE(r.entered,2);
            // The original first team becomes exhausted after the non-resisted
            // second team. Its planned card must not follow the play ordinal.
            QCOMPARE(r.played,QList<QList<int>>({{3,4,2},{5,6,7}}));QCOMPARE(r.trials,QList<int>{7});
            QCOMPARE(r.equipped,QList<int>({3,2}));QCOMPARE(r.messages["矩阵累计积分"],QString("200"));
            const auto dir=QDir(r.runtimeDataDir+"/screenshots/matrix");
            QCOMPARE(dir.entryList({"*.png"},QDir::Files).size(),4);
        }
    }
    void prepareOnlyAndTemplate(){
        Replay r;QVERIFY(r.init());
        Plan p("MatrixTask");p.matrix.prepareOnly=true;p.matrix.avoidResist=false;p.matrix.templates={"P0"};
        p.byTeam[0]=4;r.blocked=4;
        const auto issue=r.run(p);QVERIFY2(issue.isEmpty(),qPrintable(issue));
        QCOMPARE(r.trials,QList<int>({0,1}));QCOMPARE(r.attempts,QList<int>({4,1}));QCOMPARE(r.equipped,QList<int>{1});
        QCOMPARE(r.entered,0);QVERIFY(r.played.isEmpty());QVERIFY(!QDir(r.runtimeDataDir+"/screenshots").exists());
    }
    void stopOnMissingEvidence(){
        for(int n=0;n<7;++n){
            Replay r;QVERIFY(r.init());Plan p("MatrixTask");p.matrix.names[1]="通用强化";
            if(n==0)r.stale=true;
            if(n==1)r.wrongTeam=true;
            if(n==2)r.ambiguous=true;
            if(n==3)r.danger=true;
            if(n==4)r.unread=true;
            if(n==5)r.changedMode=true;
            if(n==6)r.guideWrong=true;
            const auto issue=r.run(p);
            QVERIFY2(!issue.isEmpty(),qPrintable(QString("scenario %1").arg(n)));
            QCOMPARE(r.entered,0);QVERIFY(r.attempts.size()<=1);
        }
    }
    void capAndMissingSettlement(){
        for(int n=0;n<3;++n){
            Replay r;QVERIFY(r.init());Plan p("MatrixTask");
            if(n==0)p.matrix.maxTeams=1;
            if(n==1)r.noScore=true;
            if(n==2)r.noNext=true;
            const auto issue=r.run(p);
            QCOMPARE(issue.isEmpty(),n==0);QCOMPARE(r.entered,1);
            QCOMPARE(r.messages.contains("矩阵已出战队伍"),n!=1);
        }
    }
    void fourCardsAndFailureStates(){
        Plan p("MatrixTask");p.circuit=2;p.matrix.names[1]="基础伤害";
        const Titles names{"通用强化","異象強化","谐度破坏","基礎傷害"};
        QCOMPARE(target(p,1,0,names).slot,4);QCOMPARE(target(p,0,1,names).slot,2);
        p.byRound[0]=3;QCOMPARE(target(p,1,0,names).slot,3);
        p.byRound[0]=0;p.matrix.names[1]="往期卡片";QVERIFY(target(p,1,0,names).expired);
        p.matrix.fallback=false;QCOMPARE(target(p,1,0,names).slot,0);
        auto partial=names;partial[1]={};p.matrix.fallback=true;QCOMPARE(target(p,1,0,partial).slot,0);
        partial[1]=partial[0];QCOMPARE(target(p,1,0,partial).slot,0);
        QCOMPARE(tryCards(2,true,[](int){return Evidence::Unknown;}).attempts,1);
        QCOMPARE(tryCards(2,true,[](int){return Evidence::Rejected;}).attempts,4);
        QCOMPARE(tryCards(2,false,[](int){return Evidence::Rejected;}).attempts,1);
    }
    void missedResultsLimitedRetryAndAccountGate(){
        for(int scenario=0;scenario<4;++scenario){
            Replay r;QVERIFY(r.init());r.recoveryCase=scenario;
            Plan plan("MatrixTask");plan.matrix.maxTeams=1;
            const auto issue=r.run(plan);
            const QByteArray detail=issue.toUtf8();
            QVERIFY2(issue.isEmpty()==(scenario<2),detail.constData());
            QCOMPARE(r.entered,scenario==1?2:1);
            QCOMPARE(r.reopenCount,scenario==0?0:1);
            QCOMPARE(r.messages.value("矩阵累计积分"),scenario<2?QString("13264"):QString{});
            if(scenario==2)QVERIFY(issue.contains("账号"));
        }
    }
    void recoveredMatrixProgressAndAccount(){
        const ProgressView before{"123456789","达妮娅",7725,0,3,false};
        const ProgressView after{"123456789","无冠者",13264,5539,3,false};
        using R=ReturnedProgress;
        QVERIFY(returnedProgress(before,after)==R::Scored);
        QVERIFY(returnedProgress(before,before)==R::RetrySame);
        auto mismatched=after;mismatched.account="234567890";QVERIFY(returnedProgress(before,mismatched)==R::Stop);
        mismatched=after;mismatched.account.clear();QVERIFY(returnedProgress(before,mismatched)==R::Stop);
        mismatched=after;mismatched.enemy=before.enemy;QVERIFY(returnedProgress(before,mismatched)==R::Stop);
        mismatched=after;--mismatched.partyScore;QVERIFY(returnedProgress(before,mismatched)==R::Stop);
        mismatched=after;mismatched.stable=true;QVERIFY(returnedProgress(before,mismatched)==R::Stop);
        mismatched=after;mismatched.team=1;QVERIFY(returnedProgress(before,mismatched)==R::Stop);
    }
    void fullFlowSettlesTwoTeamsThenSafelyStopsOrHolds(){
        for(bool changed:{false,true}){
            Replay r;QVERIFY(r.init());r.verifiedHandoff=true;r.afterResultAccountChanges=changed;
            r.teamIndex=4;r.total=13264;r.deplete=true;
            Plan p("MatrixTask");p.matrix.maxTeams=2;p.matrix.templates={"P7"};
            const auto outcome=r.run(p);
            if(changed){
                QVERIFY2(outcome.contains("当前账号"),qPrintable(outcome));
                QCOMPARE(r.entered,1);
            }else{
                QVERIFY2(outcome.isEmpty(),qPrintable(outcome));
                QCOMPARE(r.entered,2);
                QCOMPARE(r.teamIndex,6);
                QVERIFY(r.messages["矩阵战后接续"].contains("第 6 队"));
                QCOMPARE(r.total,13864);
            }
        }
    }
    void nextTeamPreflightRetriesOneDroppedPortraitButBlocksRealChanges(){
        for(int scenario=1;scenario<=8;++scenario){
            Replay r;QVERIFY(r.init());r.verifiedHandoff=true;r.stable=scenario>4;r.preflightFault=(scenario-1)%4+1;
            const int fault=r.preflightFault;
            Plan p("MatrixTask");p.matrix.maxTeams=2;
            const auto outcome=r.run(p);
            if(fault==1){
                QVERIFY2(outcome.isEmpty(),qPrintable(outcome));
                QCOMPARE(r.entered,2);
                QVERIFY(r.messages.contains("矩阵出战复核"));
            }else{
                QVERIFY2(outcome.contains(fault==2?"角色头像":fault==3?"增幅回路":"已有成绩"),qPrintable(outcome));
                QCOMPARE(r.entered,1);
                QCOMPARE(r.nextClicks,1);
            }
        }
    }
    void retriesUnchangedResultOnceAndResumesExistingSettlement(){
        for(int scenario=0;scenario<3;++scenario){
            Replay r;QVERIFY(r.init());r.verifiedHandoff=true;
            r.teamIndex=5;r.total=22970;r.ignoreNext=scenario==2?5:1;
            if(scenario==1)r.view=Replay::Result;
            Plan p("MatrixTask");p.matrix.maxTeams=1;
            p.matrix.prepareOnly=scenario==1;
            const auto outcome=r.run(p);
            QCOMPARE(r.nextClicks,2);
            QCOMPARE(r.entered,scenario==1?0:1);
            if(scenario==2){
                QVERIFY2(outcome.contains("保留成绩"),qPrintable(outcome));
                QCOMPARE(r.teamIndex,5);
            }else{
                QVERIFY2(outcome.isEmpty(),qPrintable(outcome));
                QCOMPARE(r.teamIndex,6);
                QCOMPARE(r.total,23470);
            }
        }
    }
    void roundTransitionRequiresNextUnplayedTeamAndRetainsBonus(){
        const ProgressView before{"same","辛吉勒姆",15663,0,5,false};
        ProgressView after{"same","飞廉之猩",25413,0,6,false};
        QVERIFY(nextAfterMatrixSettlement(before,after,25013));
        after.total=24999; QVERIFY(!nextAfterMatrixSettlement(before,after,25013));
        after.total=25413; after.team=5; QVERIFY(!nextAfterMatrixSettlement(before,after,25013));
        after.team=6; after.partyScore=1; QVERIFY(!nextAfterMatrixSettlement(before,after,25013));
        after.partyScore=0; after.account="different"; QVERIFY(!nextAfterMatrixSettlement(before,after,25013));
    }
    void matrixHandoffToleratesDroppedOCRButNeverDifferentAccount(){
        const ProgressView menu{"one","辛吉勒姆",14173,0,5,false};
        ProgressAgreement normal("one");
        QVERIFY(!normal.add({}));QVERIFY(!normal.add(menu));QVERIFY(!normal.add({}));
        QVERIFY(normal.add(menu));
        ProgressAgreement wrong("one");auto swapped=menu;swapped.account="two";
        QVERIFY(!wrong.add(menu));QVERIFY(!wrong.add(swapped));QVERIFY(wrong.conflict());
        QVERIFY(!wrong.add(menu));
        QCOMPARE(isolatedMatrixAccount({"特征码：123456789"}),QString("123456789"));
        QVERIFY(isolatedMatrixAccount({"123456789"}).isEmpty());
        QVERIFY(isolatedMatrixAccount({"特征码:123456789","UID:987654321"}).isEmpty());
    }
    void missingTeamScoreNeedsTwoMatchingFocusedDigitReads(){
        const QList<Word> shell{{"终焉矩阵",{102,63}},{"奇点扩张",{116,113}},
            {"Lv.100辛吉勒姆",{1010,150}},{"总积分",{156,307}},{"15663",{175,351}},
            {"当前队伍得分",{192,406}},{"角色编队",{950,650}},{"05",{963,759}},
            {"前往",{1655,974}},{"特征码:123456789",{1831,1061}}};
        const auto get=[&](const QList<Word> &frame,const QStringList &small,const QStringList &large){
            return readTeamProgressWithScore(frame,1920,1080,false,false,[&](const QRect &,double f){
                return f==2.?small:large;
            });
        };
        const auto zero=get(shell,{"0"},{"０"});
        QVERIFY(zero); QCOMPARE(zero->partyScore,0LL);
        QVERIFY(!get(shell,{},{}));
        QVERIFY(!get(shell,{"O"},{"0"}));
        QVERIFY(!get(shell,{"0"},{"5539"}));
        QVERIFY(!get(shell,{"0","5539"},{"0"}));
        auto old=shell;old<<Word{"5539",{172,449}};
        const auto saved=get(old,{"0"},{"0"});
        QVERIFY(saved); QCOMPARE(saved->partyScore,5539LL);
        old<<Word{"0",{200,445}};
        QVERIFY(!get(old,{"0"},{"0"}));
    }
    void skillDescriptionCannotMasqueradeAsOverwritePrompt(){
        const QList<Word> ordinary{{"角色编队",{.084,.065}},
            {"鸣技能伤害，此外，该连击段数不会被重置。",{.556,.629}},
            {"角色最终伤害提升25%。",{.52,.455}},{"确定",{.86,.917}}};
        QVERIFY(!matrixBlockingDialog(ordinary,1.,1.));
        QList<Word> bad{{"是否覆盖奇点扩张队伍3的记录？",{.50,.205}}};
        QVERIFY(matrixBlockingDialog(bad,1.,1.));
        bad={{"重置全部",{.42,.50}}};
        QVERIFY(matrixBlockingDialog(bad,1.,1.));
        bad={{"取消",{.56,.83}},{"确认",{.79,.83}}};
        QVERIFY(matrixBlockingDialog(bad,1.,1.));
        bad={{"是否消耗星声？",{.5,.50}}};
        QVERIFY(matrixBlockingDialog(bad,1.,1.));
    }
    void recordedSquadIsNotSentBackIntoBattle(){
        Replay r;QVERIFY(r.init());r.view=Replay::Team;r.recoveryCase=0;r.partyScore=5539;r.total=13264;
        r.picked={3,4,2};r.selected=1;
        const auto issue=r.run(Plan("MatrixTask"));
        QVERIFY2(issue.contains("已有成绩"),qPrintable(issue));
        QCOMPARE(r.entered,0);
        QCOMPARE(r.reopenCount,1);
        QVERIFY(r.played.isEmpty());
    }
    void onlyVerifiedRecordHasCancelAction(){
        const QList<Word> popup{{"成绩确认",{.10,.114}},{"是否覆盖奇点扩张队伍3的记录？",{.50,.204}},
            {"原记录",{.13,.27}},{"新记录！",{.57,.27}},{"选择更新将重置当前队伍和后续所有队伍记录",{.30,.60}},
            {"13264",{.58,.687}},{"12268",{.83,.687}},{"取消",{.565,.835}},{"确认",{.79,.835}},
            {"特征码：123456789",{.93,.986}}};
        const auto action=keepMatrixRecord(popup,1.,1.,false);
        QVERIFY(action);QCOMPARE(action->cancel,QPointF(.565,.835));QCOMPARE(action->originalTotal,qint64(13264));
        QCOMPARE(action->team,3);QVERIFY(!keepMatrixRecord(popup,1.,1.,true));
        auto unsafe=popup;unsafe.removeAt(7);QVERIFY(!keepMatrixRecord(unsafe,1.,1.,false));
        unsafe=popup;unsafe[7].point={.82,.84};QVERIFY(!keepMatrixRecord(unsafe,1.,1.,false));
        const ProgressView after{"123456789","无冠者",13264,0,4,false};
        QVERIFY(freshTeamAfterRecord(after,3,13264,action->account));
        QVERIFY(!freshTeamAfterRecord(after,3,12268,action->account));
        QVERIFY(!freshTeamAfterRecord(after,4,13264,action->account));
        QVERIFY(!freshTeamAfterRecord(after,3,13264,"123456780"));
    }
    void openingTimeOnlyPausesForConfirmedAnimation(){
        using okww::runtime::RaidOpeningWindow;
        RaidOpeningWindow opening(0.);
        opening.observe(2.,true,false);
        opening.observe(8.,false,false);
        opening.observe(9.,true,false);
        opening.observe(16.,false,false);
        opening.observe(17.,true,false);
        opening.observe(25.,false,false);
        QVERIFY(!opening.expired(25.));
        opening.observe(28.,false,true);
        QVERIFY(!opening.expired(400.));
        RaidOpeningWindow noProof(0.);
        noProof.observe(16.,false,false);QVERIFY(noProof.expired(16.));
        RaidOpeningWindow stalled(0.);
        stalled.observe(1.,true,false);stalled.observe(36.,true,false);QVERIFY(stalled.expired(36.));
    }
    void parseBadges(){
        QCOMPARE(parseNumber("Lv. 90",true),90);QCOMPARE(parseNumber("⚡２",false),2);
        QCOMPARE(parseNumber("0",false),0);QCOMPARE(parseNumber("91",true),-1);
        QCOMPARE(parseNumber("1 0",false),-1);QCOMPARE(parseNumber("未知",false),-1);
        QCOMPARE(resistances("熱熔抗性、冷凝抗性、衍射抗性降低"),QSet<int>({2,3}));
    }
};
QTEST_GUILESS_MAIN(MatrixRunTests)
#include "test_matrix_run.moc"
