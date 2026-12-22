#include "runtime/matrix_strategy.hpp"
#include "runtime/matrix_start.hpp"
#include "runtime/matrix_resume.hpp"
#include "runtime/workflow_abi.hpp"
#include "runtime/endgame_policy.hpp"
#include "runtime/raid_exit.hpp"
#include "runtime/raid_roster.hpp"
#include "../ui/seasonal/raid_recommend.hpp"
#include "runtime/raid_revival_policy.hpp"
#include "runtime/session_abi.hpp"
#include "runtime/tower_screen.hpp"
#include "runtime/endgame_plan.hpp"
#include "../ui/startup_error_timing.hpp"
#include <QtTest>
#include <QImage>
#include "runtime/ocr.hpp"
using namespace okww::runtime;
class EndgamePolicyTests final : public QObject {
    Q_OBJECT
  private slots:
    void raidStartupWaitsThroughLoginBeforeStartingNavigation() {
        using namespace okww::rust;
        using Op = WorkflowOp;
        double seconds = 0.;
        bool loggedIn = false;
        int loginChecks = 0, backInputs = 0, realmExitChecks = 0;
        const std::array<double, 3> args{30., 0., double(MainScene::RaidStartup)};
        workflowRun(WorkflowMethod::EnsureMain, args, [&](Op op, const double *a, double *out) {
            switch (op) {
            case Op::Now: out[0] = seconds; break;
            case Op::ExecutionWait:
            case Op::Sleep: seconds += a[0]; break;
            case Op::LoggedIn: out[0] = loggedIn; break;
            case Op::SetLoggedIn: loggedIn = a[0] != 0.; break;
            case Op::Condition:
                out[0] = double(seconds < 2. ? RaidStartupScene::WaitForCapture : RaidStartupScene::CheckLogin);
                break;
            case Op::InTeam: out[0] = seconds >= 45.; break;
            case Op::Login:
                QVERIFY(seconds >= 2.);
                ++loginChecks;
                out[0] = seconds < 40.;
                break;
            case Op::RealmIcon: ++realmExitChecks; break;
            case Op::Key: ++backInputs; break;
            case Op::Throw: QFAIL("Raid startup ended before the HUD appeared"); break;
            default: break;
            }
        });
        QVERIFY(loggedIn);
        QVERIFY(seconds >= 45. && seconds < 46.);
        QVERIFY(loginChecks > 0);
        QCOMPARE(backInputs, 0);
        QCOMPARE(realmExitChecks, 0);
    }
    void raidStartupPreservesRecognizedRaidPageWithoutPartyHud() {
        using namespace okww::rust;
        using Op = WorkflowOp;
        bool loggedIn = false;
        int loginChecks = 0, backInputs = 0;
        const std::array<double, 3> args{30., 0., double(MainScene::RaidStartup)};
        workflowRun(WorkflowMethod::EnsureMain, args, [&](Op op, const double *, double *out) {
            switch (op) {
            case Op::Condition: out[0] = double(RaidStartupScene::Ready); break;
            case Op::SetLoggedIn: loggedIn = true; break;
            case Op::Login: ++loginChecks; break;
            case Op::Key: ++backInputs; break;
            default: break;
            }
        });
        QVERIFY(loggedIn);
        QCOMPARE(loginChecks, 0);
        QCOMPARE(backInputs, 0);
    }
    void dailyCanLeaveVerifiedSeaCombatButNeverRechallenge() {
        using namespace raid::exitflow;
        Screen pause{{"退出确认",{.267,.325}},
                     {"【返回海墟】将清空当前进度并结束挑战，【重新挑战】将重新开启本轮挑",{.498,.461}},
                     {"战",{.496,.500}},{"返回海墟",{.335,.626}},{"重新挑战",{.657,.626}}};
        const auto answer=dailyExitStep(pause,true);
        QCOMPARE(answer.action, DailyExit::SeaCombatPause);
        QVERIFY(answer.click && *answer.click==QPointF(.335,.626));
        auto noWrap=pause; noWrap.removeAt(2);
        QVERIFY(!seaCombatExit(noWrap));
        auto noExit=pause; noExit.removeAt(3);
        QVERIFY(!seaCombatExit(noExit));
        auto wrongButton=pause; wrongButton[3].at.setX(.67);
        QVERIFY(!seaCombatExit(wrongButton));
        pause.append({"确认纪录",{.30,.21}});
        QVERIFY(!seaCombatExit(pause));
    }
    void dailyCanLeaveVerifiedMatrixCombatButNeverRechallenge() {
        using namespace raid::exitflow;
        Screen pause{{"提示",{.251,.346}},
                     {"【返回】将清空当前进度并结束挑战，【重新挑战】将重开当前队伍的挑战",{.498,.479}},
                     {"返回",{.335,.627}},{"重新挑战",{.657,.626}}};
        const auto answer=dailyExitStep(pause,false);
        QCOMPARE(answer.action, DailyExit::MatrixCombatPause);
        QVERIFY(answer.click && *answer.click==QPointF(.335,.627));
        auto noBody=pause; noBody.removeAt(1);
        QCOMPARE(dailyExitStep(noBody,true).action, DailyExit::Stop);
        auto noRetry=pause; noRetry.removeAt(3);
        QCOMPARE(dailyExitStep(noRetry,true).action, DailyExit::Stop);
        auto swapped=pause; std::swap(swapped[2].at,swapped[3].at);
        QVERIFY(!matrixCombatExit(swapped));
        auto wrongBody=pause; wrongBody[1].text.replace("当前队伍的挑战","本层");
        QVERIFY(!matrixCombatExit(wrongBody));
        pause.append({"确认纪录",{.30,.21}});
        QVERIFY(!matrixCombatExit(pause));
    }
    void dailyBlocksLoneRetryAndUnclearRaidDialogOnColdStart() {
        using namespace raid::exitflow;
        const Screen retryOnly{{"重新挑战",{.657,.627}}};
        const Screen bodyOnly{{"【返回】将清空当前进度并结束挑战",{.50,.479}}};
        QCOMPARE(dailyExitStep(retryOnly,false).action,DailyExit::Stop);
        QCOMPARE(dailyExitStep(bodyOnly,false).action,DailyExit::Stop);
        QVERIFY(!dailyExitStep(retryOnly,false).click);
        QVERIFY(!dailyExitStep(bodyOnly,false).click);
        QVERIFY(!raidRetryPrompt(Screen{{"重新挑战",{.657,.90}}}));
    }
    void finalStableScoreCropRejectsMixedRankGlyphAndRequiresAgreement() {
        using namespace raid::matrix;
        QCOMPARE(stableFinalPartyScoreArea(1920,1080).x(),156);
        QVERIFY(!matrixResultNumber(QStringLiteral("队伍得分 今370"),false));
        auto pure=isolatedStableFinalPartyScore(1920,1080,[](const QRect &,double) {
            return QStringList{QStringLiteral("370")};
        });
        QVERIFY(pure&&*pure==370);
        QVERIFY(!isolatedStableFinalPartyScore(1920,1080,[](const QRect &,double scale) {
            return QStringList{scale==2. ? QStringLiteral("370"):QStringLiteral("310")};
        }));
        QVERIFY(!isolatedStableFinalPartyScore(1920,1080,[](const QRect &,double) {
            return QStringList{QStringLiteral("今370")};
        }));
    }
    void anchoredGameMenusAllowOneSafeReturnOnlyAfterConfirmation() {
        using namespace raid::exitflow;
        Screen menu{{"活动",{.495,.298}},{"商城",{.621,.296}},{"共鸣者",{.495,.548}},
                    {"编队",{.621,.548}},{"数据坞",{.746,.547}},{"索拉指南",{.496,.802}}};
        QCOMPARE(classify(menu).state, State::GameMenu);
        QVERIFY(classify(menu).escape);
        QCOMPARE(dailyExitStep(menu,true).action, DailyExit::KnownMenu);
        QCOMPARE(dailyExitStep(menu,false).action, DailyExit::KnownMenu);
        QVERIFY(!dailyExitStep(menu,true).click);
        auto overlay=menu; overlay.append({"取消",{.32,.62}});overlay.append({"确认",{.67,.62}});
        QCOMPARE(safeGameMenu(overlay), State::Unknown);
        QVERIFY(dailyExitStep(overlay,true).action!=DailyExit::KnownMenu);
        menu.removeLast();
        QCOMPARE(safeGameMenu(menu), State::Unknown);
        Screen settings{{"设置",{.04,.062}},{"系统功能",{.065,.43}},{"日志上传",{.062,.48}},
                        {"兑换码",{.06,.602}},{"资源管理",{.065,.67}},{"资源清理",{.065,.80}}};
        QCOMPARE(classify(settings).state, State::GameSettings);
        QVERIFY(classify(settings).escape);
        settings.append({"控制中心",{.60,.14}});
        QCOMPARE(safeGameMenu(settings), State::Unknown);
        Screen ordinary{{"设置",{.05,.05}},{"系统",{.07,.26}},{"显示",{.24,.3}},{"声音",{.24,.43}}};
        QCOMPARE(safeGameMenu(ordinary), State::Unknown);
        Screen audio{{"声音",{.068,.064}},{"音量",{.148,.144}},{"主音量",{.143,.221}},
                     {"语音音量",{.152,.327}},{"音乐音量",{.152,.430}},
                     {"音效音量",{.152,.533}},{"环境音量",{.151,.637}},
                     {"界面音量",{.152,.740}},{"后台运行自动静音",{.182,.844}}};
        QCOMPARE(classify(audio).state, State::GameSettings);
        QVERIFY(classify(audio).escape);
        auto confirmed=audio;
        confirmed.append({"取消",{.32,.64}}); confirmed.append({"确认",{.67,.64}});
        QCOMPARE(safeGameMenu(confirmed), State::Unknown);
        audio[0].at.setX(.47);
        QCOMPARE(safeGameMenu(audio), State::Unknown);
    }
    void onlyEarlyErrorPresentationIsDeferred() {
        using okww::startup_error_timing::remainingMs;
        QCOMPARE(remainingMs(-1), 0);
        QCOMPARE(remainingMs(0), 12000);
        QCOMPARE(remainingMs(2500), 9500);
        QCOMPARE(remainingMs(11999), 1);
        QCOMPARE(remainingMs(12000), 0);
        QCOMPARE(remainingMs(30000), 0);
    }
    void matrixKeySearchTurnsToRealMarkerAndNeverStartsFromObjectiveAlone(){
        using namespace raid::matrix;
        using raid::sea::Screen;
        const Screen objective{{"与回音之钥交互开启挑战",{.091,.26}}};
        QVERIFY(startScreenSafe(objective));QVERIFY(!startAction(objective));
        KeySearch search;
        QVERIFY(search.step(true,true,true,{},QPointF(.72,.69)).action==StartMove::Wait);
        QVERIFY(search.step(true,true,true,{},QPointF(.71,.68)).action==StartMove::Follow);
        QVERIFY(search.step(true,true,true,{},QPointF(.51,.69)).action==StartMove::Wait);
        QVERIFY(search.step(true,true,true,{},QPointF(.51,.68)).action==StartMove::Follow);
        auto prompt=objective;prompt.append({"开启挑战",{.72,.55}});
        const auto action=startAction(prompt);QVERIFY(action);
        QVERIFY(search.step(true,true,true,action->at,{}).action==StartMove::Wait);
        QVERIFY(search.step(true,true,true,action->at,{}).action==StartMove::Interact);
        prompt.append({"退出确认",{.30,.33}});
        QVERIFY(!startAction(prompt));
        QVERIFY(search.step(false,true,true,action->at,{}).action==StartMove::Stop);
        KeySearch noIcon;int tries=0;
        for(;tries<32;++tries){
            const auto step=noIcon.step(true,true,true,{},{});
            QVERIFY(step.action!=StartMove::Interact);
            if(step.action==StartMove::Stop)break;
        }
        QVERIFY(tries<20);
    }
    void matrixNearRayKeyReobservesAndNeverInteracts(){
        using namespace raid::matrix;
        NearKeyApproach approach;
        const NearKey left{{.327,.597},3},middle{{.50,.60},2};
        QVERIFY(approach.step(left).action==StartMove::Wait);
        const auto turn=approach.step(left);
        QVERIFY(turn.action==StartMove::Strafe&&turn.amount<0.&&turn.amount>=-.32);
        QVERIFY(approach.step(middle).action==StartMove::Wait);
        const auto advance=approach.step(middle);
        QVERIFY(advance.action==StartMove::Forward&&advance.amount>0.&&advance.amount<.40);
        approach.lose();
        QVERIFY(approach.step(middle).action==StartMove::Wait);
        StartMove last=StartMove::Wait;
        for(int i=0;i<30;++i){last=approach.step(middle).action;QVERIFY(last!=StartMove::Interact);if(last==StartMove::Stop)break;}
        QVERIFY(last==StartMove::Stop);
        const cv::Mat blank(1080,1920,CV_8UC3,cv::Scalar(200,150,150));
        raid::sea::Screen screen{{"与回音之钥交互开启挑战",{.09,.26}},{"3米",{.327,.628}}};
        QVERIFY(!nearKey(screen,blank));
    }
    void matrixRemoteThreeMeterDiagnostic(){
        using namespace raid::matrix;
        const auto path=qEnvironmentVariable("OKWW_MATRIX_REMOTE_DIAGNOSTIC_FRAME");
        if(path.isEmpty())QSKIP("No original diagnostic frame supplied");
        const auto img=QImage(path).convertToFormat(QImage::Format_BGR888);
        QVERIFY(!img.isNull());
        const cv::Mat frame(img.height(),img.width(),CV_8UC3,const_cast<uchar*>(img.constBits()),img.bytesPerLine());
        const raid::sea::Screen screen{{"与回音之钥交互开启挑战",{.091,.262}},
            {"在时限内尽可能击败敌人",{.083,.293}},{"3米",{.396,.620}}};
        QVERIFY(resumeArenaShell(screen));
        const auto nearCue=nearKey(screen,frame);
        QVERIFY(nearCue.has_value());
        QCOMPARE(nearCue->meters,3);
        QVERIFY(!keyMarker(frame));
        NearKeyApproach approach;
        QCOMPARE(approach.step(*nearCue).action,StartMove::Wait);
        const auto move=approach.step(*nearCue);
        QCOMPARE(move.action,StartMove::Strafe);
        QVERIFY(move.amount<0.&&move.amount>=-.32);
        const auto models=qEnvironmentVariable("OKWW_MATRIX_REMOTE_OCR_MODELS");
        if(!models.isEmpty()){
            Ocr ocr(models);
            const QRect crop(qRound(frame.cols*.14),qRound(frame.rows*.50),qRound(frame.cols*.72),qRound(frame.rows*.30));
            cv::Mat patch;
            cv::resize(frame(cv::Rect(crop.x(),crop.y(),crop.width(),crop.height())),patch,{},2.,2.,cv::INTER_CUBIC);
            raid::sea::Screen recovered=screen;
            recovered.removeLast();
            QVERIFY(!nearKey(recovered,frame));
            for(const auto &line:ocr.read(patch,{},.60)){
                const auto p=line.center()/2.+QPointF(crop.x(),crop.y());
                recovered<<raid::sea::Word{raid::sea::clean(line.text),{p.x()/frame.cols,p.y()/frame.rows}};
            }
            QVERIFY(nearKey(recovered,frame));
        }
        QVERIFY(!startAction(screen));
    }
    void raidEntrySeparatesWorldMapGuideCardsAndDesktop(){
        using namespace raid::exitflow;
        Screen map{{"中曲台地",{.078,.074}},{"探索度100%",{.081,.101}},{"切换地图",{.81,.93}}};
        QCOMPARE(classify(map).state,State::WorldMap);
        QVERIFY(classify(map).escape);
        map.append({"显示屏1(Test)",{.85,.03}});
        QCOMPARE(classify(map).state,State::Unsafe);
        QVERIFY(!classify(map).escape);
        Screen guide{{"周期挑战",{.083,.06}},{"冥歌海墟",{.18,.27}},
            {"再生海域",{.42,.20}},{"再生海域",{.502,.283}},{"前往",{.884,.333}},
            {"禁忌海域",{.42,.51}},{"禁忌海域",{.505,.590}},{"前往",{.884,.648}}};
        QVERIFY(periodicGuide(guide));
        QCOMPARE(periodicPortal(guide,"^再生海域$"),std::optional<QPointF>(QPointF(.884,.333)));
        QCOMPARE(periodicPortal(guide,"^禁忌海域$"),std::optional<QPointF>(QPointF(.884,.648)));
        QVERIFY(!periodicPortal(guide,"^深境区$"));
        guide.append({"退出全屏",{.80,.29}});
        QVERIFY(!periodicPortal(guide,"^禁忌海域$"));
        Screen modes{{"周期挑战",{.083,.06}},{"终焉矩阵",{.18,.37}},
            {"稳态协议",{.49,.24}},{"前往",{.885,.33}},{"奇点扩张",{.49,.57}},{"前往",{.885,.66}}};
        QCOMPARE(periodicPortal(modes,"^奇点扩张$"),std::optional<QPointF>(QPointF(.885,.66)));
        modes[1].text="逆境深塔";modes[2].text="深境区";
        QCOMPARE(periodicPortal(modes,"^深境区$"),std::optional<QPointF>(QPointF(.885,.33)));
    }
    void matrixStartupWitnessAllowsOnlySameAccountAndUnstartedArena(){
        using namespace raid::matrix;
        const auto now=QDateTime::currentSecsSinceEpoch();
        QTemporaryDir dir;QVERIFY(dir.isValid());
        PrestartWitness::record(dir.path(),ProgressView{"123456789","fixture",4680,0,2,false});
        const auto w=PrestartWitness::read(dir.path(),now+1);QVERIFY(w);
        QVERIFY(w->agrees("123456789",false,now+1));
        QVERIFY(!w->agrees("987654321",false,now+1));
        QVERIFY(!w->agrees("123456789",true,now+1));
        QVERIFY(!PrestartWitness::read(dir.path(),now+7*3600));
        raid::sea::Screen scene{{"与回音之钥交互开启挑战",{.097,.256}},{"在时限内尽可能击败敌人",{.095,.29}},
                               {"特征码:123456789",{.932,.976}}};
        QVERIFY(resumeArenaShell(scene));QCOMPARE(resumeArenaAccount(scene),QString("123456789"));
        auto light=scene;light[1].text="在时限內尽可能击败敌人";QVERIFY(resumeArenaShell(light));
        scene.append({"上半海域",{.08,.20}});QVERIFY(!resumeArenaShell(scene));scene.removeLast();
        auto split=scene;split.removeAt(1);split.append({"在时限内尽可",{.06,.29}});split.append({"能击败敌人",{.115,.29}});
        QVERIFY(resumeArenaShell(split));
        split.last().at.setY(.35);QVERIFY(!resumeArenaShell(split));
        scene.append({"退出确认",{.31,.32}});QVERIFY(!resumeArenaShell(scene));
    }
    void sharedRewardWalkerTracksRightThenForwardAndStopsAtInteraction(){
        using namespace okww::rust;
        using Op=WorkflowOp;
        const std::array cfg{2.,raid::matrix::keyGuideYOffset,raid::matrix::keyGuideXTolerance,0.};
        double now=0.;
        QList<int> moves;
        bool stopped=false;
        const auto done=workflowRun(WorkflowMethod::WorldWalkBox,cfg,[&](Op op,const double *a,double *out){
            switch(op){
             case Op::Now: out[0]=now;break;
             case Op::Sleep: now+=.1;break;
             case Op::WorldHasFind:case Op::WorldHasEnd:case Op::WorldProbeFind:
             case Op::WorldHasCandidate:case Op::WorldHasWalkTarget:out[0]=1.;break;
             case Op::WorldEnd:out[0]=moves.size()>=2;break;
             case Op::WorldWalkTargetPoint:out[0]=moves.isEmpty()?1379.:960.;out[1]=739.;out[2]=1080.;break;
             case Op::WorldFrameWidth:out[0]=1920.;break;
             case Op::WorldMoveDirectionId:moves<<int(a[0]);break;
             case Op::WorldMovementStop:stopped=true;break;
             case Op::CreateWorldMovement:case Op::WorldReadFind:case Op::WorldStoreWalkTarget:
             case Op::Checkpoint:case Op::Refresh:case Op::WorldOnWall:break;
             default:throw std::runtime_error("unexpected hosted world action");
            }
        });
        QCOMPARE(done[0],1.);
        QCOMPARE(moves,QList<int>({3,0})); // existing reward walker: right, then forward
        QVERIFY(stopped);
    }
    void dailyHandoffUsesTowerReturnNeverRetry(){
        using namespace raid::exitflow;
        Screen pause{{"退出确认",{.257,.32}},
            {"【返回深塔】将清空当前进度并结束挑战，【重新挑战】将重开本层",{.5,.475}},
            {"返回深塔",{.338,.629}},{"重新挑战",{.653,.630}}};
        auto step=dailyExitStep(pause,true);
        QVERIFY(step.action==DailyExit::TowerPause);
        QVERIFY(step.click);
        QCOMPARE(*step.click,QPointF(.338,.629));
        pause.removeAt(2);
        step=dailyExitStep(pause,true);
        QVERIFY(step.action!=DailyExit::TowerPause);
        QVERIFY(!step.click);
        const Screen phantom{{"退出确认",{.26,.32}},{"确认",{.66,.63}}};
        QVERIFY(!dailyExitStep(phantom,true).click);
        const Screen active{{"深境之塔·第4层",{.075,.256}},
            {"通关剩余时间60秒",{.08,.30}},{"通关剩余时间120秒",{.08,.329}}};
        QVERIFY(dailyExitStep(active).action==DailyExit::TowerArena);
        const Screen matrix{{"当前队伍积分",{.11,.27}}};
        QVERIFY(dailyExitStep(matrix,true).action==DailyExit::Stop);

        // Wastes new-cycle recap & token-unlock overlays must classify cleanly so
        // startup and cross-task exit never stall on them.
        const Screen recap{{"上期回顾",{.50,.21}},{"上期奖励进度5/8",{.50,.263}},{"确定",{.50,.881}}};
        const auto recapStep=classify(recap);
        QCOMPARE(recapStep.state,State::SeaRecap);
        QVERIFY(recapStep.click.has_value());
        QCOMPARE(*recapStep.click,QPointF(.50,.881));
        QVERIFY(belongs(State::SeaRecap,"WastesTask"));
        QVERIFY(!belongs(State::SeaRecap,"FarmEchoTask2"));
        QCOMPARE(dailyExitStep(recap,false).action,DailyExit::KnownMenu);

        const Screen recapMissingConfirm{{"上期回顾",{.50,.21}},{"上期奖励进度5/8",{.50,.263}}};
        QCOMPARE(classify(recapMissingConfirm).state,State::Unsafe);

        const Screen unlock{{"解锁信物",{.50,.365}},{"点击空白处关闭",{.50,.838}}};
        const auto unlockStep=classify(unlock);
        QCOMPARE(unlockStep.state,State::SeaUnlock);
        QVERIFY(unlockStep.click.has_value());
        QCOMPARE(*unlockStep.click,QPointF(.50,.838));
        QVERIFY(belongs(State::SeaUnlock,"WastesTask"));
        QCOMPARE(dailyExitStep(unlock,false).action,DailyExit::KnownMenu);
    }
    void rankedMatrixTeamPageCannotBeMistakenForArena(){
        using namespace raid::exitflow;
        Screen s{{"终焉矩阵",{.084,.064}},{"阿奇点扩张三SS",{.11,.121}},
          {"当前队伍得分",{.10,.377}},{"角色编队",{.49,.601}},
          {"前往",{.87,.9}},{"击败以下所有敌人后进入下一轮次",{.12,.70}}};
        QVERIFY(classify(s).state==State::MatrixTeam);
        QVERIFY(matrixExitHeader(s).matches(false));
        QVERIFY(!matrixExitHeader(s).matches(true));
        s[1].text="奇点扩张SS";QVERIFY(classify(s).state==State::MatrixTeam);
        s[1].text="奇点扩张玩法";QVERIFY(classify(s).state==State::Unsafe);
        s[1].text="奇点扩张SS";s<<Word{"稳态协议",{.19,.14}};
        QVERIFY(classify(s).state==State::Unsafe);
    }
    void matrixWorldExitNeedsTwoMatchingExplicitPrompts(){
        using namespace raid::exitflow;
        const Screen frame{{"提示",{.251,.336}},{"是否确认返回大世界",{.496,.489}},
             {"取消",{.335,.637}},{"确认",{.654,.644}}};
        const auto first=classify(frame);
        QVERIFY(first.state==State::WorldConfirm);
        const auto click=verifiedMatrixWorldExit(first,classify(frame));
        QVERIFY(click);
        QCOMPARE(*click,QPointF(.654,.644));
        auto missing=frame; missing.removeAt(1);
        QVERIFY(!verifiedMatrixWorldExit(first,classify(missing)));
        auto shifted=frame; shifted[3].at.setX(.713);
        QVERIFY(!verifiedMatrixWorldExit(first,classify(shifted)));
        auto overwrite=frame; overwrite[1].text="是否覆盖奇点扩张队伍3的记录？";
        QVERIFY(!verifiedMatrixWorldExit(first,classify(overwrite)));
        auto reset=frame; reset[1].text="是否重置全部？";
        QVERIFY(!verifiedMatrixWorldExit(first,classify(reset)));
    }
    void raidRecommendationsSeparateAttackFromResistance(){
        using namespace okww::seasonal::recommend;
        intel::Data d;
        d.cycle=1; d.checked=QDateTime::currentDateTimeUtc(); d.expires=d.checked.addSecs(600);
        const auto key=intel::key(2,1);
        d.rows[key]={{1,"boss",{3},true}};
        d.buffs[key]={"敌方导电抗性和湮灭抗性降低10%，冷凝抗性和气动抗性提升10%。",
          "暴击伤害提升25%。角色响应同奏时，自身造成导电伤害提升30%，持续20秒。"};
        const auto a=build(d,key);
        QVERIFY(a.high.contains(3));QVERIFY(a.raised.contains(4));
        QCOMPARE(a.preferred(),QStringList{"导电"});
        QVERIFY(a.tags.contains("同奏"));
        d.buffs[key]={"导电抗性增加20%","进入挑战时，协奏能量回复至100%"};
        const auto sea=build(d,key);
        QVERIFY(sea.raised.contains(1));QVERIFY(!sea.preferred().contains("导电"));
        QVERIFY(sea.tags.contains("变奏起手"));
        d.buffs.clear();
        const auto matrix=build(d,key,{"角色附加异常效应时，敌人受到伤害最终提升25%。敌人受到霜渐效应伤害最终提升80%。"});
        QVERIFY(matrix.tags.contains("异常效应"));QVERIFY(matrix.tags.contains("霜渐"));
        QVERIFY(!matrix.damage.contains(3)); // status output is not generic Glacio damage
        d.expires=d.checked.addSecs(-1);
        QVERIFY(build(d,key).preferred().isEmpty());
    }
    void towerCustomRangeRoundTripsAnyTowerAndSkipsOthers(){
        raid::TowerPolicy p;
        p.customMask=raid::TowerPolicy::floorBit(0,0)|raid::TowerPolicy::floorBit(1,2);
        raid::TowerPolicy q;
        QVERIFY(q.read(p.encode()));
        QCOMPARE(q.scope(0),QString("1"));
        QCOMPARE(q.scope(1),QString("3"));
        QVERIFY(q.scope(2).isEmpty());
        QVERIFY(q.action(1,1)==raid::TowerPolicy::Action::Excluded);
        QVERIFY(!q.read(QJsonObject{{"customMask",0},{"replayCleared",false}}));
        QVERIFY(!q.read(QJsonObject{{"customMask",4096},{"replayCleared",false}}));
    }
    void raidRosterSkipsDeadWithoutStoppingLivingMembers() {
        raid::Roster r;
        r.inspect(1,0,10,1.,true);
        r.inspect(1,0,10,1.3,true);
        QVERIFY(!r.blocked(1,1.3));
        r.inspect(1,0,11,1.31,true);
        QVERIFY(r.blocked(1,40.));
        QVERIFY(!r.blocked(0,40.));
        QVERIFY(!r.blocked(2,40.));
        r.inspect(2,-1,12,1.4,true); // hidden HUD is not evidence
        QVERIFY(!r.blocked(2,1.5));
        r = {};
        QVERIFY(!r.blocked(1,41.)); // new stage (including Sea lower half)
    }
    void raidRosterTemporarilySkipsUnresponsiveSwitch() {
        raid::Roster r;
        r.repeat(1,0,1,1.);
        r.repeat(1,0,2,1.65);
        r.repeat(1,0,3,2.3);
        r.inspect(1,0,3,2.81,false); // same frame as last input
        QVERIFY(!r.blocked(1,2.81));
        r.inspect(1,0,4,2.82,false);
        QVERIFY(r.blocked(1,3.));
        QVERIFY(!r.blocked(2,3.));
        QVERIFY(!r.entries[1].dead);
        QVERIFY(!r.blocked(1,10.));
    }
    void towerBattleBudgetAllowsObservedCountdownToFinish(){
        QCOMPARE(endgameStageTimeoutSeconds(false), 360.0);
        QCOMPARE(endgameStageTimeoutSeconds(true), 480.0);
        // Captured middle floor 4: at 360 seconds there were still 23 seconds on the clock.
        QVERIFY(endgameStageTimeoutSeconds(true) > 360.0 + 23.0);
    }
    void towerStartupConfirmationIsOnlyForVerifiedTowerResults(){
        using namespace raid::exitflow;
        const Screen success{{"挑战成功",{.5,.294}},{"通关剩余时间90秒",{.5,.46}},
            {"通关剩余明间150秒",{.5,.52}},{"通关剩余时间180秒",{.5,.587}},{"确认成绩",{.5,.85}}};
        const auto click=towerStartupStep(success);
        QVERIFY(click); QCOMPARE(click->action,TowerStartupAction::ConfirmScore);
        QCOMPARE(click->click,QPointF(.5,.85));
        auto noButton=success; noButton.removeLast(); QVERIFY(!towerStartupStep(noButton));
        auto other=success; other.removeAt(1); other.removeAt(1); other.removeAt(1);
        other.append({"本次积分",{.5,.46}}); other.append({"下半",{.5,.53}});
        QVERIFY(!towerStartupStep(other));
        auto loss=success; loss[0].text="挑战失败"; loss.last().text="返回深塔";
        const auto back=towerStartupStep(loss);
        QVERIFY(back); QCOMPARE(back->action,TowerStartupAction::ReturnToTower);
        const Screen record{{"确认纪录",{.218,.197}},
            {"是否覆盖深境区·回音之塔·第4层的挑战成绩",{.5,.292}},
            {"原纪录",{.242,.390}},{"新纪录",{.545,.392}},{"取消",{.300,.727}},{"确认",{.692,.725}}};
        const auto keep=towerStartupStep(record); QVERIFY(keep);
        QCOMPARE(keep->action,TowerStartupAction::KeepPrevious); QCOMPARE(keep->click,QPointF(.300,.727));
        auto ambiguous=record; ambiguous.append({"取消",{.35,.729}}); QVERIFY(!towerStartupStep(ambiguous));
    }

    void confirmedTowerSettlementSkipsHealerAndHudWait(){
        using Op = okww::rust::SessionOp;
        const auto check = [&](bool extended,bool scope,bool settled,bool hasCondition) {
            std::array<double,7> args{.2,0.,0.,0.,1.,60.,double(scope)};
            int active=0, healer=0, wait=0, released=0, reset=0, reads=0;
            const auto result=okww::rust::sessionRun(okww::rust::SessionMethod::CombatOnce,
                std::span<const double>(args.data(),extended?7:6),
                [&](Op op,const double*,double*out,const std::exception_ptr&){
                    switch(op) {
                    case Op::Now: out[0]=10.; break;
                    case Op::CombatActive: out[0]=active++==0; break;
                    case Op::HasEndCondition: out[0]=hasCondition; break;
                    case Op::EndCondition: ++reads; out[0]=settled; break;
                    case Op::SwitchHealer: ++healer; break;
                    case Op::WaitTeamAfterCombat: ++wait; break;
                    case Op::ReleaseInput: ++released; break;
                    case Op::ResetCombat: ++reset; break;
                    default: out[0]=0.; break;
                    }
                });
            QCOMPARE(result,1.);
            const bool handoff=extended&&scope&&settled&&hasCondition;
            QCOMPARE(healer,handoff?1:2); QCOMPARE(wait,handoff?0:1);
            QCOMPARE(released,1); QCOMPARE(reset,1);
            QCOMPARE(reads,extended&&scope&&hasCondition?1:0);
        };
        check(true,true,true,true);
        check(true,true,false,true);
        check(true,true,true,false);
        check(true,false,true,true);
        check(false,false,true,true);
    }

    void raidRevivalStopsWithoutRecoveryOrExtraInput(){
        for (const auto &task : QStringList{"TowerTask", "WastesTask", "MatrixTask"}) {
            for (const bool hasResult : {false, true}) {
                QStringList actions;
                raid::dispatchRevival(task, [&] { actions << "revive"; }, [&] { actions << "stop"; },
                    [&] { actions << "read_result"; return hasResult; }, [&] { actions << "manual"; });
                const QStringList expected = hasResult ? QStringList{"stop", "read_result"} :
                                                        QStringList{"stop", "read_result", "manual"};
                QCOMPARE(actions, expected);
            }
        }
        for (const auto &task : QStringList{"DailyTask", "DomainTask", "FarmEchoTask", "AutoCombatTask"}) {
            QStringList actions;
            raid::dispatchRevival(task, [&] { actions << "revive"; }, [&] { actions << "stop"; },
                [&] { actions << "read_result"; return false; }, [&] { actions << "manual"; });
            QCOMPARE(actions, QStringList{"revive"});
        }
    }

    void towerInterruptedArenaAndPauseAreVerifiedSeparately(){
        using namespace raid::exitflow;
        const Screen arena{{"深境之塔·第2层",{.065,.263}},
            {"通关剩余时间90秒",{.062,.293}}, {"通关剩余时间150秒",{.062,.323}},
            {"通关剩余时间180秒",{.063,.358}}};
        const auto level = towerArena(arena);
        QVERIFY(level); QCOMPARE(level->tower,1); QCOMPARE(level->floor,1);
        QVERIFY(!towerArena({arena.first()}));
        QVERIFY(!towerPause(arena));
        const Screen thirdSplit{{"深境之塔",{.053,.263}}, {"·第3层",{.100,.263}},
            {"通关剩余时间60秒",{.062,.293}}, {"通关剩余时间120秒",{.062,.323}},
            {"通关剩余时间150秒",{.063,.356}}, {"F",{.641,.516}}, {"开启挑战",{.717,.515}}};
        const auto third=towerArena(thirdSplit);
        QVERIFY(third); QCOMPARE(third->tower,1); QCOMPARE(third->floor,2);
        QVERIFY(towerStartPrompt(thirdSplit,{1,2}));
        QVERIFY(!towerStartPrompt(thirdSplit,{1,1}));
        auto oneRow=thirdSplit; oneRow.removeAt(4); oneRow[3]=oneRow[2];
        QVERIFY(!towerArena(oneRow));
        auto wrongPrompt=thirdSplit; wrongPrompt.back().text="重新挑战";
        QVERIFY(!towerStartPrompt(wrongPrompt,{1,2}));
        auto drifting=thirdSplit; drifting[1].at=QPointF(.101,.277);
        QVERIFY(!towerArena(drifting));
        const Screen right4{{"回音之塔·第4层",{.064,.262}},
            {"通关挑战",{.040,.294}}, {"通关剩余时间T20秒",{.063,.324}},
            {"通关剩余时间180秒",{.063,.360}}};
        const auto right=towerArena(right4);
        QVERIFY(right); QCOMPARE(right->tower,2); QCOMPARE(right->floor,3);
        QVERIFY(!towerStartPrompt(right4,{2,3}));
        auto rightWithoutTimer=right4;
        rightWithoutTimer.removeLast(); rightWithoutTimer.removeLast();
        QVERIFY(!towerArena(rightWithoutTimer));
        QVERIFY(!towerStartPrompt(rightWithoutTimer,{2,3}));
        rightWithoutTimer[0].text = "回音之塔·第4层111";
        rightWithoutTimer.append({"开启挑战",{.716,.515}});
        QVERIFY(towerStartPrompt(rightWithoutTimer,{2,3}));
        QVERIFY(!towerStartPrompt(rightWithoutTimer,{1,1}));
        rightWithoutTimer[0].text = "回音之塔·第4层 第2层";
        QVERIFY(!towerStartPrompt(rightWithoutTimer,{2,3}));
        const Screen pause{{"退出确认",{.267,.324}},
            {"【返回深塔】将清空当前进度并结束挑战，【重新挑战】将重开本层",{.498,.481}},
            {"返回深塔",{.335,.627}}, {"重新挑战",{.657,.627}}};
        const auto verified = towerPause(pause);
        QVERIFY(verified); QCOMPARE(verified->back,QPointF(.335,.627));
        QCOMPARE(verified->retry,QPointF(.657,.627));
        QVERIFY(!towerArena(pause));
        auto incomplete=pause; incomplete.removeAt(1); QVERIFY(!towerPause(incomplete));
        auto duplicate=pause; duplicate.append(pause[3]); QVERIFY(!towerPause(duplicate));
        auto other=pause; other[1].text="是否确认返回大世界？"; QVERIFY(!towerPause(other));
        auto revival=pause; revival.append({"选择复苏道具",{.656,.2}}); QVERIFY(!towerPause(revival));
    }

    void raidExitOnlyActsOnVerifiedScreens(){
        using namespace raid::exitflow;
        Screen record{
            {"确认纪录",{.218,.197}},
            {"是否覆盖深境区·残响之塔·第3层的挑战成绩",{.500,.292}},
            {"原纪录",{.242,.390}},{"新纪录",{.545,.392}},
            {"取消",{.300,.727}},{"确认",{.692,.725}}
        };
        QCOMPARE(classify(record).state,State::TowerRecord);
        const auto keep=towerKeep(record,0,2);
        QVERIFY(keep); QCOMPARE(*keep,QPointF(.300,.727));
        QVERIFY(!towerKeep(record,0,3));
        QVERIFY(!towerKeep(record,1,2));
        auto duplicated=record;duplicated.append(raid::sea::Word{"取消",{.315,.73}});
        QVERIFY(!towerKeep(duplicated,0,2));
        const Screen score{
            {"终焉矩阵",{.083,.062}},{"稳态协议",{.095,.14}},
            {"队伍得分",{.078,.223}},{"当前总积分",{.097,.353}},
            {"挑战进度",{.097,.411}},{"返回",{.708,.91}},
            {"重新挑战",{.113,.91}},{"前往奇点扩张",{.889,.91}}
        };
        const auto back=classify(score);
        QCOMPARE(back.state,State::MatrixScore);QVERIFY(back.click);
        QCOMPARE(*back.click,QPointF(.708,.91));
        auto singularScore=score;
        singularScore[1].text="试奇点扩张"; // icon OCR prefix from the live score page
        QCOMPARE(classify(singularScore).state,State::MatrixScore);
        QVERIFY(classify(singularScore).click);
        auto unknownScore=score;unknownScore.removeAt(2);
        QVERIFY(!classify(unknownScore).click);
        const Screen world{
            {"退出确认",{.267,.324}},{"是否确认返回大世界？",{.501,.482}},
            {"取消",{.333,.627}},{"确认",{.651,.627}}
        };
        const auto confirm=classify(world);
        QCOMPARE(confirm.state,State::WorldConfirm);QVERIFY(confirm.click);
        auto unsafe=world;unsafe.append(raid::sea::Word{"重置全部",{.58,.50}});
        QCOMPARE(classify(unsafe).state,State::Unsafe);QVERIFY(!classify(unsafe).click);
        const Screen combat{{"完成上半挑战",{.057,.260}},{"01:25:43",{.502,.141}}};
        QCOMPARE(classify(combat).state,State::Unknown);
        const Screen reset{{"退出确认",{.269,.32}},{"返回海墟将清空当前进度",{.48,.47}},
                            {"返回海墟",{.32,.63}},{"重新挑战",{.66,.63}}};
        QVERIFY(!classify(reset).click);
        const auto overview=classify({{"逆境深塔",{.082,.062}},{"残响之塔",{.231,.11}},
                                      {"回音之塔",{.77,.11}},{"离开深境区",{.18,.909}}});
        QCOMPARE(overview.state,State::TowerOverview);QVERIFY(overview.click);
        QCOMPARE(*overview.click,QPointF(.18,.909));QVERIFY(!overview.escape);
        const auto guide=classify({{"周期挑战",{.087,.058}},{"冥歌海墟",{.182,.27}}});
        QCOMPARE(guide.state,State::Guide);QVERIFY(!guide.escape);
    }

    void towerSettlementCanReturnDirectlyToOverview(){
        using namespace raid::exitflow;
        Screen overview{{"逆境深塔",{.084,.064}},{"残响之塔",{.232,.112}},
            {"深境之塔",{.500,.112}},{"回音之塔",{.768,.112}},{"离开深境区",{.18,.909}}};
        QVERIFY(towerReturnOverview(overview));
        QVERIFY(!towerReturnOverview(overview+Screen{{"退出确认",{.267,.324}},
            {"是否确认返回大世界？",{.501,.482}},{"取消",{.333,.627}},{"确认",{.651,.627}}}));
        auto wrong=overview;wrong[2].at={.73,.112};
        QVERIFY(!towerReturnOverview(wrong));
        wrong=overview;wrong[2].text="第1层";
        QVERIFY(!towerReturnOverview(wrong));
        QVERIFY(!towerReturnOverview({{"深境之塔·第1层",{.10,.062}},
            {"角色列表",{.13,.133}},{"开启挑战",{.81,.915}}}));
    }
    void towerEntryRetriesOnlyFromNewVerifiedOverviewFrames(){
        using namespace raid::exitflow;
        QVERIFY(towerLoadingProgress({{"76%",{.95,.95}}}));
        QVERIFY(!towerLoadingProgress({{"76%",{.96,.12}}}));
        QVERIFY(!towerLoadingProgress({{"12/12",{.88,.95}}}));
        raid::exitflow::TowerListEntry entry;
        QVERIFY(!entry.canOpen(true,1));
        QVERIFY(!entry.canOpen(true,1));
        QVERIFY(!entry.canOpen(false,2));
        QVERIFY(!entry.canOpen(true,3));
        QVERIFY(entry.canOpen(true,4));
        QCOMPARE(entry.attempts(),1);
        QVERIFY(!entry.canOpen(true,4));
        QVERIFY(!entry.canOpen(true,5));
        QVERIFY(!entry.canOpen(false,6));
        QVERIFY(!entry.canOpen(true,7));
        QVERIFY(entry.canOpen(true,8));
        QCOMPARE(entry.attempts(),2);
        QVERIFY(!entry.canOpen(true,9));
        QVERIFY(!entry.canOpen(true,10));
    }

    void towerOrderAndVerifiedRosterRepair(){
        using namespace raid;
        using E=tower::Edit;
        const auto route=TowerPolicy::runOrder;
        QCOMPARE(route[0],0);QCOMPARE(route[1],2);QCOMPARE(route[2],1);
        QStringList before{"Qingxiao","Denia","ShoreKeeper"};
        const QStringList want{"Aemeath","Linnai","Mornye"};
        const QStringList expectedActions{"ShoreKeeper","Denia","Qingxiao","Aemeath","Linnai","Mornye"};
        for(int i=0;i<expectedActions.size();++i){
            const auto step=tower::nextEdit(before,want);
            QCOMPARE(step.kind,i<3?E::Remove:E::Add);
            QCOMPARE(step.id,expectedActions[i]);
            before=step.after;
        }
        QCOMPARE(before,want);QCOMPARE(tower::nextEdit(before,want).kind,E::Done);
        QCOMPARE(tower::nextEdit({"Aemeath",QString{}},want).kind,E::Unknown);
        QCOMPARE(tower::nextEdit({"Aemeath","Aemeath"},want).kind,E::Unknown);
        const auto keep=tower::nextEdit({"Aemeath","Denia"},want);
        QCOMPARE(keep.kind,E::Remove);QCOMPARE(keep.after,QStringList{"Aemeath"});
    }

    void towerRoverUsesOnlyKnownElementAliases(){
        using namespace raid;
        const Directory roster(QJsonArray{QJsonObject{{"id","Rover"},{"name","漂泊者"}}});
        QCOMPARE(matrix::Faces::atlasId(roster,"漂泊者·气动",true),QString("Rover"));
        QCOMPARE(matrix::Faces::atlasId(roster,"漂泊者·湮灭",true),QString("Rover"));
        QVERIFY(matrix::Faces::atlasId(roster,"漂泊者·气动",false).isEmpty());
        QVERIFY(matrix::Faces::atlasId(roster,"漂泊者·陌生属性",true).isEmpty());
    }
    void towerRosterDoesNotScanDownBeforeFindingTop(){
        using namespace raid::tower;
        using S=RosterSweep;
        const RosterThumb bottom{.386,.572,.861},middle{.386,.381,.673},top{.386,.188,.481};
        QVERIFY(bottom.atBottom());QVERIFY(!bottom.atTop());QVERIFY(top.atTop());
        S seek;
        QCOMPARE(seek.next(bottom,"low"),S::DragTop);
        QCOMPARE(seek.next(bottom,"low"),S::Up);
        QCOMPARE(seek.next(middle,"middle"),S::Up);
        QCOMPARE(seek.next(top,"high"),S::Down);
        QCOMPARE(seek.next(middle,"mid"),S::Down);
        QCOMPARE(seek.next(bottom,"low"),S::Stop);
        S stuck;
        QCOMPARE(stuck.next(bottom,"low"),S::DragTop);
        for(int i=0;i<10;++i)QCOMPARE(stuck.next(bottom,"low"),S::Up);
        QCOMPARE(stuck.next(bottom,"low"),S::Stop);
    }
    void towerRetryRequiresAConfirmedFailureAndBothActions(){
        using T=raid::TowerPolicy;
        using S=T::Settlement;
        QCOMPARE(T::settlement("挑战失败"),S::Failure);
        QCOMPARE(T::settlement("挑戰 失敗"),S::Failure);
        QCOMPARE(T::settlement("時間耗盡"),S::Failure);
        QCOMPARE(T::settlement("挑战成功"),S::Success);
        QCOMPARE(T::settlement("挑战结束"),S::None);
        QCOMPARE(T::settlement("通关上一层挑战后解锁"),S::None);
        QVERIFY(T::canRetry(S::Failure,0,1,true,true));
        QVERIFY(!T::canRetry(S::Failure,1,1,true,true));
        QVERIFY(!T::canRetry(S::Failure,0,0,true,true));
        QVERIFY(!T::canRetry(S::Failure,0,5,false,true));
        QVERIFY(!T::canRetry(S::Failure,0,5,true,false));
        QVERIFY(!T::canRetry(S::Success,0,5,true,true));
        QVERIFY(!T::canRetry(S::None,0,5,true,true));
    }
    void soloAndDuoAreValidAcrossRaidModes(){
        using namespace raid;
        QJsonArray chars;
        for(int i=0;i<16;++i)chars<<QJsonObject{{"id",QString("r%1").arg(i)},{"name",QString("Role%1").arg(i)},
                 {"element",0},{"role",0}};
        const Directory dir(chars);
        const auto one=QStringList{"r0"},two=QStringList{"r1","r2"};
        Plan tower=Plan::freshTower();
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)
            QVERIFY(tower.setTowerCrew({},t,f,QString("Role%1").arg(4*t+f)));
        QVERIFY(preflight("TowerTask",dir,{{planKey,tower.encode()}}).isEmpty());
        const QJsonObject seaCfg{{"Upper Half Team","Role0"},{"Lower Half Team","Role1,Role2"}};
        const auto seaRoute=sea::plan(sea::Stages{},dir,seaCfg);
        QVERIFY2(seaRoute.error.isEmpty(),qPrintable(seaRoute.error));
        QCOMPARE(seaRoute.stages.first().teams[0],one);
        QCOMPARE(seaRoute.stages.first().teams[1],two);
        Plan matrix("MatrixTask");
        matrix::Session session(matrix,dir,{{"Team List","Role0;Role1,Role2"}});
        matrix::Scan scan;scan.frame=1;scan.observe("r0",1,90);
        auto pick=session.next(scan);QVERIFY(pick.ready());QCOMPARE(pick.ids,one);
        QVERIFY(session.settle(scan,pick,2,"队伍得分"));
        scan.frame=3;scan.observe("r1",1,90);scan.observe("r2",1,90);
        pick=session.next(scan);QVERIFY(pick.ready());QCOMPARE(pick.ids,two);
    }
    void towerPhysicalFloorsRoundTripAndMigrate(){
        using namespace raid;
        Plan p("TowerTask");
        p.upper={5,6,12};p.effects[8]="已记录";p.cycle="测试";
        QJsonObject cfg{{"Split Tower Teams",true}};
        for(int t=0;t<3;++t){
            cfg[towerKeys[t]]=QString("A%1,B%1,C%1").arg(t);
            cfg[towerTeamKey(towerKeys[t],true,0)]=QString("D%1,E%1,F%1").arg(t);
        }
        const auto legacy=p.encode();
        const auto old=Plan::read(p.mode,legacy);
        QVERIFY(old.error.isEmpty());QVERIFY(!old.floorTeams);
        QSet<QString> keys;
        for(int t=0;t<3;++t)for(int f=0;f<4;++f){
            const auto inherited=cfg.value(towerTeamKey(towerKeys[t],bool(p.upper[t]&(1<<f)),0)).toString();
            QCOMPARE(old.towerCrew(cfg,t,f),inherited);
            keys.insert(floorKey(t,f));
        }
        QCOMPARE(keys.size(),12);
        QVERIFY(floorKey(-1,0).isEmpty());QVERIFY(floorKey(0,4).isEmpty());
        QVERIFY(p.setTowerCrew(cfg,1,1,"甲,乙,丙"));
        const auto migrated=Plan::read(p.mode,p.encode());
        QVERIFY(migrated.error.isEmpty());QVERIFY(migrated.floorTeams);
        QCOMPARE(migrated.encode(),p.encode());
        QCOMPARE(migrated.effects[8],QString("已记录"));QCOMPARE(migrated.cycle,QString("测试"));
        // No hidden aliasing between two floors sharing the old group.
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)
            QCOMPARE(migrated.towerCrew({},t,f),t==1&&f==1?QString("甲,乙,丙"):old.towerCrew(cfg,t,f));
        QVERIFY(p.setTowerCrew(cfg,1,1,{}));
        QVERIFY(p.towerCrew(cfg,1,1).isEmpty());QVERIFY(!migrated.towerCrew(cfg,1,1).isEmpty());
        QCOMPARE(old.encode(),legacy);
        cfg["Split Tower Teams"]=false;
        for(int t:{0,2})for(int f=0;f<4;++f)QCOMPARE(old.towerCrew(cfg,t,f),cfg.value(towerKeys[t]).toString());
        QCOMPARE(old.towerCrew(cfg,1,1),QString("D1,E1,F1"));
        auto fresh=Plan::freshTower();
        QVERIFY(fresh.floorTeams);QCOMPARE(fresh.sidePolicy.scope(0),QString("4"));
        QCOMPARE(fresh.sidePolicy.scope(1),QString("1、2、3、4"));QCOMPARE(fresh.sidePolicy.scope(2),QString("4"));
        QVERIFY(fresh.towerCrew(cfg,1,1).isEmpty()); // never borrow old backups
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)
            QVERIFY(fresh.setTowerCrew(cfg,t,f,QString("L%1,R%1,C%1").arg(t*4+f)));
        const auto reread=Plan::read(fresh.mode,fresh.encode());
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)
            QCOMPARE(reread.towerCrew(cfg,t,f),QString("L%1,R%1,C%1").arg(t*4+f));
    }
    void towerPhysicalBudgetAndLaunchGuards(){
        using namespace raid;
        QJsonArray roster;for(int j=0;j<40;++j)
            roster<<QJsonObject{{"id",QString("C%1").arg(j)},{"name",QString("角%1").arg(j)}};
        const Directory dir(roster);
        auto crew=[](int n){return QString("C%1,角%2,C%3").arg(n*3).arg(n*3+1).arg(n*3+2);};
        auto plan=Plan::freshTower();
        QJsonObject cfg{{planKey,plan.encode()},{"Battle Start Mode","recognition"}};
        QVERIFY(preflight(plan.mode,dir,cfg).contains("左塔第 1 层"));
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)
            QVERIFY(plan.setTowerCrew(cfg,t,f,crew(4*t+f)));
        cfg[planKey]=plan.encode();QVERIFY(preflight(plan.mode,dir,cfg).isEmpty());
        const auto snapshot=upgradeSnapshot(plan.mode,cfg);
        for(int t=0;t<3;++t)for(int f=0;f<4;++f){
            const auto id=QString("C%1").arg(3*(4*t+f));
            QCOMPARE(plan.towerRun(t,f),t==1||f==3);
            QCOMPARE(account(plan,dir,cfg).spent.value(id),cost(t,f));
            auto editing=account(plan,dir,cfg,floorKey(t,f));
            QCOMPARE(editing.activeCost,cost(t,f));QCOMPARE(editing.spent.value(id),0);
        }
        QVERIFY(plan.setTowerCrew(cfg,1,1,crew(4)));
        auto good=account(plan,dir,cfg);QCOMPARE(good.spent["C12"],10);QVERIFY(good.error.isEmpty());
        QVERIFY(!account(plan,dir,cfg,floorKey(0,0)).chargeText(plan,dir,"C12").isEmpty());
        QVERIFY(plan.setTowerCrew(cfg,0,0,crew(4)));
        cfg[planKey]=plan.encode();QVERIFY(preflight(plan.mode,dir,cfg).contains("11/10"));
        QVERIFY(preflight(plan.mode,dir,snapshot).isEmpty());
        QVERIFY(plan.setTowerCrew(cfg,0,0,"角12,C12,C13"));
        QVERIFY(account(plan,dir,cfg).error.contains("重复"));
        QVERIFY(plan.setTowerCrew(cfg,0,0,"C0,C1,未知"));
        QVERIFY(account(plan,dir,cfg).error.contains("未识别"));
        QVERIFY(plan.setTowerCrew(cfg,0,0,"C0,C1"));
        cfg[planKey]=plan.encode();QVERIFY(preflight(plan.mode,dir,cfg).isEmpty());
        plan.sidePolicy=TowerPolicy{};
        cfg[planKey]=plan.encode();QVERIFY(preflight(plan.mode,dir,cfg).isEmpty()); // duo is now valid when executed
        QVERIFY(plan.setTowerCrew(cfg,0,0,{}));
        cfg[planKey]=plan.encode();QVERIFY(preflight(plan.mode,dir,cfg).contains("左塔第 1 层"));
    }
    void towerLegacyCopiedScopeMigratesToUnifiedSkip(){
        using namespace raid;
        QJsonArray labels;
        for(int n=0;n<42;++n)labels<<QJsonObject{{"id",QString("C%1").arg(n)},{"name",QString("角%1").arg(n)}};
        const Directory dir(labels);
        auto p=Plan::freshTower();
        for(int t=0;t<3;++t)for(int f=0;f<4;++f){
            const int n=(4*t+f)*3;
            QVERIFY(p.setTowerCrew({},t,f,QString("C%1,C%2,C%3").arg(n).arg(n+1).arg(n+2)));
        }
        for(int n=0;n<6;++n)p.sidePolicy.previous[n]=QString("C%1").arg(n+36);
        for(int replay:{2,3}){
            p.sidePolicy.replay=replay;p.sidePolicy.skipThird={false,false};
            const auto loaded=Plan::read(p.mode,p.encode());
            QCOMPARE(loaded.sidePolicy.replay,0);
            QCOMPARE(loaded.sidePolicy.scope(0),QString("4"));
            QCOMPARE(loaded.sidePolicy.scope(2),QString("4"));
            QVERIFY(!loaded.encode().contains(QStringLiteral("\"previous\"")));
            const QJsonObject cfg{{planKey,loaded.encode()}};
            QVERIFY(preflight(p.mode,dir,cfg).isEmpty());
            const auto use=account(loaded,dir,cfg);
            for(int t=0;t<3;++t)for(int f=0;f<4;++f){
                QCOMPARE(loaded.towerRun(t,f),t==1||f==3);
                const bool legacy=t!=1&&f<replay;
                const auto original=QString("C%1").arg(3*(4*t+f));
                const auto old=QString("C%1").arg(36+TowerPolicy::previousIndex(t,f));
                QCOMPARE(use.spent.value(original),legacy?0:cost(t,f));
                if(legacy)QCOMPARE(use.spent.value(old),cost(t,f));
            }
        }
    }
    void towerPhysicalLegacyEditingAndMalformedPlans(){
        using namespace raid;
        const Directory d(QJsonArray{QJsonObject{{"id","A"},{"name","甲"}},QJsonObject{{"id","B"},{"name","乙"}},
                                      QJsonObject{{"id","C"},{"name","丙"}},QJsonObject{{"id","D"},{"name","丁"}}});
        Plan legacy("TowerTask");
        QJsonObject cfg{{"Echo Tower Team","A,B,C"}};
        auto use=account(legacy,d,cfg,floorKey(0,2),{{floorKey(0,1),{"乙","丁"}}});
        QCOMPARE(use.activeCost,3);QCOMPARE(use.spent.value("A"),7);QCOMPARE(use.spent.value("B"),7);
        QCOMPARE(use.spent.value("D"),2);QVERIFY(use.owners.value("D").first().contains("草稿"));
        const auto raw=Plan::freshTower().encode();
        auto j=QJsonDocument::fromJson(raw.toUtf8()).object();
        auto fails=[](QJsonObject obj){
            return !Plan::read("TowerTask",QString::fromUtf8(QJsonDocument(obj).toJson())).error.isEmpty();
        };
        for(const auto &bad:QJsonArray{QJsonValue(false),QJsonValue("A,B,C,D"),QJsonValue(QString(257,'x')),QJsonValue("A\nB")}){
            auto badPlan=j;auto list=j["floorTeams"].toArray();list[7]=bad;badPlan["floorTeams"]=list;
            QVERIFY(fails(badPlan));
        }
        {auto bad=j;bad["floorTeams"]=QJsonArray{"A"};QVERIFY(fails(bad));}
        {auto bad=j;bad.remove("floorTeams");QVERIFY(fails(bad));}
        {auto bad=j;bad["upper"]=QJsonArray{3,3,3};QVERIFY(fails(bad));}
        {auto bad=j;bad["v"]=1;QVERIFY(fails(bad));}
        {auto bad=j;bad["v"]=99;QVERIFY(fails(bad));}
        QVERIFY(!legacy.setTowerCrew(cfg,-1,1,"A,B,C"));QVERIFY(!legacy.floorTeams);
        QVERIFY(!legacy.setTowerCrew(cfg,2,4,"A,B,C"));QVERIFY(!legacy.floorTeams);
        QVERIFY(!legacy.setTowerCrew(cfg,0,1,"A,B,C,D"));QVERIFY(!legacy.floorTeams);
        cfg["Echo Tower Team"]="A\tB\nC";
        QVERIFY(legacy.setTowerCrew(cfg,1,2,"甲,乙,丁"));
        QCOMPARE(legacy.towerCrew({},0,2),QString("A,B,C"));
        QVERIFY(!Plan::read("WastesTask",raw).error.isEmpty());
        auto broken=Plan::read("TowerTask","{}");QVERIFY(!broken.setTowerCrew(cfg,0,1,"A,B,C"));
    }
    void sideTowerScopeAndOldSnapshots(){
        using namespace raid;
        Plan p("TowerTask");
        auto original=p.encode();
        QVERIFY(!QJsonDocument::fromJson(original.toUtf8()).object().contains("tower"));
        QCOMPARE(Plan::read(p.mode,original).encode(),original);
        for(int skip:{0,2,3})for(bool redo:{false,true}){
            p.sidePolicy.lateOnly={skip>=2,skip>=2};p.sidePolicy.skipThird={skip==3,skip==3};
            p.sidePolicy.replayCleared=redo;
            const auto decoded=Plan::read(p.mode,p.encode());
            QCOMPARE(decoded.error,QString{});
            QCOMPARE(decoded.encode(),p.encode());
            for(int t=0;t<3;++t){
                QCOMPARE(decoded.sidePolicy.skipCount(t),t==1?0:skip);
                for(int f=0;f<4;++f)QCOMPARE(decoded.towerRun(t,f),t==1||f>=skip);
                for(bool split:{false,true})
                    QCOMPARE(decoded.teamCost(t,true,split)+decoded.teamCost(t,false,split),t==1?20:10);
            }
        }
        auto obj=QJsonDocument::fromJson(original.toUtf8()).object();
        obj["tower"]=QJsonObject{{"replay",2}};
        QVERIFY(!Plan::read(p.mode,QString::fromUtf8(QJsonDocument(obj).toJson())).error.isEmpty());
    }
    void towerObservedEvidenceGuards(){
        using P=raid::TowerPolicy;
        P p;p.skipThird={true,true};
        QCOMPARE(P::titleTower("深境区 · 残响之塔"),0);
        QCOMPARE(P::titleTower("深 境 之 塔 · 第 3 层"),1);
        QCOMPARE(P::titleTower("回音之塔"),2);
        QCOMPARE(P::titleTower("残响之塔 / 深境之塔"),-1);
        QCOMPARE(P::titleTower("深境区"),-1);
        for(bool redo:{true,false}){
            p.replayCleared=redo;
            for(int t:{0,2})for(int f:{0,1,2}){
                QVERIFY(p.decision(t,f,false,3)==P::Decision::Stop);
                QVERIFY(p.decision(t,f,true,-1)==P::Decision::Stop);
                QVERIFY(p.decision(t,f,true,0)==P::Decision::Skip);
                QVERIFY(p.decision(t,f,true,3)==P::Decision::Skip);
            }
            QVERIFY(p.decision(1,0,true,0)==P::Decision::Fight);
            QVERIFY(p.decision(0,3,true,0)==P::Decision::Fight);
            QVERIFY(p.decision(2,3,true,3)==(redo?P::Decision::Fight:P::Decision::Skip));
        }
    }
    void towerBudgetAndLegs(){
        using namespace raid;
        Directory d(QJsonArray{QJsonObject{{"id","Verina"},{"name","维里奈"},{"role",2}},QJsonObject{{"id","X"},{"name","甲"}},QJsonObject{{"id","Y"},{"name","乙"}}});
        Plan p("TowerTask");
        for(int t:{0,2}){
            QCOMPARE(p.teamCost(t,false,false),10);
            QCOMPARE(p.teamCost(t,true,true),3);
            QCOMPARE(p.teamCost(t,false,true),7);
            for(int i=0;i<4;++i)QCOMPARE(cost(t,i),i+1);
        }
        QCOMPARE(p.teamCost(1,true,false),10);QCOMPARE(p.teamCost(1,false,false),10);
        for(int i=0;i<4;++i){QCOMPARE(cost(1,i),5);QCOMPARE(p.field(1,i,false),towerTeamKey(towerKeys[1],true,i));}
        QJsonObject cfg{{"Split Tower Teams",true},{"Echo Tower Upper Team","维里奈,甲,乙"},{"Overdrive Tower Team","Verina,X,Y"}};
        auto a=account(p,d,cfg);
        QVERIFY(a.error.isEmpty());QCOMPARE(a.spent["Verina"],10);QCOMPARE(a.spent["X"],10);
        cfg["Resonance Tower Team"]="维里奈,甲,乙";a=account(p,d,cfg);
        QVERIFY(a.error.contains("20/10"));QCOMPARE(a.spent["Verina"],20);
        a=account(p,d,cfg,"Echo Tower Upper Team");QCOMPARE(a.activeCost,3);QCOMPARE(a.spent["Verina"],17);
        QVERIFY(!a.chargeText(p,d,"Verina").isEmpty());
        p.upper={5,6,9};
        auto again=Plan::read(p.mode,p.encode());QVERIFY(again.error.isEmpty());
        QCOMPARE(again.teamCost(0,true,true),4);QCOMPARE(again.teamCost(2,true,true),5);
        QCOMPARE(again.field(1,0,false),QString("Resonance Tower Team"));
        QCOMPARE(again.field(1,1,false),QString("Resonance Tower Upper Team"));
        p.upper[1]=1;QVERIFY(!Plan::read(p.mode,p.encode()).error.isEmpty());
    }
    void wastesOnlyUsesBaseLineupsAndPriority(){
        using namespace raid;
        sea::Stages current;
        const auto keys=current.inventory.tokens();
        QVERIFY(keys.size()>6);
        auto &upper=current.rows[8][0];auto &lower=current.rows[8][1];
        upper.team={"甲","乙","丙"};upper.token=keys.at(4).key;
        lower.automatic=true;lower.token="auto";lower.resistance=3;
        current.candidates={{"丁","戊","己"}};
        const auto mask=current.mask;
        current.useBaseLineupsAndPriority();
        QCOMPARE(current.mask,mask);
        QVERIFY(current.candidates.isEmpty());QVERIFY(upper.team.isEmpty());
        QCOMPARE(upper.token,QString("priority"));QCOMPARE(upper.priority,QStringList{keys.at(4).key});
        QVERIFY(!lower.automatic);QVERIFY(lower.token.isEmpty());
        QVERIFY(lower.configuredAxis);QCOMPARE(lower.resistance,3);
        const auto encoded=current.encode();
        current.useBaseLineupsAndPriority();
        QCOMPARE(current.encode(),encoded);
        const auto old=sea::Stages::read(encoded);
        QVERIFY(old.has_value());
    }
    void matrixBudgetsUseIdentityNotSlots(){
        using namespace raid;
        QJsonArray a;for(int i=0;i<8;++i)a<<QJsonObject{{"id",QString("H%1").arg(i)},{"name",QString("角%1").arg(i)},{"role",i==0?2:i==1?1:0}};
        const Directory d(a);Plan p("MatrixTask");
        const QString teams="角0,角1,角2;角3,角4,H0";
        QJsonObject cfg{{"Team List",teams}};
        auto state=account(p,d,cfg);QVERIFY(state.error.isEmpty());QCOMPARE(state.spent["H0"],2);QCOMPARE(state.spent["H1"],1);
        cfg["Team List"]=teams+";角6,角0,角7";
        auto issue=preflight(p.mode,d,cfg);QVERIFY(issue.contains("3/2"));
        p.limits["H0"]=3;cfg[planKey]=p.encode();QVERIFY(preflight(p.mode,d,cfg).isEmpty());
        cfg["Team List"]="角0,角1,角2;角1,角3,角4";QVERIFY(preflight(p.mode,d,cfg).contains("2/1"));
        cfg["Team List"]="角0,H0,角1";QVERIFY(preflight(p.mode,d,cfg).contains("重复"));
        cfg["Team List"]="角0,角1,角2";
        state=account(p,d,cfg,"Team List/1",{{"Team List/0",{"H0","H3","H4"}}},2);
        QCOMPARE(state.spent["H0"],1);QCOMPARE(state.spent["H1"],1);QCOMPARE(state.spent["H3"],1);
        QVERIFY(state.chargeText(p,d,"H0").isEmpty());QVERIFY(state.chargeText(p,d,"H3").contains("草稿"));
        cfg["Team List"]="角0,角1,角2;角3,角4,角0";cfg[planKey]=QString("{}");
        QVERIFY(!preflight(p.mode,d,cfg).isEmpty());
    }
    void independentMatrixProtocols(){
        using namespace raid;
        QJsonArray names;for(int i=0;i<6;++i)names<<QJsonObject{{"id",QString("C%1").arg(i)},{"name",QString("角%1").arg(i)},{"role",0}};
        Directory d(names);
        Plan expanded("MatrixTask");expanded.cycle="奇点测试";expanded.byTeam[0]=2;
        Plan stable("MatrixTask");stable.cycle="稳态测试";stable.byTeam[0]=4;
        // An existing user has only the legacy keys, e.g., in 奇点.
        QJsonObject current{{matrixProtocolKey,false},{"Team List","角0,角1,角2"},{planKey,expanded.encode()},{"Battle Start Mode","recognition"}};
        const auto original=current;
        QVERIFY(selectMatrixProtocol(current,false));QCOMPARE(current,original);
        QVERIFY(selectMatrixProtocol(current,true));
        QCOMPARE(current.value(matrixBankKey).toObject(),matrixLedger(original));
        QVERIFY(current.value("Team List").toString().isEmpty());QVERIFY(current.value(planKey).toString().isEmpty());
        QCOMPARE(account(stable,d,current).spent.value("C0"),0);
        current["Team List"]="角0,角3,角4";current[planKey]=stable.encode();
        QCOMPARE(account(stable,d,current).spent.value("C0"),1);
        auto stableTeam=matrixLedger(current);
        for(int round=0;round<3;++round){
            QVERIFY(selectMatrixProtocol(current,false));QCOMPARE(matrixLedger(current),matrixLedger(original));
            QCOMPARE(account(expanded,d,current).spent.value("C0"),1);
            QCOMPARE(account(expanded,d,current).spent.value("C3"),0);
            QVERIFY(selectMatrixProtocol(current,true));QCOMPARE(matrixLedger(current),stableTeam);
            QCOMPARE(account(stable,d,current).spent.value("C1"),0);
            QCOMPARE(current.value("Battle Start Mode").toString(),QString("recognition"));
        }
        current["Team List"]="角0,角3,角4;角1,角0,角5";
        QVERIFY(preflight(stable.mode,d,current).contains("2/1"));
        current["Team List"]=stableTeam["Team List"];
        QJsonArray fields;
        for(auto it=current.constBegin();it!=current.constEnd();++it)if(it.key()!=matrixBankKey)
            fields<<QJsonObject{{"key",it.key()},{"value",it.value()}};
        QJsonObject task{{"id","MatrixTask"},{"fields",fields},{"matrix_other_protocol",current.value(matrixBankKey)}};
        QCOMPARE(matrixSnapshot(task,false),original);
        QCOMPARE(matrixLedger(matrixSnapshot(task,true)),stableTeam);
        QVERIFY(!matrixSnapshot(task,true).contains(matrixBankKey));
        // The queue must never swap or corrupt a malformed bank, even indirectly.
        task["matrix_other_protocol"]=QJsonObject{{"future_schema",1}};
        QVERIFY(matrixSnapshot(task,false).isEmpty());
        current[matrixBankKey]=task["matrix_other_protocol"];
        const auto before=current;
        QVERIFY(!selectMatrixProtocol(current,false));QCOMPARE(current,before);
    }
    void matrixRulesRoundTripAndRemap(){
        using namespace raid;
        Plan p("MatrixTask");const auto legacy=p.encode();
        QVERIFY(!legacy.contains("\"matrix\""));
        QCOMPARE(Plan::read(p.mode,legacy).encode(),legacy);
        p.matrix.names[1]="通用强化";p.byTeam[1]=3;p.byRound[0]=4;
        p.matrix.templates={"A","F"};p.matrix.threshold=75;p.matrix.maxTeams=3;
        p.matrix.avoidResist=false;p.matrix.capture=true;p.matrix.prepareOnly=true;
        p.matrix.fallback=false;p.matrix.autoFill=true;p.matrix.useTemplate=false;
        const auto raw=p.encode();auto q=Plan::read(p.mode,raw);
        QVERIFY(q.error.isEmpty());QCOMPARE(q.encode(),raw);
        QCOMPARE(q.circuitName(1,0),QString{});QCOMPARE(q.circuitPosition(1,0),4);
        QCOMPARE(q.circuitName(1,1),QString("通用强化"));
        auto after=Plan::read(p.mode,remapMatrix(raw,"A,B,C;D,E,F","D,E,F;A,B,C"));
        QCOMPARE(after.matrix.names[0],QString("通用强化"));QCOMPARE(after.byTeam[0],3);
        QVERIFY(after.matrix.names[1].isEmpty());QCOMPARE(after.byRound[0],4);
        QJsonObject cfg{{matrixProtocolKey,false},{"Team List","A,B,C;D,E,F"},{planKey,raw}};
        QVERIFY(selectMatrixProtocol(cfg,true));QVERIFY(Plan::read(p.mode,cfg[planKey].toString()).matrix.encode().isEmpty());
        QVERIFY(selectMatrixProtocol(cfg,false));QCOMPARE(cfg[planKey].toString(),raw);
        auto obj=QJsonDocument::fromJson(raw.toUtf8()).object();
        for(auto value:QJsonArray{false,QJsonObject{{"threshold",91}},QJsonObject{{"maxTeams",-1}},
                           QJsonObject{{"capture",1}},QJsonObject{{"extra",true}},
                           QJsonObject{{"names",QJsonObject{{"8","旧卡"}}}},QJsonObject{{"templates",QJsonArray{"A","A"}}}}){
            obj["matrix"]=value;
            QVERIFY(!Plan::read(p.mode,QString::fromUtf8(QJsonDocument(obj).toJson())).error.isEmpty());
        }
    }
    void matrixKeepsOnlyAConfirmedPreset(){
        using namespace raid;
        QJsonArray characters;
        for(int i=0;i<6;++i){
            auto id=QString("R%1").arg(i);
            characters<<QJsonObject{{"id",id},{"name",id},{"role",0}};
        }
        const Directory roster(characters);
        const Plan plan("MatrixTask");
        matrix::Session session(plan,roster,{{"Team List","R0,R1,R2;R3,R4,R5"}});
        matrix::Scan scan;scan.frame=1;
        for(const auto &id:roster.ids)scan.observe(id,1,90);
        scan.existing=QStringList{"R5","R4","R3"};
        QVERIFY(!session.next(scan).ready());
        scan.existing=QStringList{"R3","R4","R5"};
        const auto selected=session.next(scan);
        QVERIFY(selected.ready());QCOMPARE(selected.team,1);
        QVERIFY(session.settle(scan,selected,2,"队伍得分"));
        QCOMPARE(session.spent("R3"),1);
        scan.frame=3;QVERIFY(!session.next(scan).ready());
    }
    void matrixRuntimeDoesNotSpendOnStaleOrTemplate(){
        using namespace raid;using namespace raid::matrix;
        QJsonArray labels;
        for(int j=0;j<5;++j){
            const auto id="R"+QString::number(j);
            labels<<QJsonObject{{"id",id},{"name",id},{"role",j==2?2:0}};
        }
        Directory d(labels);
        Plan p("MatrixTask");p.matrix.templates={"R2"};
        const QJsonObject cfg{{"Team List","R0,R1,R2;R3,R4,R2"}};
        Session session(p,d,cfg);
        Scan s;s.frame=1;
        for(const auto &id:d.ids)s.observe(id,d.baseLimit(id),90);
        auto one=session.next(s);QVERIFY(one.ready());QVERIFY(one.asTemplates.contains("R2"));
        QVERIFY(!session.settle(s,one,1,"队伍得分"));QVERIFY(!session.settle(s,one,2,"队伍配置"));
        QCOMPARE(session.spent("R2"),0);
        QVERIFY(session.settle(s,one,2,"队伍得分 90"));QVERIFY(!session.settle(s,one,3,"队伍得分 90"));
        QCOMPARE(session.spent("R2"),1);QVERIFY(!session.next(s).ready());
        s.frame=3;QVERIFY(!session.next(s).ready());
        s.roles.remove("R2");s.observe("R2",1,45);s.observe("R2",1,90,true);
        QCOMPARE(s.roles["R2"].level,45);auto two=session.next(s);QCOMPARE(two.team,1);
        s.stable=true;QVERIFY(!session.next(s).ready());s.stable=false;
        s.observe("R2",2,90,true);QVERIFY(!session.next(s).ready());
        p.matrix.templates.clear();p.matrix.useTemplate=false;Session skip(p,d,cfg);
        s.roles.remove("R2");s.observe("R2",1,45);
        QCOMPARE(skip.next(s).status,Pick::Exhausted);
        p.matrix.useTemplate=true;p.matrix.autoFill=true;Session automatic(p,d,{});
        auto fill=automatic.next(s);QVERIFY(fill.ready());QCOMPARE(fill.ids.size(),3);
        QVERIFY(fill.asTemplates.contains("R2"));
    }
    void cycleAndCircuitBindings(){
        using namespace raid;
        Plan p("MatrixTask");p.cycle="测试期";p.circuit=3;p.byTeam[1]=2;p.byRound[0]=4;
        auto q=Plan::read(p.mode,p.encode());QCOMPARE(q.circuitAt(0),4);QCOMPARE(q.circuitAt(1),2);QCOMPARE(q.circuitAt(2),3);
        QCOMPARE(q.cycle,p.cycle);
        auto reordered=Plan::read(p.mode,remapMatrix(p.encode(),"A,B,C;D,E,F;G,H,I","D,E,F;A,B,C;G,H,I"));
        QCOMPARE(reordered.byTeam[0],2);QCOMPARE(reordered.byTeam[1],0);
        QCOMPARE(reordered.circuitAt(0),4);QCOMPARE(reordered.circuitAt(1),3);
        auto removed=Plan::read(p.mode,remapMatrix(p.encode(),"A,B,C;D,E,F;G,H,I","D,E,F;G,H,I"));
        QCOMPARE(removed.byTeam[0],2);QCOMPARE(removed.byTeam[1],0);
        auto edited=Plan::read(p.mode,remapMatrix(p.encode(),"A,B,C;D,E,F","A,B,C;D,E,G"));
        QCOMPARE(edited.byTeam[1],2);
        p.circuit=5;QVERIFY(!Plan::read(p.mode,p.encode()).error.isEmpty());
        QVERIFY(!Plan::read("TowerTask",p.encode()).error.isEmpty());
        Plan w("WastesTask");w.tokens={"北","南"};w.tokenSlots={2,4};
        auto ww=Plan::read(w.mode,w.encode());QCOMPARE(ww.tokens[1],QString("南"));QCOMPARE(ww.tokenSlots[0],2);
        QCOMPARE(Plan::read("MatrixTask",{}).circuitAt(0),1);
    }
    void splitIsOptInAndUsesVisibleListRows() {
        for(const QString &tower:QStringList{"Echo","Resonance","Overdrive"}) {
            const auto base=tower+" Tower Team";
            for(int i=0;i<4;++i) {
                QCOMPARE(towerTeamKey(base,false,i),base);
                QCOMPARE(towerTeamKey(base,true,i),i<2?tower+" Tower Upper Team":base);
            }
        }
    }
    void rosterConflictsAndScores() {
        QVERIFY(duplicateMember({{"甲","乙"},{"丙"}}).isEmpty());
        QCOMPARE(duplicateMember({{"甲","乙"},{"乙","丁"}}),QString("乙"));
        QCOMPARE(matrixResultNumber("当前总积分： 12，345",true).value_or(-1),12345);
        QCOMPARE(matrixResultNumber("隊伍得分 2345",false).value_or(-1),2345);
        QVERIFY(!matrixResultNumber("队伍得分 123",true));
        QVERIFY(!matrixResultNumber("当前总积分 12,3",true));
        QVERIFY(!matrixResultNumber("DPS 34214",true));
    }
    void oldCombinationsRemainUnchanged() {
        for(bool f:{false,true}) for(bool automatic:{false,true}) {
            const auto p=endgameStartPolicy("legacy",f,automatic);
            QCOMPARE(p.startWithF,f); QCOMPARE(p.autoCombat,automatic);
            QVERIFY(!p.forceAfterF && !p.recognitionOnly);
        }
    }
    void reorderUsesExplicitIdentityAndPreservesLegacySnapshots(){
        using namespace raid;
        const auto old=upgradeSnapshot("TowerTask",{{"Start with F",true},{"Auto Combat",false}});
        QCOMPARE(old["Battle Start Mode"].toString(),QString("legacy"));
        QVERIFY(!old["Split Tower Teams"].toBool());QVERIFY(old.contains(planKey));QVERIFY(old[planKey].toString().isEmpty());
        for(auto key:towerKeys)QVERIFY(old.value(towerTeamKey(key,true,0)).isString());
        QCOMPARE(upgradeSnapshot("MatrixTask",{{"Battle Start Mode","off"}})["Battle Start Mode"].toString(),QString("off"));
        QVERIFY(upgradeSnapshot("DailyTask2",{}).isEmpty());
        const QString people="A,B,C;A,B,C";
        Plan p("MatrixTask");p.byTeam[0]=2;p.byTeam[1]=4;p.byRound[1]=3;
        QJsonObject move{{"op","move"},{"from",0},{"to",1},{"expected",people}};
        auto out=editMatrix(p.encode(),people,people,move);
        QVERIFY(out);auto q=Plan::read(p.mode,*out);
        QCOMPARE(q.byTeam[0],4);QCOMPARE(q.byTeam[1],2);QCOMPARE(q.byRound[1],3);
        auto removed=editMatrix(q.encode(),people,"A,B,C",{{"op","remove"},{"from",0},{"expected",people}});
        QVERIFY(removed);auto s=Plan::read(p.mode,*removed);
        QCOMPARE(s.byTeam[0],2);QCOMPARE(s.byTeam[1],0);QCOMPARE(s.byRound[1],3);
        move["expected"]="outdated";QVERIFY(!editMatrix(q.encode(),people,people,move));
        move["expected"]=people;move["to"]=8;QVERIFY(!editMatrix(q.encode(),people,people,move));
        move["to"]=0;QVERIFY(!editMatrix(q.encode(),people,"C,B,A;A,B,C",move));
    }
    void existingSnapshotKeepsItsOwnCommittedPlan(){
        using namespace raid;
        for(const auto &mode:QStringList{"TowerTask","WastesTask","MatrixTask"}){
            Plan old(mode);old.cycle="旧队列周期";
            QJsonObject saved{{planKey,old.encode()},{"Battle Start Mode","recognition"}};
            if(mode=="TowerTask")saved["Split Tower Teams"]=false;
            const auto upgraded=upgradeSnapshot(mode,saved);
            QCOMPARE(upgraded.value(planKey),saved.value(planKey));
            auto parsed=Plan::read(mode,upgraded.value(planKey).toString());
            QVERIFY(parsed.error.isEmpty());QCOMPARE(parsed.cycle,QString("旧队列周期"));
            auto corrupted=saved;
            corrupted[planKey]=QJsonObject{{"v",1}};
            QVERIFY(!preflight(mode,Directory{},upgradeSnapshot(mode,corrupted)).isEmpty());
            corrupted[planKey]=Plan(mode=="TowerTask"?"WastesTask":"TowerTask").encode();
            QVERIFY(!preflight(mode,Directory{},upgradeSnapshot(mode,corrupted)).isEmpty());
        }
    }
    void explicitOffNeverHandsOff(){
        for(bool start:{false,true})for(bool automatic:{false,true}){
            const auto off=endgameStartPolicy("off",start,automatic);
            QVERIFY(!off.startWithF&&!off.autoCombat&&!off.forceAfterF&&!off.recognitionOnly);
        }
        QCOMPARE(selectedBattleMode("recognition","recognition"),QString("off"));
        QCOMPARE(selectedBattleMode("forced_f","forced_f"),QString("off"));
        QCOMPARE(selectedBattleMode("forced_f","recognition"),QString("recognition"));
        for(const auto &mode:QStringList{"TowerTask","MatrixTask","WastesTask"})
            QVERIFY(raid::preflight(mode,raid::Directory{},{{"Battle Start Mode","off"}}).contains("关闭"));
    }
    void explicitModesAreIndependentOfOldValues() {
        for(bool f:{false,true}) for(bool automatic:{false,true}) {
            auto p=endgameStartPolicy("recognition",f,automatic);
            QVERIFY(!p.startWithF && p.autoCombat && p.recognitionOnly && !p.forceAfterF);
            p=endgameStartPolicy("forced_f",f,automatic);
            QVERIFY(p.startWithF && p.autoCombat && p.forceAfterF && !p.recognitionOnly);
        }
    }
};
QTEST_GUILESS_MAIN(EndgamePolicyTests)
#include "test_endgame_policy.moc"
