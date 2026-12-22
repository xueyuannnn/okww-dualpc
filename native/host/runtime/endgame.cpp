#include "tower_screen.hpp"
#include "endgame.hpp"
#include "endgame_policy.hpp"
#include "endgame_plan.hpp"
#include "matrix_run.hpp"
#include "matrix_start.hpp"
#include "wastes_driver.hpp"
#include "raid_exit.hpp"
#include "raid_revival_policy.hpp"
#include "diagnostics.hpp"
#include "wastes_recovery.hpp"
#include "wastes_portal_marker.hpp"
#include "wastes_portraits.hpp"
#include "seasonal_intel.hpp"
#include "interaction.hpp"
#include "navigation.hpp"
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <algorithm>
#include <array>

namespace okww::runtime {
namespace {

struct EndgameCombatConfig {
    bool startWithF = true;
    bool autoCombat = true;
    bool forceAfterF = false;
    bool recognitionOnly = false;
    double fDelay = 0.0;
    double fGrace = 8.0;
    bool autoCloseIntro = true;
    int retryCount = 1;
};

EndgameCombatConfig readCombatConfig(const QJsonObject &group) {
    EndgameCombatConfig cfg;
    cfg.startWithF = group.value("Start with F").toBool(true);
    cfg.autoCombat = group.value("Auto Combat").toBool(true);
    const auto policy=endgameStartPolicy(group.value("Battle Start Mode").toString("legacy"),cfg.startWithF,cfg.autoCombat);
    cfg.startWithF=policy.startWithF; cfg.autoCombat=policy.autoCombat;
    cfg.forceAfterF=policy.forceAfterF; cfg.recognitionOnly=policy.recognitionOnly;
    cfg.fDelay = std::clamp(group.value("F Start Delay").toDouble(0.0), 0.0, 10.0);
    cfg.fGrace = std::clamp(group.value("F Grace Timeout").toDouble(8.0), 0.0, 30.0);
    cfg.autoCloseIntro = group.value("Auto Close Abyss Character Intro").toBool(true);
    cfg.retryCount = std::clamp(group.value("Retry Count").toInt(1), 0, 5);
    return cfg;
}

class EndgameRunner {
    TaskContext &c_;
    CombatSession &combat_;
    Navigation nav_;
    WorldInteraction world_;
    bool preparedOnly_=false;

  public:
    EndgameRunner(TaskContext &c, CombatSession &combat) : c_(c), combat_(combat), nav_(c), world_(c) {}

    bool waitForGameEntry(const raid::sea::Screen &initial, bool waitOnDesktop=false) {
        using namespace raid::exitflow;
        const bool recognized=gameLoginEntry(initial)&&!raidRetryPrompt(initial)&&
            !raid::sea::destructivePrompt(initial);
        if(!recognized&&!(waitOnDesktop&&(c_.frame.empty()||remoteToolbarOrDesktop(initial))))return false;
        if(c_.info)c_.info("等待进入游戏","等待启动器或登录完成，再开始所选任务");
        c_.state->loggedIn=false;
        double nextLauncherCheck=0.;
        nav_.waitForRaidStartup([&]{
            const auto page=readWastesScreen(false,false,false);
            if(officialLauncherEntry(page)){
                if(c_.execution.now()<nextLauncherCheck)return RaidStartupScene::WaitForCapture;
                nextLauncherCheck=c_.execution.now()+4.;
                return RaidStartupScene::CheckLogin;
            }
            if(c_.frame.empty()||remoteToolbarOrDesktop(page))return RaidStartupScene::WaitForCapture;
            const auto scene=classify(page).state;
            const auto handoff=dailyExitStep(page).action;
            if((scene!=State::Unknown&&scene!=State::Unsafe)||handoff!=DailyExit::None||
               dailySeaArenaEscapeCue(page)||raid::matrix::dailyPrestartEscapeCue(page))
                return RaidStartupScene::Ready;
            return RaidStartupScene::CheckLogin;
        });
        return true;
    }

    void prepareGameTaskStartup() {
        waitForGameEntry(readWastesScreen(),true);
        if(!c_.inTeam()&&
           c_.task!="WastesTask"&&c_.task!="TowerTask"&&c_.task!="MatrixTask"&&
           c_.task!="DailyTask"&&c_.task!="DailyTask2"){
            const auto state=raid::exitflow::classify(readWastesScreen()).state;
            if(state==raid::exitflow::State::SeaRecap||
               state==raid::exitflow::State::SeaUnlock||
               state==raid::exitflow::State::SeaMap||
               state==raid::exitflow::State::SeaDetail||
               state==raid::exitflow::State::SeaSelector){
                if(c_.info)c_.info("启动检查","检测到停留在冥歌海墟界面，先安全退出再执行任务");
                leaveKnownRaid(c_.task,false);
            }
        }
    }

    void waitForStartup(const QString &taskId) {
        TaskScope scope(c_, taskId);
        waitForGameEntry(readWastesScreen());
        bool reported = false;
        nav_.waitForRaidStartup([&] {
            namespace sea = raid::sea;
            using namespace raid::exitflow;
            const auto screen = readWastesScreen(false, false, false);
            const bool foreign = c_.frame.empty() || remoteToolbarOrDesktop(screen);
            if (!foreign) {
                const auto page = classify(screen).state;
                const auto exit = dailyExitStep(screen).action;
                if ((page != State::Unknown && page != State::Unsafe) ||
                    (exit != DailyExit::None && exit != DailyExit::Stop) ||
                    sea::recordReviewHeading(screen) || sea::result(screen) != sea::Result::None ||
                    matrixTeamShell(screen) || raid::matrix::resumeArenaShell(screen))
                    return RaidStartupScene::Ready;
            }
            if (!reported && c_.info && (foreign || !c_.inTeam())) {
                reported = true;
                c_.info("等待进入游戏", "已启动任务，等待游戏登录或识别可接续的副本画面");
            }
            return foreign ? RaidStartupScene::WaitForCapture : RaidStartupScene::CheckLogin;
        });
    }

    QString joinedText(double x1, double y1, double x2, double y2) const {
        const auto lines = c_.text(x1, y1, x2, y2);
        QStringList parts;
        parts.reserve(lines.size());
        for (const auto &line : lines)
            parts.append(line.text.trimmed());
        return parts.join(' ');
    }

    std::optional<TextLine> findText(double x1, double y1, double x2, double y2,
                                     const QRegularExpression &pattern) const {
        return matchingText(c_.text(x1, y1, x2, y2), pattern.pattern());
    }

    bool clickText(double x1, double y1, double x2, double y2, const QRegularExpression &pattern,
                   double after = 1.0) const {
        if (const auto line = findText(x1, y1, x2, y2, pattern)) {
            c_.click(line->center(), after);
            return true;
        }
        return false;
    }

    bool countdownActive() const {
        const auto area = relativeBox(c_.frame, 1820. / 3840., 266. / 2160., 2100. / 3840., 340. / 2160.);
        if (area.width() <= 0 || area.height() <= 0)
            return false;
        const double white = colorPercentage(c_.frame, area, {200, 200, 200}, {255, 255, 255});
        if (white < 0.03)
            return false;
        return matchingText(c_.text(area), QStringLiteral("\\d{1,2}")).has_value();
    }

    bool dismissDestructiveDialogIfVisible() const {
        const auto dialog = joinedText(0.20, 0.25, 0.80, 0.75);
        if (!dialog.contains(QRegularExpression("重置|清空|清除|放弃|重置全部")))
            return false;
        const QRegularExpression cancel(QStringLiteral("^\\s*取消\\s*$"));
        std::optional<QPointF> button;
        for (const auto &line : c_.text(0.20, 0.25, 0.80, 0.75)) {
            if (!cancel.match(line.text).hasMatch()) continue;
            if (button) throw NavigationFailure("检测到多个取消按钮，已停止且未点击");
            button = line.center();
        }
        if (!button) throw NavigationFailure("检测到重置或放弃提示，未识别取消按钮，已停止且未点击");
        c_.click(*button, 0.8);
        return true;
    }

    static QStringList parseMembers(const QString &raw) {
        QStringList out;
        for (const auto &part : raw.split(QRegularExpression("[\\s,，、/|]+"), Qt::SkipEmptyParts)) {
            const auto trimmed = part.trimmed();
            if (!trimmed.isEmpty() && !out.contains(trimmed))
                out.append(trimmed);
            if (out.size() >= 3)
                break;
        }
        return out;
    }

    static QVector<QStringList> parseTeamList(const QString &raw) {
        QVector<QStringList> teams;
        for (const auto &teamRaw : raw.split(QRegularExpression("[;；\\n]+"), Qt::SkipEmptyParts)) {
            const auto members = parseMembers(teamRaw);
            if (!members.isEmpty())
                teams.append(members);
        }
        return teams;
    }

    QString selectTowerPortraits(const raid::Directory &roster,const QStringList &members,
                                 const std::function<bool()> &verifiedPage) const {
        using raid::tower::Edit;
        if(members.isEmpty())return {};
        raid::matrix::Faces faces;
        if(faces.load(roster,raid::matrix::Faces::directory(),true)<3)return "未加载足够的角色头像，未修改编队";
        QStringList wanted;
        for(const auto &member:members){
            const auto id=roster.id(member);
            if(id.isEmpty())return "计划队员不在角色目录";
            wanted<<id;
        }
        const auto formation=[&]{
            return verifiedPage()&&findText(.06,.105,.225,.168,
                QRegularExpression("^(角色列表|角色選擇|角色选择)$")).has_value();
        };
        const auto describe=[&](const QStringList &ids){
            QStringList names;
            for(const auto &id:ids)names<<roster.display.value(id,id);
            return names.join("、");
        };
        if(!formation())return "未核对本层角色列表，未修改编队";
        auto have=raid::tower::team(c_.frame,faces);
        if(!have)return "场上头像未能完整核实，未改动现有编队";
        int edits=0;
        for(int n=0;n<7;++n){
            const auto work=raid::tower::nextEdit(*have,wanted);
            if(work.kind==Edit::Done){
                if(edits&&c_.info)c_.info("逆境深塔","已按保存方案核对编队："+describe(wanted));
                return {};
            }
            if(work.kind==Edit::Unknown)return "编队槽位不明确，未启动挑战";
            const auto name=roster.display.value(work.id,work.id);
            const auto confirm=[&](const QStringList &expect){
                int count=0;quint64 last=0;
                for(int watch=0;watch<9;++watch){
                    c_.execution.checkpoint();c_.refresh();
                    if(!formation())return false;
                    const auto after=raid::tower::team(c_.frame,faces);
                    if(after&&*after==expect&&(!last||last!=c_.frameVersion)){
                        last=c_.frameVersion;
                        if(++count>=2)return true;
                    }else if(!after||*after!=expect){count=0;last=0;}
                    c_.sleep(.23);
                }
                return false;
            };
            if(work.kind==Edit::Remove){
                // The game can hide or gray out an exhausted unit in the
                // scrolling roster while its inherited team slot is still shown.
                // Click that exact, independently verified filled slot first.
                c_.refresh();
                if(!formation()||raid::tower::team(c_.frame,faces)!=have)
                    return "原队伍发生变化，未操作";
                const std::array<double,3> xs{1386./2560.,1545./2560.,1700./2560.};
                if(c_.info)c_.info("深塔编队","在已核实的队伍槽位尝试移除："+name);
                c_.clickRelative(xs.at(have->size()-1),1106./1440.,.30);
                if(confirm(work.after)){have=work.after;++edits;continue;}
                if(!formation()||raid::tower::team(c_.frame,faces)!=have)
                    return "移除后的槽位未核实："+name+"，没有开战";
                // No change: safely try the same known role from the roster.
            }
            std::optional<QPointF> hit;
            raid::tower::RosterSweep sweep;
            for(int watch=0;watch<30;++watch){
                c_.execution.checkpoint();c_.refresh();
                if(!formation())return "编队页发生变化，未启动挑战";
                if(work.kind==Edit::Remove){
                    const auto slot=QString::number(have->size());
                    const auto selectedCards=raid::tower::selectedBadgeCells(c_.frame);
                    if(have->size()==1&&selectedCards.size()==1){
                        hit=selectedCards.front().card;
                    }else for(const auto &badge:selectedCards){
                        const auto words=c_.textScaled(badge.area,.64,3.);
                        if(words.size()!=1||raid::sea::clean(words.front().text)!=slot)continue;
                        if(hit)return "已选角色编号重复，未点击："+name;
                        hit=badge.card;
                    }
                    if(hit){
                        if(c_.info)c_.info("深塔编队","已用选中编号核对暗化角色卡："+name);
                        break;
                    }
                }
                const auto cards=raid::matrix::cards(c_.frame,faces);
                for(const auto &card:cards){
                    if(card.id!=work.id)continue;
                    const auto at=QPointF((card.x+90.)/2560.,(card.y+96.)/1440.);
                    if(at.x()<.05||at.x()>.378||at.y()<.185||at.y()>.856)continue;
                    if(hit)return "同一角色出现多张候选卡，未点击："+name;
                    hit=at;
                }
                if(!hit&&work.kind==Edit::Add){
                    QList<QPair<QString,QPointF>> labels;
                    for(const auto &line:c_.text(.046,.17,.38,.859)){
                        const auto p=line.center();
                        labels<<qMakePair(line.text,QPointF(p.x()/c_.frame.cols,p.y()/c_.frame.rows));
                    }
                    for(const auto &card:raid::tower::labelCards(c_.frame,faces,labels)){
                        if(card.id!=work.id)continue;
                        const auto at=QPointF((card.x+90.)/2560.,(card.y+96.)/1440.);
                        if(at.y()<.185||at.y()>.856)continue;
                        if(hit)return "角色卡标记不唯一，未点击："+name;
                        hit=at;
                    }
                }
                if(hit)break;
                QStringList signature;
                for(const auto &card:cards)signature<<card.id+QString::number(card.y);
                const auto thumb=raid::tower::rosterThumb(c_.frame);
                const auto step=sweep.next(thumb,signature.join("|"));
                if(qEnvironmentVariable("OKWW_QA_TOWER_CURRENT_RIGHT4")=="1"&&
                   thumb&&thumb->atTop()&&c_.info&&!c_.runtimeDataDir.isEmpty()){
                    const auto path=c_.runtimeDataDir+"/tower-roster-top-"+QString::number(n)+".png";
                    if(!QFileInfo::exists(path)){
                        const auto &frame=c_.frame;
                        QImage(frame.data,frame.cols,frame.rows,qsizetype(frame.step[0]),QImage::Format_BGR888).save(path);
                    }
                }
                if(qEnvironmentVariable("OKWW_QA_TOWER_CURRENT_RIGHT4")=="1"&&c_.info)
                    c_.info("深塔找人验收",name+QString(" · %1 / %2").arg(int(step))
                        .arg(thumb?QString::number(thumb->top,'f',3):QString("无滚动条")));
                using Sweep=raid::tower::RosterSweep;
                if(step==Sweep::Stop)break;
                if(step==Sweep::DragTop&&thumb){
                    const auto px=[&](QPointF point){return QPointF(point.x()*c_.frame.cols,point.y()*c_.frame.rows);};
                    c_.input.swipe(px(thumb->center()),px(thumb->moveToTop()),350,.40);
                }else{
                    c_.input.scroll(step==Sweep::Up?4:-2,QPointF(c_.frame.cols*.19,c_.frame.rows*.50));
                    c_.sleep(.44);
                }
            }
            if(!hit)return "未找到可复核的角色卡："+name;
            // The action must agree with the independently observed ordered
            // portraits, including the old tail member before removing it.
            const auto still=raid::tower::team(c_.frame,faces);
            if(!still||*still!=*have)return "点击前场上编队变化，未操作";
            const bool removing=work.kind==Edit::Remove;
            if(!edits&&removing&&c_.info)c_.info("逆境深塔",
                "游戏沿用上场队伍："+describe(*have)+"；将按已保存方案换成："+describe(wanted));
            c_.clickRelative(hit->x(),hit->y(),.38);
            int stable=0;quint64 last=0;
            for(int watch=0;watch<10;++watch){
                c_.execution.checkpoint();c_.refresh();
                if(!formation())return "角色操作后未核对本层编队页";
                const auto after=raid::tower::team(c_.frame,faces);
                if(after&&*after==work.after&&(!last||last!=c_.frameVersion)){
                    last=c_.frameVersion;
                    if(++stable>=2)break;
                }else if(!after||*after!=work.after){stable=0;last=0;}
                c_.sleep(.25);
            }
            if(stable<2)return (removing?"未确认移除 ":"已点击角色，但未核实入队槽位：")+name+"，没有开战";
            have=work.after;++edits;
        }
        return "超出编队校验次数，未启动挑战";
    }

    bool selectFormationTeam(const QStringList &members) const {
        if (members.isEmpty())
            return true;
        int matchedCount = 0;
        QStringList remaining = members;
        for (int page = 0; page < 6 && !remaining.isEmpty(); ++page) {
            c_.refresh();
            const auto lines = c_.text(0.02, 0.14, 0.45, 0.90);
            bool clickedAny = false;
            for (int i = remaining.size() - 1; i >= 0; --i) {
                const QString &target = remaining[i];
                for (const auto &line : lines) {
                    if (line.text.contains(target, Qt::CaseInsensitive)) {
                        c_.click(line.center(), 0.35);
                        remaining.removeAt(i);
                        ++matchedCount;
                        clickedAny = true;
                        break;
                    }
                }
            }
            if (!remaining.isEmpty() && !clickedAny) {
                c_.input.scroll(-4, QPointF(c_.frame.cols * 0.20, c_.frame.rows * 0.50));
                c_.sleep(0.5);
            }
        }
        if (c_.info) {
            c_.info("自动编队", QString("目标 %1：识别并点击 %2/%3 名，游戏内编队尚未确认%4")
                                      .arg(members.join("/"))
                                      .arg(matchedCount)
                                      .arg(members.size())
                                      .arg(remaining.isEmpty() ? QString{} : "；未识别：" + remaining.join("/")));
        }
        return remaining.isEmpty();
    }

    void closeAbyssIntroIfNeeded(bool enabled) const {
        if (!enabled)
            return;
        for (int i = 0; i < 4; ++i) {
            if (c_.inTeam())
                return;
            if (const auto btn = c_.findAny({"close_btn", "gray_close"})) {
                c_.click(*btn, 0.5);
                continue;
            }
            if (joinedText(0.10, 0.05, 0.90, 0.90).contains(QRegularExpression("角色特性|特性介绍|点击空白处关闭"))) {
                c_.clickRelative(0.942, 0.058, 0.5);
                continue;
            }
            c_.sleep(0.4);
        }
    }

    // The same observation-driven exit is used before entering another mode
    // and after scoring. Do not send Esc to an unclassified screen.
    bool leaveKnownRaid(const QString &destination,bool finishing=false){
        using S=raid::exitflow::State;
        S previous=S::Unknown;
        bool actionTaken=false;
        int actions=0;
        int retriesOnScene=0;
        double lastAction=0.;
        const double until=c_.execution.now()+48.;
        for(;;){
            c_.execution.checkpoint();
            const auto screen=readWastesScreen();
            const auto step=raid::exitflow::classify(screen);
            if(step.state==S::Guide)return true;
            bool stay=raid::exitflow::belongs(step.state,destination)&&
                      step.state!=S::MatrixScore&&step.state!=S::TowerResult&&
                      step.state!=S::MatrixSeason&&step.state!=S::TowerRegions;
            if(stay&&destination=="MatrixTask"){
                const bool stable=c_.profile.raidConfig(destination).value("Run Stable Protocol").toBool(true);
                stay=raid::exitflow::matrixExitHeader(screen).matches(stable);
            }
            if(!finishing&&stay)return true;
            if(step.state==S::Unsafe&&destination=="MatrixTask"&&raid::exitflow::matrixTeamShell(screen))
                throw NavigationFailure("终焉矩阵：保留现场：看到了队伍页面，但协议标题未核实；未按返回。");
            if(step.state==S::Unsafe||step.state==S::TowerRecord||
               (finishing&&raid::exitflow::raidRetryPrompt(screen)))
                throw NavigationFailure("未核对安全退出，保留当前确认画面，未点击");
            if(step.state==S::Unknown){
                const bool arena=countdownActive()||raid::exitflow::matrixArenaScore(screen)||
                    raid::sea::rayKeyObjective(screen)||
                    raid::sea::lowerPortalGoal(screen)||
                    raid::exitflow::at(screen,0.,.19,.28,.37,
                        "(?:残响之塔|殘響之塔|深境之塔|回音之塔)[·•—-]?第[一二三四1-4][层層]").has_value();
                if(arena&&!actionTaken&&!finishing)
                    throw NavigationFailure("仍在挑战场内，未开启新副本或放弃当前挑战");
                if(!arena&&nav_.inWorld())return true;
                if(!actionTaken&&!finishing)return false;
            }else if(step.state!=previous||!actionTaken){
                if(++actions>9)break;
                if(step.state==S::WorldConfirm&&destination=="MatrixTask"&&!finishing){
                    const auto version=c_.frameVersion;
                    c_.sleep(.25);
                    const auto verified=raid::exitflow::classify(readWastesScreen());
                    const auto point=raid::exitflow::verifiedMatrixWorldExit(step,verified);
                    if(c_.frameVersion<=version||!point)
                        throw NavigationFailure("终焉矩阵：保留现场：未复核返回大世界提示，未点击。");
                    if(c_.info)c_.info("终焉矩阵","两帧核对返回大世界提示；确认离开前一页面，再打开索拉指南。");
                    c_.clickRelative(point->x(),point->y(),.55);
                }
                else if(raid::exitflow::isGameMenu(step.state)||step.state==S::WorldMap){
                    const auto version=c_.frameVersion;
                    c_.execution.wait(.25);
                    const auto verified=raid::exitflow::classify(readWastesScreen());
                    if(c_.frameVersion<=version||verified.state!=step.state){
                        if(!actionTaken&&!finishing) return false;
                        if(c_.execution.now()>=until)break;
                        continue;
                    }
                    c_.key("esc",.60);
                }
                else if(step.click)c_.clickRelative(step.click->x(),step.click->y(),.55);
                else if(step.escape)c_.key("esc",.55);
                else break;
                previous=step.state;lastAction=c_.execution.now();actionTaken=true;retriesOnScene=0;
            }else if(step.escape&&!raid::exitflow::isGameMenu(step.state)&&step.state!=S::WorldMap&&retriesOnScene==0&&c_.execution.now()-lastAction>3.){
                // Only retry Esc on the same independently reverified menu.
                // Never repeat a confirmation or a coordinate click.
                ++retriesOnScene;
                if(++actions>9)break;
                c_.key("esc",.7);
                lastAction=c_.execution.now();
            }else if(c_.execution.now()-lastAction>13.)break;
            if(c_.execution.now()>=until)break;
            c_.sleep(.32);
        }
        throw NavigationFailure("等待副本退出超时，当前画面未核对，不重复确认、不重开");
    }

    void finishRaidNavigation(const QString &mode){
        if(preparedOnly_||qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1")return;
        // Legacy finish probes can deliberately be used to preserve the scoreboard.
        if(qEnvironmentVariable("OKWW_QA_RESUME_SEA_TEST_ARENA")=="1")return;
        leaveKnownRaid({},true);
        c_.state->pendingRaidExit.clear();
        if(c_.info)c_.info("高难副本",mode+QStringLiteral(" · 已核对退出到索拉指南或大世界"));
    }


    void prepareDailyHandoff(bool switchingRaid=false){
        using namespace raid::exitflow;
        const bool pending=!c_.state->pendingRaidExit.isEmpty();
        const auto blocked=[switchingRaid]() {
            throw ExecutionFailure(switchingRaid?
                "未确认能安全离开当前副本，未启动新副本，也未重新挑战。":
                "每日任务未开始：仍在高难副本，未确认安全退出。请先在游戏中退出副本或返回大世界，再启动每日任务。",
                raid::dailyRaidExitUnconfirmed);
        };
        auto screen=readWastesScreen();
        // Matrix's two pre-challenge objectives identify its arena before
        // the party HUD appears. A timer or bare ray-key objective alone
        // still cannot identify a raid or authorize a click.
        const auto identifyArena=[&](const raid::sea::Screen &page) {
            if(raid::matrix::dailyPrestartEscapeCue(page))return DailyExit::MatrixCombatPause;
            if(dailySeaArenaEscapeCue(page))return DailyExit::SeaCombatPause;
            if(classify(page).state!=State::Unknown||raidRetryPrompt(page)||
               at(page,.18,.24,.40,.40,"^(提示|退出确认|退出確認|确认离开|確認離開)$"))return DailyExit::None;
            if(matrixArenaScore(page)&&countdownActive())
                return DailyExit::MatrixCombatPause;
            if(dailySeaArenaEscapeCue(page,countdownActive()))return DailyExit::SeaCombatPause;
            return DailyExit::None;
        };
        const auto verifiedDailyStart=[&](const raid::sea::Screen &page) {
            const auto scene=classify(page).state;
            if(scene==State::Guide)return !raidRetryPrompt(page);
            return scene==State::Unknown&&!raidRetryPrompt(page)&&!countdownActive()&&nav_.inWorld();
        };
        if(!switchingRaid&&waitForGameEntry(screen))screen=readWastesScreen();
        // Cold app launches do not have a pending raid flag. Never enter
        // generic Daily navigation on that basis alone. During loading,
        // silently observe up to 12 seconds, without touching the game.
        auto first=dailyExitStep(screen,pending);
        auto firstArena=first.click?DailyExit::None:identifyArena(screen);
        auto ready=first.action==DailyExit::None&&verifiedDailyStart(screen);
        const double startupDeadline=c_.execution.now()+12.;
        while(first.action==DailyExit::None&&firstArena==DailyExit::None&&!ready&&
              c_.execution.now()<startupDeadline){
            c_.sleep(.35);
            screen=readWastesScreen();
            if(!switchingRaid&&waitForGameEntry(screen))screen=readWastesScreen();
            first=dailyExitStep(screen,pending);
            firstArena=first.click?DailyExit::None:identifyArena(screen);
            ready=first.action==DailyExit::None&&verifiedDailyStart(screen);
        }
        // Wait for a separate capture frame; do not reuse an interrupted
        // challenge's last still image or a transitioning animation.
        const auto frame=c_.frameVersion;
        c_.sleep(.3);
        screen=readWastesScreen();
        if(c_.frameVersion==frame)blocked();
        auto now=dailyExitStep(screen,pending);
        if(firstArena!=DailyExit::None&&identifyArena(screen)==firstArena){
            // The two arena observations authorize one ESC, not a click. The
            // same, mode-specific return dialog must appear in two fresh frames.
            auto seq=c_.frameVersion;
            c_.key("esc",.60);
            first={};
            const double until=c_.execution.now()+7.;
            do {
                c_.execution.checkpoint();
                const auto page=readWastesScreen();
                if(c_.frameVersion>seq){
                    seq=c_.frameVersion;
                    now=dailyExitStep(page,pending);
                    if(now.action==firstArena&&now.click&&first.click&&
                       QLineF(*now.click,*first.click).length()<=.022)break;
                    first=now.action==firstArena?now:DailyExitStep{};
                    now={};
                }
                c_.sleep(.26);
            }while(c_.execution.now()<until);
            if(now.action!=firstArena||!now.click)blocked();
        }
        if(ready&&now.action==DailyExit::None&&verifiedDailyStart(screen)){
            c_.state->pendingRaidExit.clear();return;
        }
        if(!switchingRaid&&first.action==DailyExit::None&&now.action==DailyExit::None&&
           firstArena==DailyExit::None)
            throw ExecutionFailure("每日任务未开始：未确认已进入游戏大世界或可接续的游戏页面。",
                                   raid::dailyRaidExitUnconfirmed);
        if(first.action!=now.action || now.action==DailyExit::None||now.action==DailyExit::Stop)blocked();
        if(c_.info)c_.info(switchingRaid?"副本切换":"每日任务切换","先安全退出高难副本，不重新挑战");
        try{
            if(now.action==DailyExit::SeaCombatPause||now.action==DailyExit::MatrixCombatPause){
                if(!first.click||!now.click||
                   QLineF(*first.click,*now.click).length()>.022)blocked();
                auto seen=c_.frameVersion;
                c_.clickRelative(now.click->x(),now.click->y(),.60);
                const QString mode=now.action==DailyExit::SeaCombatPause?"WastesTask":"MatrixTask";
                const double deadline=c_.execution.now()+9.;
                bool left=false;
                do {
                    c_.execution.checkpoint();
                    const auto next=readWastesScreen();
                    if(c_.frameVersion>seen){
                        seen=c_.frameVersion;
                        const auto state=classify(next).state;
                        const auto action=dailyExitStep(next,true).action;
                        if(state==State::Guide||(action==DailyExit::KnownMenu&&belongs(state,mode))||
                           (state==State::WorldConfirm&&action==DailyExit::KnownMenu)||
                           (state==State::Unknown&&action==DailyExit::None&&
                            !countdownActive()&&nav_.inWorld())) {
                            left=true;
                            break;
                        }
                    }
                    c_.sleep(.30);
                }while(c_.execution.now()<deadline);
                if(!left)blocked();
            }else if(now.action==DailyExit::TowerArena || now.action==DailyExit::TowerPause){
                if(!returnFromInterruptedTower())blocked();
            }else if(now.action==DailyExit::TowerSettlement){
                if(!resumeTowerSettlement())blocked();
            }
            if(!leaveKnownRaid({},true))blocked();
        }catch(const NavigationFailure &){
            blocked();
        }catch(const ExecutionFailure &){
            blocked();
        }
        c_.state->pendingRaidExit.clear();
        if(c_.info)c_.info(switchingRaid?"副本切换":"每日任务切换",
            switchingRaid?"已核对返回游戏主场景，继续目标副本":"已核对返回大世界或索拉指南，开始每日任务");
    }

    bool openPeriodicChallenge(const QRegularExpression &modeName) {
        using namespace raid::exitflow;
        const QString destination=c_.task;
        const auto initial=readWastesScreen();
        const auto action=dailyExitStep(initial);
        const auto source=
            action.action==DailyExit::TowerArena||action.action==DailyExit::TowerPause||action.action==DailyExit::TowerSettlement
                ?QStringLiteral("TowerTask"):
            action.action==DailyExit::SeaCombatPause||dailySeaArenaEscapeCue(initial)
                ?QStringLiteral("WastesTask"):
            action.action==DailyExit::MatrixCombatPause||raid::matrix::dailyPrestartEscapeCue(initial)||matrixArenaScore(initial)
                ?QStringLiteral("MatrixTask"):QString{};
        if(!source.isEmpty()&&source!=destination)prepareDailyHandoff(true);
        const auto inputDeadline=c_.execution.now()+12.;
        while(c_.execution.now()<inputDeadline&&remoteToolbarOrDesktop(readWastesScreen()))
            c_.sleep(.35);
        leaveKnownRaid(destination);
        if (findText(0.0, 0.0, 0.42, 0.12, modeName))
            return true;
        if (!findText(0.0, 0.0, 0.42, 0.12, QRegularExpression("周期挑战|週期挑戰"))) {
            const QRegularExpression bookPage("索拉指南|周期挑战|週期挑戰|活跃行迹|活躍行跡|素材获取|素材獲取|每周挑战|每週挑戰");
            auto bookVisible=[&]{
                const auto current=readWastesScreen();
                return !remoteToolbarOrDesktop(current)&&raid::sea::unique(current,[&](const auto &w){
                    return w.x()<.42&&w.y()<.12&&bookPage.match(w.text).hasMatch();
                }).has_value();
            };
            if(!bookVisible()){
                if(c_.task=="MatrixTask" || c_.streamedCapture || c_.cloudGame()){
                    // Window and cloud sources may show the desktop, a covered
                    // viewport, or an unrelated page. Never send recovery keys
                    // until we independently see the game world or guide.
                    if(!nav_.inWorld()){
                        // This is a recognition timeout, not a forced wait.
                        // A verified world/guide continues immediately.
                        const double until=c_.execution.now()+12.;
                        bool returned=false;
                        while(c_.execution.now()<until){
                            c_.sleep(.35);
                            if(leaveKnownRaid(c_.task)||bookVisible()){returned=true;break;}
                        }
                        if(!returned||(!bookVisible()&&!nav_.inWorld())) {
                            const auto mode=c_.task=="MatrixTask" ? QStringLiteral("终焉矩阵") :
                                            c_.task=="TowerTask" ? QStringLiteral("逆境深塔") :
                                            QStringLiteral("冥歌海墟");
                            if (c_.diagnostic) {
                                c_.diagnostic("高难副本入口未确认", {{"mode",mode},
                                    {"unverified_recovery_input_sent",false},{"desktop_mode",c_.desktopRecognitionMode},
                                    {"browser_capture",c_.cloudGame()},
                                    {"party_visible",c_.inTeam()}});
                            }
                            throw NavigationFailure(mode+"：保留现场：未确认大世界、索拉指南或安全退出提示。请在画面预览中核对是否只显示游戏、是否有其他窗口遮挡。");
                        }
                    }
                }else nav_.ensureMain(30., true, true);
            }
            for(int attempt=0;!bookVisible()&&attempt<2;++attempt){
                c_.key(c_.hotkey("Guidebook Key",c_.hotkey("索拉指南","f2")),1.1);
                const double until=c_.execution.now()+3.;
                while(c_.execution.now()<until&&!bookVisible()){c_.execution.checkpoint();c_.sleep(.2);}
            }
            if(!bookVisible())return false;
            static const std::array<double, 6> tabYs{0.424, 0.299, 0.549, 0.178, 0.674, 0.799};
            bool onPeriodic = findText(0.0, 0.0, 0.42, 0.12, QRegularExpression("周期挑战|週期挑戰")).has_value();
            for (double y : tabYs) {
                if (onPeriodic)
                    break;
                if(!bookVisible())return false;
                c_.clickRelative(0.039, y, 0.8);
                onPeriodic = findText(0.0, 0.0, 0.42, 0.12, QRegularExpression("周期挑战|週期挑戰")).has_value() ||
                             findText(0.09, 0.12, 0.36, 0.45, modeName).has_value();
            }
            if (!onPeriodic)
                return false;
        }
        auto page=readWastesScreen();
        if(!periodicGuide(page))return false;
        const auto target=raid::sea::unique(page,[&](const auto &w){
            return w.x()>.08&&w.x()<.37&&w.y()>.12&&w.y()<.45&&modeName.match(w.text).hasMatch();
        });
        if(!target)return false;
        const auto seen=c_.frameVersion;
        c_.sleep(.28);page=readWastesScreen();
        const auto recheck=raid::sea::unique(page,[&](const auto &w){
            return w.x()>.08&&w.x()<.37&&w.y()>.12&&w.y()<.45&&modeName.match(w.text).hasMatch();
        });
        if(c_.frameVersion<=seen||!periodicGuide(page)||!recheck||
           QLineF(recheck->at,target->at).length()>.023)return false;
        c_.clickRelative(recheck->x(),recheck->y(),.72);
        const bool seaTask=destination=="WastesTask";
        // Keep the matrix protocol-specific flow downstream; require its
        // title/button pair to be visible before handing the guide to it.
        const bool matrixTask=destination=="MatrixTask";
        const auto zone=c_.profile.value("WastesTask","Target Zone","Forbidden").toString();
        const bool stable=c_.profile.raidConfig(destination).value("Run Stable Protocol").toBool(true);
        const char *portal=matrixTask?(stable?"^(稳态协议|穩態協議)$":"^(奇点扩张|奇點擴張)$"):
                           seaTask?(zone=="Regen"?"^再生海域$":"^禁忌海域$"):"^(深境区|深境區)$";
        auto arrived=[&](const raid::sea::Screen &s){
            if(remoteToolbarOrDesktop(s))return false;
            if(seaTask)return raid::sea::isMap(s)||raid::sea::seasonRecap(s)||raid::sea::tokenUnlockOverlay(s);
            return !matrixTask&&(classify(s).state==State::TowerRegions||
                   classify(s).state==State::TowerOverview||classify(s).state==State::TowerFloor);
        };
        const double selectBy=c_.execution.now()+8.;
        quint64 last=0;
        std::optional<QPointF> first;
        bool selected=false;
        do {
            page=readWastesScreen();
            if(arrived(page))return true;
            if(c_.frameVersion>last){
                last=c_.frameVersion;
                if(matrixTask&&periodicGuide(page)&&
                   (periodicPortal(page,"^(稳态协议|穩態協議)$")||periodicPortal(page,"^(奇点扩张|奇點擴張)$"))){
                    // matrix::Run checks the configured protocol and title
                    // again immediately before its own input.
                    return true;
                }
                const auto next=periodicPortal(page,portal);
                if(next&&first&&QLineF(*first,*next).length()<=.023){
                    if(matrixTask)return true;
                    c_.clickRelative(next->x(),next->y(),.75);
                    selected=true;
                    break;
                }
                first=next;
            }
            c_.sleep(.30);
        }while(c_.execution.now()<selectBy);
        if(!selected)return false;
        const double arriveBy=c_.execution.now()+12.;
        do {
            page=readWastesScreen();
            if(arrived(page))return true;
            if(raid::sea::destructivePrompt(page))return false;
            c_.sleep(.30);
        }while(c_.execution.now()<arriveBy);
        return false;
    }

    void runStageCombat(const EndgameCombatConfig &cfg, const std::function<bool()> &stageResult,
                        bool multiWave = false,
                        const std::function<bool()> &scriptedInteract = {}, int seaHalf = 0) {
        struct ForcedBattleGuard {
            CombatSession &combat;
            std::function<bool()> previous;
            ~ForcedBattleGuard() { combat.setRaidRosterActive(false); combat.setForcedEndgameBattle(false); combat.combatEndCondition = std::move(previous); }
        } guard{combat_, combat_.combatEndCondition};
        combat_.setRaidRosterActive(!raid::allowsAutomaticRevival(c_.task));
        std::optional<RaidOpeningWindow> opening;
        const auto resultVisible=[&]{
            if(opening)opening->observe(c_.execution.now(),combat_.inLiberation,combat_.combatEngaged());
            return stageResult();
        };
        combat_.combatEndCondition = resultVisible;
        if (!nav_.waitTeam(30., false))
            closeAbyssIntroIfNeeded(cfg.autoCloseIntro);

        const bool specialStart=bool(scriptedInteract)&&cfg.autoCombat;
        if(specialStart){
            if(!resultVisible()&&!scriptedInteract())
                throw NavigationFailure("未确认回音之钥旁的开启挑战交互，未发送 F");
            if(cfg.forceAfterF&&!resultVisible()){
                combat_.armFGrace(cfg.fGrace);
                combat_.setForcedEndgameBattle(true);
            }
        }else{
            // Walk forward toward the start-challenge prompt or enemy if not already engaged.
            world_.walkUntil(
                [&] { return resultVisible() || findInteract(c_).has_value() || combat_.active() || countdownActive(); },
                "w", 10.0, true, false);
        }

        if (!specialStart && cfg.startWithF && !resultVisible()) {
            if (cfg.forceAfterF && !findInteract(c_).has_value() && !countdownActive())
                throw NavigationFailure("没有确认开战交互或倒计时，未发送 F");
            c_.key("f", 0.1);
            if (cfg.fDelay > 0.)
                c_.sleep(cfg.fDelay);
            combat_.armFGrace(cfg.fGrace);
            if (cfg.forceAfterF) combat_.setForcedEndgameBattle(true);
        }

        const double start = c_.execution.now();
        if(cfg.autoCombat&&(specialStart||cfg.startWithF||countdownActive()))opening.emplace(start);
        const double stageTimeout = endgameStageTimeoutSeconds(c_.task == "TowerTask");
        if (!cfg.autoCombat) {
            combat_.clearFGrace();
            while (c_.execution.now() - start < stageTimeout) {
                c_.execution.checkpoint();
                c_.refresh();
                if (resultVisible())
                    break;
                c_.sleep(0.5);
            }
            return;
        }

        int cinematicRetries=0;
        for (int round = 0; (round < 20 || cfg.recognitionOnly || cfg.forceAfterF) &&
                            c_.execution.now() - start < stageTimeout; ++round) {
            c_.execution.checkpoint();
            if (resultVisible())
                break;
            try {
                const double remaining = (cfg.forceAfterF || cfg.recognitionOnly)
                    ? std::max(1.0, stageTimeout - (c_.execution.now() - start)) : 1800.0;
                if(opening&&!opening->confirmed&&combat_.inLiberation){
                    // The controller owns animation evidence. No lock or start input
                    // is sent by the stage while a confirmed animation hides the HUD.
                    if(opening->expired(c_.execution.now()))throw NavigationFailure("已确认开场动画，但超过开局总等待上限");
                    c_.sleep(.20);c_.refresh();--round;continue;
                }
                const auto ran=combat_.combatOnce({.waitSeconds = RaidOpeningWindow::observationSlice, .required = false,
                                    .target = !cfg.recognitionOnly || specialStart,
                                    .maximumSeconds = remaining,
                                    .confirmedSettlementHandoff = c_.task=="TowerTask"||c_.task=="MatrixTask"});
                if(opening&&ran)opening->confirmed=true;
            } catch (const CharacterDead &) {
                if (c_.info)
                    c_.info("战斗提示", "有角色倒下，继续监测结算");
            } catch (const CombatEnded &) {
            } catch (const NavigationFailure &e) {
                namespace sea = raid::sea;
                if (!seaHalf)throw;
                if(seaHalf==2&&sea::result(readWastesScreen(true))!=sea::Result::None){
                    if(c_.info)c_.info("冥歌海墟","队伍界面消失后已核对结算，转入成绩处理，不再等待队伍界面");
                    break;
                }
                const bool allowResume=cinematicRetries<2;
                const QRegularExpression objective(seaHalf == 1
                    ? QStringLiteral("完成\\s*上半\\s*挑[战戰]") : QStringLiteral("完成\\s*下半\\s*挑[战戰]"));
                // Never send game input while the scene is unconfirmed. Require two
                // consecutive reads of the exact half, with a visible team and timer.
                const auto recovered = sea::afterCombatInterruption(errorText(e),allowResume,30,[&] {
                    c_.execution.checkpoint();
                    c_.refresh();
                    if (resultVisible()) return sea::CombatRead::Result;
                    const auto screen = readWastesScreen();
                    if (sea::destructivePrompt(screen) || sea::has(screen, "退出确认") ||
                        sea::isMap(screen) || sea::isDetail(screen))
                        return sea::CombatRead::Unsafe;
                    if (allowResume&&c_.inTeam()&&countdownActive()&&findText(.00,.19,.29,.41,objective))
                        return sea::CombatRead::SameHalf;
                    return sea::CombatRead::Unknown;
                }, [&] { c_.sleep(.28); });
                if(recovered==sea::CombatReturn::Result){
                    if(c_.info)c_.info("冥歌海墟","队伍界面消失后已核对结算，转入成绩处理，不再等待队伍界面");
                    break;
                }
                if(recovered!=sea::CombatReturn::SameHalf||!allowResume)throw;
                ++cinematicRetries;
                if (c_.info) c_.info("冥歌海墟", QString("队伍界面已恢复，核对仍在同半场后继续战斗（%1/2）").arg(cinematicRetries));
                continue;
            }
            if (resultVisible())
                break;
            if(opening&&!opening->confirmed){
                if(opening->expired(c_.execution.now()))
                    throw NavigationFailure("已发送开战交互，但在开局等待上限内未确认战斗或结算");
                c_.sleep(.25);c_.refresh();continue;
            }
            if (cfg.recognitionOnly) {
                c_.sleep(0.5);
                continue;
            }
            const bool keepAlive =
                c_.inTeam() && (countdownActive() || (multiWave && c_.execution.now() - start < 180.0));
            if (keepAlive) {
                if (cfg.startWithF && cfg.fGrace > 0. && round == 0)
                    combat_.armFGrace(cfg.fGrace);
                c_.input.click({}, 0.01, "middle");
                c_.sleep(0.3);
                continue;
            }
            break;
        }
        combat_.clearFGrace();
        if ((cfg.forceAfterF || cfg.recognitionOnly) && !resultVisible())
            throw NavigationFailure("本场战斗未确认结算，已停止；可检查画面后重试");
    }

    QString waitStageResult(const QRegularExpression &resultPattern, double timeout = 40.0) const {
        const double deadline = c_.execution.now() + timeout;
        while (c_.execution.now() < deadline) {
            c_.execution.checkpoint();
            c_.refresh();
            if (const auto line = findText(0.05, 0.05, 0.95, 0.95, resultPattern))
                return line->text;
            c_.sleep(0.5);
        }
        return {};
    }

    raid::Plan checkedPlan(const QString &mode,const QJsonObject &cfg)const{
        const raid::Directory directory(c_.profile.catalog()["characters"].toArray());
        const auto issue=raid::preflight(mode,directory,cfg);
        if(!issue.isEmpty())throw NavigationFailure(issue);
        return raid::Plan::read(mode,cfg.value(raid::planKey).toString());
    }

    bool towerField(int tower, int floor) const {
        const QStringList fieldTitles{"残响之塔|殘響之塔","深境之塔","回音之塔"};
        return findText(.01,.20,.28,.30,QRegularExpression(
            QString("(%1).{0,6}第\\s*%2\\s*[层層]").arg(fieldTitles.at(tower)).arg(floor+1))).has_value();
    }

    void towerCombat(const EndgameCombatConfig &cfg,int tower,int floor,
                     const std::function<bool()> &resultVisible) {
        if(!cfg.autoCombat){
            runStageCombat(cfg,resultVisible);
            return;
        }
        runStageCombat(cfg,resultVisible,false,[&]{
            using namespace raid::exitflow;
            const TowerArena expected{tower,floor};
            int stable = 0, moves = 0;
            uint64_t last = 0;
            for(int step=0; step<43; ++step) {
                const auto screen=readWastesScreen();
                if(resultVisible() || countdownActive()) return true;
                const auto seq=c_.frameVersion;
                // Here the caller already verified the selected floor and party.
                // A transient OCR miss in a score-goal row must not stall safe approach.
                if(towerArenaTitle(screen)!=expected || !c_.inTeam()) {
                    stable=0; last=seq; c_.sleep(.22); continue;
                }
                if(towerStartPrompt(screen,expected)) {
                    c_.sleep(.14);
                    const auto verified=readWastesScreen();
                    if(resultVisible() || countdownActive()) return true;
                    if(c_.frameVersion==seq || !c_.inTeam() || !towerStartPrompt(verified,expected)) {
                        c_.sleep(.15); continue;
                    }
                    c_.key("f",.12);
                    if(cfg.fDelay>0.)c_.sleep(cfg.fDelay);
                    if(c_.info)c_.info("逆境深塔","已核对本层开启挑战提示，发送 F；识别模式仍由原战斗判断器接管");
                    return true;
                }
                if(seq!=last) ++stable;
                last=seq;
                if(stable<2) {c_.sleep(.20); continue;}
                // At the observed 9m spawn the prompt appears after about 1.0s
                // of forward input; use short settled steps and take a bounded
                // step back if that narrow interaction window was missed.
                if(moves>=25) break;
                c_.input.key(moves<15 ? "w" : "s", moves<15 ? .13 : .12);
                ++moves;
                c_.sleep(.24);
            }
            throw ExecutionFailure("深塔未复核「开启挑战」提示，未发送 F。",
                                   raid::towerEntryUnconfirmed);
        });
    }

    // ---- Tower of Adversity (逆境深塔) ----
    bool towerOverview() const {
        return findText(0.,.79,.37,1.,QRegularExpression("离开深境区|離開深境區"))&&
            findText(.16,.065,.32,.17,QRegularExpression("残响之塔|殘響之塔"))&&
            findText(.43,.065,.57,.17,QRegularExpression("深境之塔"))&&
            findText(.70,.065,.84,.17,QRegularExpression("回音之塔"));
    }

    int towerFloorList() const {
        const int tower=raid::TowerPolicy::titleTower(joinedText(0.,0.,.46,.12));
        if(tower<0)return -1;
        if(findText(.55,.84,.99,.99,QRegularExpression("^(挑战开始|挑戰開始)$")))return tower;
        if(findText(.55,.84,.99,.99,QRegularExpression("通关上一层挑战后解锁|通關上一層挑戰後解鎖"))&&
           findText(.38,.29,.58,.43,QRegularExpression("挑战目标|挑戰目標")))return tower;
        return -1;
    }

    bool dismissTowerLeavePrompt() {
        const auto notice=findText(.34,.40,.66,.55,
            QRegularExpression("^是否[离離][开開]逆境深塔\\s*[,，]\\s*返回大世界[?？]?$"));
        if(!notice)return false;
        if(!findText(.59,.57,.76,.70,QRegularExpression("^(确认|確認)$"))||
           !clickText(.26,.57,.40,.70,QRegularExpression("^取消$"),.85))
            throw NavigationFailure("检测到离开深塔提示，但未核对取消/确认按钮，已停止");
        if(c_.info)c_.info("逆境深塔","已取消离开深塔提示，继续核对当前楼层");
        return true;
    }
    void finishTowerFloor(int tower,int floor,const QString &where){
        using S=raid::exitflow::State;
        bool kept=false;
        const double until=c_.execution.now()+19.;
        do {
            const auto screen=readWastesScreen();
            const auto kind=raid::exitflow::classify(screen).state;
            if(kind==S::TowerRecord){
                if(!kept){
                    const auto cancel=raid::exitflow::towerKeep(screen,tower,floor);
                    if(!cancel)throw NavigationFailure(where+"纪录覆盖弹窗不匹配，未点击");
                    c_.clickRelative(cancel->x(),cancel->y(),.85);
                    kept=true;
                    if(c_.info)c_.info("逆境深塔",where+" · 自动保留已有挑战纪录，未覆盖");
                }
            }else if(kind==S::TowerFloor&&towerFloorList()==tower){
                if(c_.info)c_.info("逆境深塔",where+" · 已确认结算并返回本塔楼层列表");
                return;
            }else if(raid::exitflow::towerReturnOverview(screen)){
                if(c_.info)c_.info("逆境深塔",where+" · 已确认结算，游戏直接返回三塔总览");
                return;
            }else if(kind==S::Unsafe||kind==S::WorldConfirm){
                throw NavigationFailure(where+"出现未核对提示，未点击");
            }
            c_.sleep(.30);
        }while(c_.execution.now()<until);
        throw NavigationFailure(where+"战斗已结算，但未确认本塔列表或三塔总览；未重开");
    }
    bool returnFromInterruptedTower(const std::optional<raid::exitflow::TowerArena> &restart = {}) {
        using namespace raid::exitflow;
        auto screen = readWastesScreen();
        const auto arena = towerArena(screen);
        auto pause = towerPause(screen);
        if (!arena && !pause) return false;
        if (restart && (!arena || *arena != *restart)) return false;
        if (arena) {
            const auto seq = c_.frameVersion;
            c_.sleep(.22);
            if (towerArena(readWastesScreen()) != arena || c_.frameVersion == seq)
                throw NavigationFailure("未复核深塔场内楼层，未按退出键");
            c_.key("esc", .55);
            pause.reset();
        }
        const auto deadline = c_.execution.now()+7.;
        uint64_t previousSeq = 0;
        std::optional<TowerPause> previous;
        std::optional<QPointF> verified;
        while (c_.execution.now()<deadline) {
            pause = towerPause(readWastesScreen());
            const auto seq = c_.frameVersion;
            if (pause && previous && seq != previousSeq &&
                std::abs(pause->back.x()-previous->back.x()) < .022 &&
                std::abs(pause->retry.x()-previous->retry.x()) < .022 &&
                std::abs(pause->back.y()-previous->back.y()) < .022 &&
                std::abs(pause->retry.y()-previous->retry.y()) < .022) {
                verified = restart ? pause->retry : pause->back;
                break;
            }
            previous = pause;
            previousSeq = seq;
            c_.sleep(.25);
        }
        if (!verified)
            throw ExecutionFailure("未复核深塔「返回深塔／重新挑战」菜单，未点击，已保留现场。",
                                   raid::manualRevivalReason);
        c_.clickRelative(verified->x(), verified->y(), .60);
        const auto returnedBy = c_.execution.now()+25.;
        int confirmed = 0;
        uint64_t last = c_.frameVersion;
        while (c_.execution.now()<returnedBy) {
            screen = readWastesScreen();
            const bool match = restart ? towerArena(screen) == restart :
                (towerReturnOverview(screen) || (classify(screen).state == State::TowerFloor && towerFloorList() >= 0));
            if (!match) confirmed = 0;
            else if (last != c_.frameVersion && ++confirmed >= 2) {
                if (c_.info) c_.info("逆境深塔", restart ?
                    "已重新进入同一层，未执行自动复苏" : "已从旧挑战返回深塔，按保存方案重新进入");
                return true;
            }
            last = c_.frameVersion;
            c_.sleep(.30);
        }
        throw ExecutionFailure("点击后没有确认已返回或进入同一层，不重复点击，已停止。",
                               raid::manualRevivalReason);
    }
    bool resumeTowerSettlement() {
        using namespace raid::exitflow;
        auto screen=readWastesScreen();
        auto step=towerStartupStep(screen);
        const auto initialState=classify(screen).state;
        const bool pending=step.has_value() || towerSettlementShell(screen) ||
            initialState==State::TowerRecord ||
            (at(screen,.35,.21,.65,.52,"^(挑[战戰]成功|挑[战戰][败敗]|挑[战戰]失[败敗])$") &&
             at(screen,.28,.65,.74,.95,"^(返回深塔|[确確][认認]成[绩績])$"));
        if (!pending) return false;
        std::optional<TowerStartupStep> previous;
        uint64_t previousFrame=0;
        bool actedOnScore=false,keptRecord=false;
        const double deadline=c_.execution.now()+18.;
        while(c_.execution.now()<deadline){
            const auto scene=classify(screen).state;
            if((actedOnScore||keptRecord) &&
               (towerReturnOverview(screen)||(scene==State::TowerFloor&&towerFloorList()>=0))){
                if(c_.info)c_.info("逆境深塔","已处理启动前的结算，返回楼层列表或三塔总览");
                return true;
            }
            const auto seq=c_.frameVersion;
            if(step&&previous&&seq!=previousFrame&&step->action==previous->action&&
               std::abs(step->click.x()-previous->click.x())<.025&&
               std::abs(step->click.y()-previous->click.y())<.025){
                const bool keep=step->action==TowerStartupAction::KeepPrevious;
                if(keep?!keptRecord:!actedOnScore){
                    c_.clickRelative(step->click.x(),step->click.y(),.65);
                    if(keep){
                        keptRecord=true;
                        if(c_.info)c_.info("逆境深塔","启动前的结算 · 保留原挑战纪录，未覆盖");
                    }else{
                        actedOnScore=true;
                        if(c_.info)c_.info("逆境深塔","启动前的结算 · 已点击已核对的确认成绩或返回深塔");
                    }
                    previous.reset();
                    previousFrame=0;
                    screen=readWastesScreen();
                    step=towerStartupStep(screen);
                    continue;
                }
            }
            if(scene==State::Unsafe)
                throw ExecutionFailure("启动时出现未核对的提示，未继续操作，请先返回深塔列表。",
                                       raid::towerStartupSettlementUnconfirmed);
            previous=step;
            previousFrame=seq;
            c_.sleep(.27);
            screen=readWastesScreen();
            step=towerStartupStep(screen);
        }
        throw ExecutionFailure("没有复核完成启动前的深塔结算，未重复点击，请先在游戏里返回深塔列表。",
                               raid::towerStartupSettlementUnconfirmed);
    }
    void runTower() {
        TaskScope scope(c_, "TowerTask");
        const auto settings=c_.profile.raidConfig("TowerTask");
        const auto plan=checkedPlan("TowerTask",settings);
        const auto intel=raid::intel::read(c_.profile.dataDirectory(),"toa");
        const auto cfg = readCombatConfig(settings);
        // Exact-page live verification only: no world navigation, no combat,
        // no spending. Normal tasks never enter this branch.
        if(qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1"&&
           qEnvironmentVariable("OKWW_QA_TOWER_CURRENT_RIGHT4")=="1"){
            const auto page=[&]{
                const auto header=joinedText(0.,0.,.36,.12);
                return raid::TowerPolicy::titleTower(header)==2&&
                    header.contains(QRegularExpression("第\\s*(?:四|4)\\s*[层層]"))&&
                    findText(.55,.84,.99,.99,QRegularExpression("^(开启挑战|開啟挑戰)$")).has_value();
            };
            c_.refresh();
            if(!page())throw NavigationFailure("验收仅在右塔第 4 层原编队画面运行，未操作");
            const auto configured=raid::members(plan.towerCrew(settings,2,3));
            if(configured.isEmpty())throw NavigationFailure("右塔第 4 层没有保存配队，未操作");
            const raid::Directory roster(c_.profile.catalog()["characters"].toArray());
            const auto issue=selectTowerPortraits(roster,configured,page);
            if(!issue.isEmpty())throw NavigationFailure("右塔第 4 层 · "+issue);
            if(c_.info)c_.info("逆境深塔","右塔第 4 层 · 原现场配队已复核，仅验收编队，未开战");
            return;
        }
        if(!resumeTowerSettlement() && qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")!="1")
            returnFromInterruptedTower();
        c_.refresh();
        if(dismissTowerLeavePrompt())c_.refresh();
        // Re-entering from a tower list or its overview does not require Esc,
        // the open-world HUD or another round through the guidebook.
        const auto heading=joinedText(0.,0.,.36,.12);
        const bool knownFormation=raid::TowerPolicy::titleTower(heading)>=0&&
            heading.contains(QRegularExpression("第\\s*[一二三四1-4]\\s*[层層]"))&&
            findText(.06,.105,.225,.168,QRegularExpression("^(角色列表|角色選擇|角色选择)$"))&&
            findText(.55,.84,.99,.99,QRegularExpression("^(开启挑战|開啟挑戰|开始挑战|開始挑戰)$"));
        if(knownFormation) {
            // When resumed from a verified formation, back out once to apply
            // the saved ordering without replacing any unknown game selection.
            c_.key("esc",.9);c_.refresh();
            if(dismissTowerLeavePrompt())c_.refresh();
            if(towerFloorList()<0&&!towerOverview())
                throw NavigationFailure("离开编队后未核对深塔楼层，已停止");
        }
        const int currentTower=towerFloorList();
        if(currentTower>0&&!towerOverview()){
            c_.key("esc",.9); c_.refresh();
            if(dismissTowerLeavePrompt())c_.refresh();
            if(!towerOverview())throw NavigationFailure("未核对深塔总览，未切换塔");
        }else if(currentTower<0&&!towerOverview()&&
                 !openPeriodicChallenge(QRegularExpression("逆境深塔"))){
            throw NavigationFailure("未能打开逆境深塔页面");
        }
        static const std::array<double, 3> towerXs{0.232, 0.500, 0.768};
        static const std::array<double, 4> floorYs{0.213, 0.356, 0.497, 0.639};
        static const std::array<double, 3> markXs{0.1008, 0.1313, 0.1617};

        const raid::Directory towerRoster(c_.profile.catalog()["characters"].toArray());
        using Policy=raid::TowerPolicy;
        using Settlement=Policy::Settlement;
        const QRegularExpression outcomeRe("^(挑战成功|挑戰成功|通关|通關|挑战失败|挑戰失敗|时间耗尽|時間耗盡)$");
        const QRegularExpression returnRe("^返回深塔$");
        const QRegularExpression confirmRe("^(返回深塔|确认成绩|確認成績)$");
        const QRegularExpression retryRe("^(再次挑战|再次挑戰|重新挑战|重新挑戰)$");
        const auto settlement=[&]{
            const auto value=findText(.22,.08,.78,.55,outcomeRe);
            return value?Policy::settlement(value->text):Settlement::None;
        };
        const auto onResult=[&]{
            const auto status=settlement();
            return status!=Settlement::None&&findText(.10,.65,.94,.98,
                status==Settlement::Success?confirmRe:returnRe).has_value();
        };
        const auto waitResult=[&](double seconds){
            const auto deadline=c_.execution.now()+seconds;
            do {
                c_.execution.checkpoint();c_.refresh();
                if(onResult())return settlement();
                c_.sleep(.35);
            } while(c_.execution.now()<deadline);
            return Settlement::None;
        };
        const auto &coverage=plan.sidePolicy;
        auto title=[&]{return joinedText(0.0,0.0,0.46,0.12);};
        auto marks=[&](int f){
            int lit=0;
            for(double mx:markXs){
                auto box=relativeBox(c_.frame,mx-0.0117,floorYs[f]-0.0194,mx+0.0117,floorYs[f]+0.0194);
                if(box.width()<=0||box.height()<=0)return -1;
                if(colorPercentage(c_.frame,box,{200,200,200},{255,255,255})>=0.09)++lit;
            }
            return lit;
        };
        auto waitList=[&](int tower,bool open=false){
            // No blind reset/retry clicks. Wait for this tower and the floor
            // list, not another tower, a formation page or a stale result.
            raid::exitflow::TowerListEntry entry;
            const double began=c_.execution.now();
            double deadline=began+9.;
            while(c_.execution.now()<deadline){
                c_.execution.checkpoint();c_.refresh();
                if(dismissDestructiveDialogIfVisible())
                    throw NavigationFailure("检测到重置或放弃提示，已停止深塔流程");
                if(dismissTowerLeavePrompt())continue;
                if(towerFloorList()==tower)return;
                const auto screen=open?readWastesScreen(false,false,false):raid::sea::Screen{};
                if(entry.attempts()>0&&raid::exitflow::towerLoadingProgress(screen))deadline=began+25.;
                if(open&&entry.canOpen(raid::exitflow::towerReturnOverview(screen),c_.frameVersion)){
                    if(c_.info)c_.info("逆境深塔",raid::towerNames[tower]+
                        (entry.attempts()==1?" · 已复核三塔总览，进入楼层列表":
                                             " · 仍在三塔总览，补点一次入口"));
                    c_.clickRelative(towerXs[tower],0.5,1.5);
                }else c_.sleep(0.35);
            }
            throw NavigationFailure("未确认"+raid::towerNames[tower]+
                QString("的楼层列表，已停止（入口点击 %1 次）").arg(entry.attempts()));
        };
        auto floorName=[](int tower,int f){return raid::towerNames[tower]+QString("第 %1 层").arg(f+1);};
        if(c_.info)c_.info("逆境深塔","按左塔 → 右塔 → 中塔执行；保留跳层和满星规则");
        for(int towerIdx:Policy::runOrder){
            if(coverage.scope(towerIdx).isEmpty())continue; // do not open an entirely unchecked tower
            waitList(towerIdx,true);
            for(int floorIdx=0;floorIdx<4;++floorIdx){
                if(coverage.action(towerIdx,floorIdx)==Policy::Action::Excluded)continue;
                // Reopen the same verified tower only when there is another
                // configured floor here; a final-floor return already at the
                // overview must not send Esc or replay the settled floor.
                waitList(towerIdx,true);
                const auto where=floorName(towerIdx,floorIdx);
                if(c_.info)c_.info("逆境深塔",where+" · 核对楼层与已有印记");
                const auto step=coverage.decision(towerIdx,floorIdx,true,marks(floorIdx));
                if(step==Policy::Decision::Stop)
                    throw NavigationFailure(where+"印记状态与配置不符，请检查挑战范围和画面");
                if(step==Policy::Decision::Skip){
                    if(c_.info)c_.info("逆境深塔",where+" · 已满星，跳过");
                    continue;
                }
                // The launch-time immutable snapshot, roster reservations and
                // editor all resolve exactly the same physical floor.
                auto towerMembers=raid::members(plan.towerCrew(settings,towerIdx,floorIdx));
                for(auto &name:towerMembers){
                    const auto label=towerRoster.display.value(towerRoster.id(name));
                    if(label.isEmpty())throw NavigationFailure(where+"队员不在当前角色目录，未启动挑战");
                    name=label;
                }
                c_.clickRelative(0.13,floorYs[floorIdx],0.8);
                c_.refresh();
                if(findText(.55,.84,.99,.99,QRegularExpression("通关上一层挑战后解锁|通關上一層挑戰後解鎖")))
                    throw NavigationFailure(where+"尚未解锁。请将未通关的前置层加入计划；程序不会自行改写挑战范围。");
                if(Policy::titleTower(title())!=towerIdx||
                   !clickText(0.55,0.84,0.99,0.99,QRegularExpression("挑战开始|挑戰開始"),1.2))
                    throw NavigationFailure(where+"未能进入编队，已停止");
                c_.refresh();
                const auto formation=title();
                const auto required=QRegularExpression(QString("第\\s*(?:%1|%2)\\s*[层層]")
                    .arg(floorIdx+1).arg(QStringList{"一","二","三","四"}[floorIdx]));
                if(Policy::titleTower(formation)!=towerIdx||!formation.contains(required))
                    throw NavigationFailure(where+"编队页的塔名或层号未确认，未启动挑战");
                auto high=raid::matrix::resistances(joinedText(.40,.05,.99,.58));
                const bool fromScreen=!high.isEmpty();
                if(!fromScreen)high=intel.confirmedHigh(raid::intel::key(towerIdx+1,floorIdx+1)).value_or(QSet<int>{});
                if(c_.info&&!high.isEmpty())for(const auto &name:towerMembers){
                    const auto id=towerRoster.id(name);
                    if(towerRoster.jobs.value(id,-1)==0&&high.contains(towerRoster.elements.value(id,-1)))
                        c_.info("深塔敌人资料",where+"：主 C "+name+(fromScreen?" 命中画面抗性":" 命中本期关卡高抗")+"，沿用已保存队伍");
                }
                if(c_.info)c_.info("逆境深塔",where+" · 编队页已识别，正在核对保存的队伍");
                const auto formationIssue=selectTowerPortraits(towerRoster,towerMembers,[&]{
                    const auto current=title();
                    return Policy::titleTower(current)==towerIdx&&current.contains(required);
                });
                if(!formationIssue.isEmpty())throw NavigationFailure(where+" · "+formationIssue);
                c_.refresh();
                if(qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1"){
                    if(!findText(.55,.84,.99,.99,QRegularExpression("开启挑战|開啟挑戰|开始挑战|開始挑戰")))
                        throw NavigationFailure(where+"验收未确认挑战按钮");
                    if(c_.info)c_.info("逆境深塔",where+" · 已验证挑战入口，未开战");
                    return;
                }
                if(c_.info)c_.info("逆境深塔",where+" · 编队核对完成，等待开战");
                if(!clickText(0.55,0.84,0.99,0.99,QRegularExpression("开启挑战|開啟挑戰|开始挑战|開始挑戰"),2.0))
                    throw NavigationFailure(where+"未确认开启挑战按钮，已停止");
                for(int attempt=0;attempt<=cfg.retryCount;++attempt){
                    Settlement result=Settlement::None;
                    bool restartedAfterDown = false;
                    for(int handoff=0;;++handoff){
                        try {
                            towerCombat(cfg,towerIdx,floorIdx,onResult);
                            break;
                        } catch(const ExecutionFailure &e) {
                            if (!raid::needsManualRaidAction(e.details) || attempt >= cfg.retryCount) throw;
                            result=waitResult(2.5);
                            if (result != Settlement::None) break;
                            if (!returnFromInterruptedTower(raid::exitflow::TowerArena{towerIdx,floorIdx})) throw;
                            restartedAfterDown = true;
                            break;
                        } catch(const NavigationFailure &e) {
                            const auto reason=errorText(e);
                            const bool switchTimeout=reason.contains("本轮连招中断次数达到上限")&&
                                reason.contains("角色切换超时");
                            if(!switchTimeout&&!raid::sea::recoverableCombatBreak(reason)&&
                               !reason.contains("本场战斗未确认结算"))throw;
                            combat_.clearFGrace();
                            result=waitResult(switchTimeout?2.5:8.);
                            if(result!=Settlement::None)break;
                            if(!switchTimeout||handoff!=0||cfg.forceAfterF)throw;
                            int confirmed=0;
                            for(int frame=0;frame<10;++frame){
                                c_.execution.checkpoint();c_.refresh();
                                if(onResult()){result=settlement();break;}
                                if(towerField(towerIdx,floorIdx)&&countdownActive()&&c_.inTeam()){
                                    if(++confirmed>=2)break;
                                }else confirmed=0;
                                c_.sleep(.30);
                            }
                            if(result!=Settlement::None)break;
                            if(confirmed<2)throw;
                            if(c_.info)c_.info("逆境深塔",where+" · 切人超时后确认仍在同层计时中，只续打一次，不重新开战");
                        }
                    }
                    if(restartedAfterDown)continue;
                    if(result==Settlement::None)result=waitResult(40.);
                    if(result==Settlement::None)throw NavigationFailure(where+"未确认结算，已停止");
                    if(result==Settlement::Success){
                        if(!clickText(.10,.65,.94,.98,confirmRe,1.5))
                            throw NavigationFailure(where+"未确认返回按钮，已停止");
                        finishTowerFloor(towerIdx,floorIdx,where);
                        if(qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1"){
                            if(c_.info)c_.info("逆境深塔",where+" · 实机首个成功结算已确认");
                            return;
                        }
                        break;
                    }
                    if(attempt>=cfg.retryCount)
                        throw NavigationFailure(where+QString("挑战失败，已达到重试上限（%1 次）").arg(cfg.retryCount));
                    const double deadline=c_.execution.now()+6.;
                    bool retry=false;
                    do {
                        c_.execution.checkpoint();c_.refresh();
                        if(dismissDestructiveDialogIfVisible())
                            throw NavigationFailure(where+"出现重置或放弃提示，未重试");
                        retry=Policy::canRetry(settlement(),attempt,cfg.retryCount,
                            findText(.10,.65,.72,.98,returnRe).has_value(),
                            findText(.43,.65,.94,.98,retryRe).has_value());
                        if(retry)break;
                        c_.sleep(.35);
                    } while(c_.execution.now()<deadline);
                    if(!retry||!clickText(.43,.65,.94,.98,retryRe,2.0))
                        throw NavigationFailure(where+"挑战失败，但未确认同层的再次挑战按钮");
                    const double loadBy=c_.execution.now()+20.;
                    bool sameFloor=false;
                    do {
                        c_.execution.checkpoint();c_.refresh();
                        sameFloor=towerField(towerIdx,floorIdx)&&!onResult();
                        if(sameFloor)break;
                        c_.sleep(.35);
                    } while(c_.execution.now()<loadBy);
                    if(!sameFloor)throw NavigationFailure(where+"再次挑战后未确认回到同一层，已停止");
                    if(c_.info)c_.info("逆境深塔",where+QString(" · 失败结算已确认，重试同层 (%1/%2)")
                        .arg(attempt+1).arg(cfg.retryCount));
                }
            }
            c_.refresh();
            if(!towerOverview()){
                waitList(towerIdx);c_.key("esc",1.2);
            }
        }
        if(c_.info)c_.info("逆境深塔","已按所选挑战范围核对三塔流程");
    }

    // ---- Whimpering Wastes (冥歌海墟) ----
    raid::sea::Screen readWastesScreen(bool focusResult=false,bool identifyFloor=false,bool refresh=true) {
        c_.execution.checkpoint();
        if(refresh)c_.refresh();
        if(c_.frame.empty())return {};
        raid::sea::Screen out;
        const double w=c_.frame.cols,h=c_.frame.rows;
        const auto add=[&](const auto &lines){
            for(const auto &item:lines){
                const auto pt=item.center();
                const raid::sea::Word candidate{raid::sea::clean(item.text),{pt.x()/w,pt.y()/h}};
                if(std::none_of(out.cbegin(),out.cend(),[&](const auto &old){
                    return old.text==candidate.text&&std::abs(old.x()-candidate.x())<.040&&
                           std::abs(old.y()-candidate.y())<.020;
                }))out<<candidate;
            }
        };
        const auto full=c_.text(0.,0.,1.,1.);
        if(c_.task=="MatrixTask"||c_.state->pendingRaidExit=="MatrixTask"){
            add(raid::matrix::matrixProtocolWords(full,c_.frame.cols,c_.frame.rows,[&](const QRect &area){
                return c_.textScaled(area,.78,1.6);
            }));
        }else add(full);
        if((c_.task=="TowerTask"||c_.state->pendingRaidExit=="TowerTask") &&
           raid::exitflow::classify(out).state==raid::exitflow::State::Unknown &&
           !raid::exitflow::towerArenaTitle(out)){
            add(c_.text(raid::exitflow::towerTitleCrop(int(w),int(h)),.72));
        }
        namespace sea=raid::sea;
        if(focusResult&&sea::recordReviewVisible(out)&&!sea::recordOffer(out)&&
           !raid::exitflow::remoteToolbarOrDesktop(out)){
            // Read score and buttons in their own narrow regions. Never use
            // the configured grade/score as a substitute for the OCR result.
            const auto recheck=[&](double x,double y,double width,double height){
                add(c_.textScaled({qRound(w*x),qRound(h*y),qRound(w*width),qRound(h*height)},.72,2.));
            };
            recheck(.272,.592,.153,.085);
            recheck(.578,.592,.158,.085);
            recheck(.277,.684,.153,.102);
            recheck(.555,.684,.218,.102);
            recheck(.265,.315,.459,.080);
        }
        if((focusResult||sea::has(out,"挑战结束")||sea::has(out,"返回海墟")||sea::has(out,"确认成绩"))&&
           !sea::isMap(out)&&!sea::isDetail(out)&&!sea::isSelector(out)&&
           !sea::destructivePrompt(out)&&sea::result(out)==sea::Result::None){
            // Read the actionable footer and heading first. A confirmed return
            // need not wait for OCR of every number if the success heading is visible.
            add(c_.textScaled({qRound(w*.228),qRound(h*.804),qRound(w*.544),qRound(h*.157)},.82,1.5));
            add(c_.textScaled({qRound(w*.41),qRound(h*.276),qRound(w*.185),qRound(h*.065)},.82,1.6));
            if(sea::result(out)==sea::Result::None)
                add(c_.textScaled({qRound(w*.265),qRound(h*.342),qRound(w*.45),qRound(h*.489)},.82,1.5));
        }
        // Restart recovery additionally needs the next-floor label and both
        // subtotals, even when the active-task result is already recognizable.
        if(identifyFloor&&sea::result(out)==sea::Result::Settled&&!sea::settledFloor(out)){
            add(c_.textScaled({qRound(w*.265),qRound(h*.342),qRound(w*.45),qRound(h*.489)},.82,1.5));
            add(c_.textScaled({qRound(w*.525),qRound(h*.835),qRound(w*.245),qRound(h*.122)},.82,1.5));
        }
        return out;
    }
    bool wastesRolloverVisible() {
        const auto screen=readWastesScreen();
        return raid::sea::seasonRecap(screen)||raid::sea::tokenUnlockOverlay(screen);
    }
    bool openWastes() {
        namespace sea=raid::sea;
        auto screen=readWastesScreen();
        const auto knownMap=[&]{return sea::isMap(screen)||sea::seasonRecap(screen)||sea::tokenUnlockOverlay(screen);};
        const auto blocked=[&]{return sea::destructivePrompt(screen)||sea::has(screen,"退出确认");};
        if(blocked())return false;
        if(knownMap())return true;
        // Recover from the last verified sea panel, not by opening F2 behind it.
        if(sea::isSelector(screen)){
            c_.key("esc",.8);
            for(int i=0;i<5&&!sea::isDetail(screen)&&!knownMap()&&!blocked();++i){
                screen=readWastesScreen();
                if(!sea::isDetail(screen)&&!knownMap()&&!blocked())c_.sleep(.35);
            }
            if(blocked())return false;
            if(knownMap())return true;
            if(!sea::isDetail(screen))return false;
        }
        if(sea::isDetail(screen)){
            c_.clickRelative(.941,.059,.65); // the verified detail-layout close icon
            for(int i=0;i<8;++i){
                screen=readWastesScreen();
                if(blocked())return false;
                if(knownMap())return true;
                c_.sleep(.4);
            }
            return false;
        }
        return openPeriodicChallenge(QRegularExpression("冥歌海墟"));
    }
    raid::sea::TokenSlot wastesTokenSlot(double row)const{
        const auto &frame=c_.frame;
        if(frame.type()!=CV_8UC3)return raid::sea::TokenSlot::Unknown;
        return raid::sea::readTokenSlot(row,frame.cols,frame.rows,[&](int x,int y){
            const auto &bgr=frame.at<cv::Vec3b>(y,x);
            return std::array<int,3>{bgr[2],bgr[1],bgr[0]};
        });
    }
    void runWastesStages(const raid::sea::Stages &stages,const QJsonObject &settings,
                         const EndgameCombatConfig &cfg) {
        namespace sea=raid::sea;
        const raid::Directory dir(c_.profile.catalog()["characters"].toArray());
        sea::Portraits portraits(c_.profile.catalogDirectory()+"/wastes-portraits",dir);
        const bool resumeSeaProbe=qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1"&&
            qEnvironmentVariable("OKWW_QA_RESUME_SEA_TEST_ARENA")=="1";
        const bool resumeLowerProbe=qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1"&&
            qEnvironmentVariable("OKWW_QA_RESUME_SEA_TEST_LOWER")=="1";
        const bool finishSeaProbe=qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1"&&
            qEnvironmentVariable("OKWW_QA_FINISH_SEA_TEST_RESULT")=="1";
        const int expectedTestScore=qEnvironmentVariableIntValue("OKWW_QA_EXPECTED_SEA_SCORE");
        std::optional<sea::SettledFloor> existingResult;
        if(finishSeaProbe){
            const auto screen=readWastesScreen();
            const auto existing=sea::result(screen);
            const auto offer=sea::recordOffer(screen);
            if(stages.selectedLevels()!=QList<int>{9}||
               (existing!=sea::Result::NeedsConfirm&&existing!=sea::Result::Settled&&
                !(offer&&offer->landmark=="急潮"&&offer->newScore==expectedTestScore&&
                  ((offer->oldScore==2766&&expectedTestScore==3572)||(offer->oldScore==3572&&expectedTestScore==3154)))&&
                !sea::recordedDetailScore(screen,{"急潮",{}},9,expectedTestScore)))
                throw NavigationFailure("结束验收需要第 9 层测试配置和真实成绩界面");
        }else if(resumeLowerProbe){
            const auto shown=readWastesScreen();
            if(stages.selectedLevels()!=QList<int>{9}||!sea::lowerArenaReady(shown)||
               !sea::has(shown,"急潮-下半"))
                throw NavigationFailure("下半续验须确认第 9 层测试配置和急潮下半机关，未发送输入");
        }else if(resumeSeaProbe){
            if(stages.selectedLevels()!=QList<int>{9}||!sea::lowerPortalGoal(readWastesScreen()))
                throw NavigationFailure("继续验收需要第 9 层测试配置和已经确认的上半结算现场");
        }else{
            const auto screen=readWastesScreen(true,true);
            if(sea::recordReviewVisible(screen))
                throw ExecutionFailure(sea::recordReviewHold+"：已有覆盖弹窗，缺少本场核对记录，请先手动确认。",
                                       raid::seaRecordReviewRequired);
            if(qEnvironmentVariable("OKWW_QA_SEA_RETURN_TRACE")=="1"&&c_.info){
                QStringList words;
                for(const auto &w:screen)if(w.x()>.24&&w.x()<.75&&w.y()>.24&&w.y()<.96)
                    words<<w.text+QString("@%1,%2").arg(w.x(),0,'f',2).arg(w.y(),0,'f',2);
                c_.info("结算复核",words.join(" / "));
            }
            if(sea::result(screen)==sea::Result::Settled){
                existingResult=sea::settledFloor(screen);
                if(!existingResult||!stages.selected(existingResult->level))
                    throw NavigationFailure("已显示海墟结算，但无法核实为本次勾选关卡；保留成绩页面");
            }else if(!raid::exitflow::remoteToolbarOrDesktop(screen)&&
                     (sea::scoreConfirm(screen)||
                      (raid::exitflow::at(screen,.32,.15,.68,.48,"^(挑战结束|挑战成功|挑战失败)$")&&
                       raid::exitflow::at(screen,.20,.70,.80,.97,"^返回海墟$")))){
                throw NavigationFailure("检测到海墟结算，未核实完整成绩；保留现场，未启动新挑战");
            }else if(!openWastes())throw NavigationFailure("未能打开冥歌海墟页面");
        }
        sea::Transport io;
        io.inspectOnly=qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1";
        if(qEnvironmentVariable("OKWW_QA_SEA_TRACE")=="1"){
            io.pickerTrace=[&](const QString &text){
                if(c_.info)c_.info("信物复核",text);
            };
        }
        if(qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1"||qEnvironmentVariable("OKWW_QA_SEA_TRACE")=="1"){
            io.observePicker=[&](int pass){
                const auto path=raid::matrix::evidence(c_.runtimeDataDir,c_.frame,false,pass,false);
                if(c_.info&&!path.isEmpty())c_.info("海墟信物验收",path);
            };
        }
        io.read=[&]{
            auto screen=readWastesScreen(existingResult.has_value(),existingResult.has_value());
            if(c_.frame.empty())throw NavigationFailure("海墟采集画面为空");
            if(std::abs(double(c_.frame.cols)/c_.frame.rows-16./9.)>.04)throw NavigationFailure("逐层海墟需要 16:9 游戏画面");
            if(sea::isMap(screen)){
                const double w=c_.frame.cols,h=c_.frame.rows;
                screen=sea::enrichMapDigits(std::move(screen),c_.frame.cols,c_.frame.rows,[&](const QRect &crop){
                    sea::Screen found;
                    for(const auto &line:c_.textScaled(crop,.90,3.0)){
                        const auto pt=line.center();
                        found<<sea::Word{sea::clean(line.text),{pt.x()/w,pt.y()/h}};
                    }
                    return found;
                });
            }
            if(sea::isSelector(screen)){
                const int w=c_.frame.cols,h=c_.frame.rows;
                auto detailText=[&](QRect area){
                    sea::Screen found;
                    for(const auto &line:c_.textScaled(area,.88,2.4)){
                        const auto point=line.center();
                        found<<sea::Word{sea::clean(line.text),{point.x()/w,point.y()/h}};
                    }
                    return found;
                };
                if(sea::selectorName(screen).isEmpty()){
                    const auto scoped=detailText({qRound(w*.680),qRound(h*.123),qRound(w*.286),qRound(h*.056)});
                    if(const auto title=sea::unique(scoped,sea::selectorTitleWord))screen<<*title;
                }
                if(!sea::action(screen,{"携带","攜带"})){
                    const auto scoped=detailText({qRound(w*.786),qRound(h*.882),qRound(w*.087),qRound(h*.062)});
                    if(scoped.size()==1&&(scoped.front().text=="携带"||scoped.front().text=="攜带"))
                        screen<<scoped.front();
                }
            }
            portraits.update(c_.frame,screen);
            return screen;
        };
        io.readSettlement=[&]{return readWastesScreen(true);};
        io.waitSettlement=[&]{c_.sleep(.22);};
        io.select=[&](QPointF pt,double delay){c_.clickRelative(pt.x(),pt.y(),delay);};
        io.scroll=[&](QPointF pt,int steps){
            c_.input.scroll(steps,QPointF{pt.x()*c_.frame.cols,pt.y()*c_.frame.rows});c_.sleep(.45);
        };
        io.closePicker=[&]{c_.key("esc",.75);};
        io.wait=[&]{c_.sleep(.4);};
        io.info=[&](const QString &stage){if(c_.info)c_.info("冥歌海墟",stage);};
        io.lineup=[&](int side,double y){return portraits.row(side,y);};
        io.portrait=[&](const QString &id){return portraits.card(id);};
        io.sameRecordRoster=[&]{return sea::sameRecordRoster(c_.frame);};
        io.frameVersion=[&]{return quint64(c_.frameVersion);};
        io.tokenSlot=[&](int,double row){return wastesTokenSlot(row);};
        io.pickerCardVisible=[&](int tier,QPointF pt){
            const auto &frame=c_.frame;
            if(frame.type()!=CV_8UC3)return false;
            return sea::pickerCardStripe(tier,pt,frame.cols,frame.rows,[&](int x,int y){
                const auto &bgr=frame.at<cv::Vec3b>(y,x);
                return std::array<int,3>{bgr[2],bgr[1],bgr[0]};
            });
        };
        io.selectorCount=[&](QPointF center)->std::optional<int>{
            const auto crop=sea::selectorCountCrop(center,c_.frame.cols,c_.frame.rows);
            if(crop.isEmpty())return {};
            const auto lines=c_.textScaled(crop,.90,4.0);
            if(lines.size()!=1)return {};
            const auto digits=sea::clean(lines.front().text);
            if(digits=="0"||digits=="1"||digits=="2")return digits.toInt();
            return {};
        };
        io.recordBadge=[&](QPointF label){
            const auto &frame=c_.frame;
            if(frame.type()!=CV_8UC3)return false;
            return sea::completionBadge(label,frame.cols,frame.rows,[&](int x,int y){
                const auto &bgr=frame.at<cv::Vec3b>(y,x);
                return std::array<int,3>{bgr[2],bgr[1],bgr[0]};
            });
        };
        io.enteredArena=[&]{
            if(c_.inTeam())return true;
            return findText(.0,.17,.28,.38,QRegularExpression("与回音之钥交互开启挑战")).has_value();
        };
        io.battle=[&](const sea::Decision &decision){
            // This override expires with the stage, including exceptions and stop.
            TaskScope stage(c_,"WastesTask",{{sea::axisScopeKey,sea::axes(decision)}});
            bool upperFinished=resumeSeaProbe;
            auto startRayKey=[&]{
                auto unsafe=[](const sea::Screen &screen){
                    return sea::destructivePrompt(screen)||sea::has(screen,"退出确认")||
                           sea::isMap(screen)||sea::isSelector(screen)||sea::isDetail(screen);
                };
                sea::Screen screen;
                int readyFrames=0;
                for(int n=0;n<16;++n){
                    screen=readWastesScreen();
                    if(unsafe(screen))return false;
                    if(countdownActive())return true;
                    if(sea::rayKeyObjective(screen)){
                        if(++readyFrames>=2)break;
                    }else readyFrames=0;
                    c_.sleep(.38);
                }
                if(readyFrames<2)return false;
                int missing=0;
                auto ready=[&]{
                    screen=readWastesScreen();
                    if(unsafe(screen))return true;
                    if(!sea::rayKeyObjective(screen)){if(++missing>=3)return true;}
                    else missing=0;
                    return sea::rayKeyPrompt(screen);
                };
                // Walk rather than sprint. The prompt is only visible next to
                // the key and can be missed by the generic pickup-F template.
                if(!sea::rayKeyPrompt(screen))
                    world_.walkUntil(ready,"w",3.8,false,false);
                if(sea::rayKeyObjective(screen)&&!sea::rayKeyPrompt(screen)&&
                   !sea::destructivePrompt(screen)&&!sea::has(screen,"退出确认"))
                    world_.walkUntil(ready,"s",3.8,false,false);
                screen=readWastesScreen();
                if(unsafe(screen)||!sea::rayKeyPrompt(screen))return !unsafe(screen)&&countdownActive();
                c_.key("f",.15);
                if(cfg.fDelay>0.)c_.sleep(cfg.fDelay);
                if(c_.info)c_.info("冥歌海墟","已核对回音之钥和开启挑战按钮，发送 F");
                return true;
            };
            if(resumeLowerProbe){
                runStageCombat(cfg,[&]{return sea::result(readWastesScreen())!=sea::Result::None;},true,startRayKey,2);
                return;
            }
            if(!resumeSeaProbe)runStageCombat(cfg,[&]{
                const auto screen=readWastesScreen();
                upperFinished=upperFinished||sea::lowerPortalGoal(screen);
                return upperFinished||sea::result(screen)!=sea::Result::None;
            },true,startRayKey,1);
            if(!upperFinished)return;
            if(c_.info)c_.info("冥歌海墟","上半结算已确认，正在找下半海域传送门");

            bool enteredLower=false,interacted=false;
            for(int step=0,turns=0,moves=0;step<76;++step){
                const auto screen=readWastesScreen();
                if(sea::lowerArenaReady(screen)){
                    enteredLower=true;break;
                }
                if(sea::result(screen)!=sea::Result::None)return;
                if(sea::destructivePrompt(screen)||sea::has(screen,"退出确认"))break;
                if(!sea::lowerPortalGoal(screen)){c_.sleep(.35);continue;}
                if(!interacted){
                    if(const auto action=sea::unique(screen,[](const sea::Word &w){
                        return w.x()>.60&&w.x()<.88&&w.y()>.43&&w.y()<.68&&
                            (w.text=="前往下半海域"||w.text=="进入下半海域"||w.text=="进入传送门");
                    });action){
                        c_.key("f",.18);interacted=true;continue;
                    }
                }
                if(interacted){c_.sleep(.45);continue;}
                if(const auto meter=sea::lowerPortalMeter(screen)){
                    const auto delta=meter->x()-.50;
                    if(resumeSeaProbe&&c_.info)c_.info("海墟传送门验收",QString("%1，横向 %2").arg(meter->text).arg(meter->x(),0,'f',2));
                    if(std::abs(delta)>.045){
                        if(++turns>24)break;
                        c_.input.relative(std::clamp(delta*1320.,-390.,390.),0);
                        c_.sleep(.22);
                    }else{
                        if(++moves>18)break;
                        const int distance=meter->text.chopped(1).toInt();
                        c_.input.key("w",distance>5?.48:distance>2?.29:.20);
                        c_.sleep(.14);
                    }
                }else if(const auto marker=sea::nearPortalMarker(c_.frame)){
                    const auto delta=marker->x()-.50;
                    if(resumeSeaProbe&&c_.info)c_.info("海墟传送门验收",QString("距离消失，近距离路标横向 %1").arg(marker->x(),0,'f',2));
                    if(std::abs(delta)>.045){
                        if(++turns>24)break;
                        c_.input.relative(std::clamp(delta*1320.,-390.,390.),0);
                        c_.sleep(.22);
                    }else{
                        if(++moves>18)break;
                        c_.input.key("w",.17);
                        c_.sleep(.16);
                    }
                }else{
                    if(++turns>24)break;
                    c_.input.relative(490.,0);
                    c_.sleep(.30);
                }
            }
            if(!enteredLower)throw NavigationFailure("上半已结束，但未确认进入下半海域；保留本次成绩与现场");
            if(c_.info)c_.info("冥歌海墟","已确认传送到下半海域");
            runStageCombat(cfg,[&]{return sea::result(readWastesScreen())!=sea::Result::None;},true,startRayKey,2);
        };
        const auto intel=raid::intel::read(c_.profile.dataDirectory(),"whiwa");
        sea::Enemies fallback;
        for(auto level:stages.selectedLevels())for(int side=0;side<2;++side)
            fallback[level][side]=intel.fallbackHigh(raid::intel::key(level,side+1));
        if(resumeSeaProbe||resumeLowerProbe||finishSeaProbe){
            const auto route=sea::plan(stages,dir,settings,{},fallback);
            const auto decision=route.stages.value(9);
            if(!route.error.isEmpty()||decision.level!=9||
               !decision.tokens[0].startsWith("coin")||!decision.tokens[1].startsWith("coin"))
                throw NavigationFailure("继续验收只允许已核对的不限次古币配置");
            if(finishSeaProbe){
                sea::Driver finish(stages,dir,settings,std::move(io),std::move(fallback));
                const auto issue=finish.finishExisting(decision,expectedTestScore);
                if(!issue.isEmpty())throw NavigationFailure(issue);
                return;
            }
            io.battle(decision);
            const auto settlement=sea::result(readWastesScreen());
            if(settlement!=sea::Result::Settled&&settlement!=sea::Result::NeedsConfirm)
                throw NavigationFailure("未核对下半结算");
            if(resumeLowerProbe){
                sea::Driver finish(stages,dir,settings,std::move(io),std::move(fallback));
                const auto issue=finish.finishExisting(decision);
                if(!issue.isEmpty())throw NavigationFailure(issue);
                if(c_.info)c_.info("冥歌海墟","下半续验：已核对成绩结算并返回地图");
            }else if(c_.info)c_.info("冥歌海墟","恢复验收：两半结算页面已确认，保留现场");
            return;
        }
        sea::Driver driver(stages,dir,settings,std::move(io),std::move(fallback));
        if(existingResult){
            if(const auto issue=driver.returnExisting(*existingResult);!issue.isEmpty())throw NavigationFailure(issue);
        }
        if(const auto issue=driver.run(cfg.retryCount);!issue.isEmpty()){
            if(issue.contains(sea::recordReviewHold))throw ExecutionFailure(issue,raid::seaRecordReviewRequired);
            throw NavigationFailure(issue);
        }
        if(c_.info)c_.info("冥歌海墟",QString("已确认 %1 关结算，跳过 %2 个已有纪录关卡")
            .arg(driver.ledger().settled.size()).arg(driver.ledger().skipped.size()));
    }

    void runWastes() {
        if(qEnvironmentVariable("OKWW_QA_SEA_RETURN_TRACE")=="1"&&c_.info)
            c_.info("结算复核","已进入海墟任务，准备验证当前画面");
        TaskScope scope(c_, "WastesTask");
        const QString zone = c_.profile.value("WastesTask", "Target Zone", "Forbidden").toString();
        const auto settings=c_.profile.raidConfig("WastesTask");
        const auto plan=checkedPlan("WastesTask",settings);
        const auto cfg=readCombatConfig(settings);
        if(plan.wastes&&plan.wastes->enabled){
            runWastesStages(*plan.wastes,settings,cfg);
            return;
        }
        if(qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1")throw NavigationFailure("验收仅支持启用逐层海墟的配置");
        const auto upperTeam = parseMembers(settings.value("Upper Half Team").toString());
        const auto lowerTeam = parseMembers(settings.value("Lower Half Team").toString());
        if(!settings.value(raid::planKey).toString().isEmpty())
            c_.info("信物计划 · 仅手动核对",plan.describe());
        if (!openWastes())throw NavigationFailure("未能打开冥歌海墟页面");
        if(wastesRolloverVisible()){
            raid::sea::Transport io;
            io.read=[&]{return readWastesScreen();};
            io.select=[&](QPointF pt,double delay){c_.clickRelative(pt.x(),pt.y(),delay);};
            io.wait=[&]{c_.sleep(.4);};
            io.info=[&](const QString &stage){if(c_.info)c_.info("冥歌海墟",stage);};
            raid::sea::Screen screen;QString issue;
            if(!raid::sea::enterCurrentMap(io,screen,issue,true))throw NavigationFailure(issue);
        }

        const QRegularExpression zoneRe =
            zone == "Regen" ? QRegularExpression("再生海域") : QRegularExpression("禁忌海域");
        if (const auto line = findText(0.36, 0.12, 0.99, 0.97, zoneRe)) {
            c_.click(line->center(), 0.6);
            clickText(0.36, 0.12, 0.99, 0.97, QRegularExpression("^\\s*前往\\s*$"), 2.0);
        }

        const auto wastesResultRe =
            QRegularExpression("挑战成功|挑戰成功|挑战失败|挑戰失敗|挑战结束|挑戰結束|本次积分|本次積分|时间耗尽|時間耗盡");
        const auto wastesSuccessRe = QRegularExpression("挑战成功|挑戰成功|新纪录|新紀錄|挑战结束|挑戰結束");

        for (int stage = 0; stage < 6; ++stage) {
            c_.execution.checkpoint();
            c_.refresh();
            dismissDestructiveDialogIfVisible();

            if (!findText(0.0, 0.0, 0.42, 0.12, QRegularExpression("海域详情|海域詳情"))) {
                if (!clickText(0.10, 0.15, 0.90, 0.85, QRegularExpression("禁忌海域|再生海域|\\b([1-9]|1[01])\\b"), 1.2))
                    break;
            }
            if (!findText(0.0, 0.0, 0.42, 0.12, QRegularExpression("海域详情|海域詳情")))
                break;

            if (!upperTeam.isEmpty() && clickText(0.05, 0.20, 0.55, 0.55, QRegularExpression("队伍一|上半"), 0.8)) {
                selectFormationTeam(upperTeam);
                clickText(0.75, 0.85, 0.99, 0.97, QRegularExpression("确定|確定|确认|確認"), 0.8);
            }
            if (!lowerTeam.isEmpty() && clickText(0.05, 0.30, 0.55, 0.65, QRegularExpression("队伍二|下半"), 0.8)) {
                selectFormationTeam(lowerTeam);
                clickText(0.75, 0.85, 0.99, 0.97, QRegularExpression("确定|確定|确认|確認"), 0.8);
            }

            int tokenFrames=0;
            for(int tries=0;tries<6&&tokenFrames<2;++tries){
                const auto current=readWastesScreen();
                bool ready=raid::sea::isDetail(current)&&!raid::sea::destructivePrompt(current);
                for(int i=0;i<2&&ready;++i){
                    const auto row=raid::sea::unique(current,[&](const auto &w){
                        return w.text==(i?"队伍二":"队伍一")&&w.x()>.36&&w.x()<.50&&
                               w.y()>(i?.56:.30)&&w.y()<(i?.79:.52);
                    });
                    ready=row&&wastesTokenSlot(row->y()+.018)==raid::sea::TokenSlot::Equipped;
                }
                tokenFrames=ready?tokenFrames+1:0;
                if(tokenFrames<2)c_.sleep(.36);
            }
            if(tokenFrames<2)throw NavigationFailure("海墟旧版编队未确认两队信物；请先装备，或在副本配置启用逐层自动配置信物");
            for (int attempt = 0; attempt <= cfg.retryCount; ++attempt) {
                // Never click Reset ("重置" / "清空"). Only click start/retry in bottom-right.
                if (!clickText(0.70, 0.88, 0.95, 0.96,
                               QRegularExpression("开启挑战|開啟挑戰|开始挑战|開始挑戰|再次挑战|再次挑戰"), 2.0)) {
                    break;
                }
                runStageCombat(
                    cfg, [&] { return findText(0.05, 0.05, 0.95, 0.95, wastesResultRe).has_value(); }, true);
                const auto result = waitStageResult(wastesResultRe, 40.0);
                if (result.contains(wastesSuccessRe) || attempt >= cfg.retryCount) {
                    if (!clickText(0.30, 0.75, 0.95, 0.96,
                                   QRegularExpression("^\\s*(返回海墟|返回海域|返回|确认|確認|确定|確定)\\s*$"), 1.5)) {
                        c_.key("esc", 1.2);
                    }
                    break;
                }
                if (!clickText(0.30, 0.75, 0.95, 0.96, QRegularExpression("再次挑战|再次挑戰"), 2.0))
                    break;
            }
            if (findText(0.0, 0.0, 0.42, 0.12, QRegularExpression("海域详情|海域詳情")))
                c_.key("esc", 1.0);
        }
        if (c_.info)
            c_.info("冥歌海墟", "海墟挑战流程已执行完成");
    }

    bool matrixScoreReady(bool stable) const {
        const auto words=raid::matrix::matrixProtocolWords(c_.text(0.,0.,1.,1.),c_.frame.cols,c_.frame.rows,
            [&](const QRect &area){return c_.textScaled(area,.78,1.6);});
        return raid::matrix::matrixSettlementVisible(words,c_.frame.cols,c_.frame.rows,stable);
    }
    // ---- Singularity Matrix (终焉矩阵) ----
    void runMatrix() {
        TaskScope scope(c_, "MatrixTask");
        const auto settings=c_.profile.raidConfig("MatrixTask");
        auto plan=checkedPlan("MatrixTask",settings);
        if(qEnvironmentVariable("OKWW_QA_RAID_PREPARE_ONLY")=="1")plan.matrix.prepareOnly=true;
        preparedOnly_=plan.matrix.prepareOnly;
        if(qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1")plan.matrix.maxTeams=1;
        const auto cfg=readCombatConfig(settings);
        const bool stable=settings.value("Run Stable Protocol").toBool(true);
        if(qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1"&&
           qEnvironmentVariable("OKWW_QA_FINISH_MATRIX_RESULT")=="3565"){
            c_.refresh();
            if(!stable||!matrixScoreReady(true)||
               !findText(.025,.235,.18,.33,QRegularExpression("^3565$")))
                throw NavigationFailure("未核对本次矩阵稳态 3565 分结算；未点击");
            if(!clickText(.62,.84,.78,.95,QRegularExpression("^返回$"),1.2))
                throw NavigationFailure("矩阵结算已确认，但未找到返回");
            if(c_.info)c_.info("终焉矩阵","已核对单队实机结算 3565 分，返回且未启动下一队");
            return;
        }
        const raid::Directory roster(c_.profile.catalog()["characters"].toArray());
        raid::matrix::Run<TaskContext,NavigationFailure> flow(c_,plan,roster,settings,raid::intel::read(c_.profile.dataDirectory(),"dpmatrix"));
        const QRegularExpression mode("终焉矩阵|終焉矩陣");
        try {
        const auto battle=[&](const QRegularExpression &settlement,const std::function<bool()> &caughtUp){
                auto clockSeconds=[&]() -> std::optional<int> {
                    if(!findText(.005,.21,.26,.37,QRegularExpression("当前队伍积分|當前隊伍積分")))return {};
                    auto clock=joinedText(.43,.102,.58,.176);
                    clock.remove(QRegularExpression("\\s+"));
                    const auto match=QRegularExpression("([0-9]{1,2}):([0-5][0-9])(?::[0-9]{1,2})?").match(clock);
                    if(!match.hasMatch())return {};
                    return match.captured(1).toInt()*60+match.captured(2).toInt();
                };
                std::optional<int> previousSeconds;
                bool returned=false;
                double nextMenuCheck=0.,nextHudCheck=0.;
                quint64 resultFrame=0;
                int resultReads=0;
                QScopedValueRollback<std::function<bool()>> hudWatch(combat_.raidSettlementDuringHudWait,[&]{
                    if(c_.execution.now()<nextHudCheck||c_.frameVersion<=resultFrame)return false;
                    nextHudCheck=c_.execution.now()+.42;
                    resultFrame=c_.frameVersion;
                    if(matrixScoreReady(stable))return ++resultReads>=2;
                    resultReads=0;
                    if(caughtUp()){returned=true;return true;}
                    return false;
                });
                const auto settled=[&]{
                    if(returned)return true;
                    if(const auto now=clockSeconds())previousSeconds=now;
                    if(c_.execution.now()>=nextMenuCheck&&!c_.inTeam()){
                        nextMenuCheck=c_.execution.now()+.65;
                        if(caughtUp()){returned=true;return true;}
                    }
                    return findText(.03,.18,.99,.96,settlement).has_value();
                };
                for(int handoff=0;;++handoff){
                try { runStageCombat(cfg,settled,false,[&]{
                    using namespace raid::matrix;
                    KeySearch search;
                    NearKeyApproach nearApproach;
                    const auto deadline=c_.execution.now()+30.;
                    quint64 last=0;
                    bool navigated=false,loggedNearKey=false;
                    const auto localKey=[&](const raid::sea::Screen &screen,bool allowFocus){
                        if(auto cue=nearKey(screen,c_.frame);cue||!allowFocus)return cue;
                        if(!startScreenSafe(screen)||raid::exitflow::raidRetryPrompt(screen)||
                           !raid::sea::rayKeyObjective(screen))return std::optional<NearKey>{};
                        const double w=c_.frame.cols,h=c_.frame.rows;
                        auto focused=screen;
                        // At short distance the ring can merge into the floor; enlarge
                        // the label independently, then require the radial glyph.
                        for(const auto &line:c_.textScaled({qRound(w*.14),qRound(h*.50),qRound(w*.72),qRound(h*.30)},.60,2.0)){
                            const auto word=raid::sea::clean(line.text);
                            if(!QRegularExpression("^[1-5]米$").match(word).hasMatch())continue;
                            const auto p=line.center();
                            const QPointF at(p.x()/w,p.y()/h);
                            if(std::none_of(focused.cbegin(),focused.cend(),[&](const auto &old){
                                return old.text==word&&std::abs(old.x()-at.x())<.025&&std::abs(old.y()-at.y())<.020;
                            }))focused<<raid::sea::Word{word,at};
                        }
                        return nearKey(focused,c_.frame);
                    };
                    const auto visibleAction=[&](const raid::sea::Screen &screen,bool objective){
                        auto action=startAction(screen);
                        if(objective&&!action){
                            const QRect viewport(0,0,c_.frame.cols,c_.frame.rows);
                            const auto focusedAction=[&](const QRect &area){
                                raid::sea::Screen focused=screen;
                                for(const auto &line:c_.textScaled(area.intersected(viewport),.82,1.5)){
                                    const auto point=line.center();
                                    focused<<raid::sea::Word{raid::sea::clean(line.text),{point.x()/c_.frame.cols,point.y()/c_.frame.rows}};
                                }
                                return startAction(focused);
                            };
                            // Same F glyph and search box as Tacet; avoid the generic pickup's
                            // option scrolling and require the Matrix-specific action label.
                            if(const auto f=c_.find("pick_up_f_hcenter_vcenter",{.search=fSearchBox(c_)})){
                                const auto key=f->box;
                                action=focusedAction({qRound(key.x()+key.width()*5.2),qRound(key.y()-.8*key.height()),
                                                      key.width()*7,qRound(key.height()*5.5)});
                            }
                            if(!action)action=focusedAction({qRound(c_.frame.cols*.55),qRound(c_.frame.rows*.40),
                                                              qRound(c_.frame.cols*.36),qRound(c_.frame.rows*.34)});
                        }
                        return action;
                    };
                    while(c_.execution.now()<deadline){
                        const auto screen=readWastesScreen();
                        if(c_.frameVersion<=last){c_.sleep(.16);continue;}
                        last=c_.frameVersion;
                        if(settled())return true;
                        const bool safe=startScreenSafe(screen),hud=safe&&c_.inTeam();
                        if(hud&&(countdownActive()||combat_.active()))return true;
                        const bool objective=hud&&raid::sea::rayKeyObjective(screen);
                        const auto action=hud?visibleAction(screen,objective):std::nullopt;
                        const auto marker=objective&&!action?keyMarker(c_.frame):std::nullopt;
                        if(objective&&!action){
                            if(const auto nearby=localKey(screen,!marker)){
                                search.missPrompt();
                                const auto nudge=nearApproach.step(*nearby);
                                if(nudge.action==StartMove::Stop)break;
                                if(nudge.action==StartMove::Strafe||nudge.action==StartMove::Forward){
                                    if(!loggedNearKey&&c_.info)c_.info("终焉矩阵",QString("已核对回音之钥与 %1 米距离，短步接近，不盲按 F").arg(nearby->meters));
                                    loggedNearKey=true;
                                }
                                if(nudge.action==StartMove::Strafe)c_.input.key(nudge.amount<0.?"a":"d",std::abs(nudge.amount));
                                if(nudge.action==StartMove::Forward)c_.input.key("w",nudge.amount);
                                c_.sleep(.22);
                                continue;
                            }
                        }
                        nearApproach.lose();
                        const auto move=search.step(safe,hud,objective,action?std::optional<QPointF>{action->at}:std::nullopt,
                                                    marker);
                        if(move.action==StartMove::Stop)break;
                        if(move.action==StartMove::Interact){
                            c_.key("f",.12);
                            if(cfg.fDelay>0.)c_.sleep(cfg.fDelay);
                            if(c_.info)c_.info("终焉矩阵","已核对场内挑战机关并启动，按所选模式接管");
                            return true;
                        }
                        if(move.action==StartMove::Follow){
                            if(c_.info)c_.info("终焉矩阵","已核对回音之钥图标，使用无音区同一套目标寻路");
                            std::optional<QPointF> target;
                            int lost=0;
                            bool centered=false;
                            const auto stopWalking=[&]{
                                auto pathScreen=readWastesScreen();
                                for(int attempt=0;c_.frameVersion<=last&&attempt<3;++attempt){
                                    c_.sleep(.05);pathScreen=readWastesScreen();
                                }
                                if(c_.frameVersion<=last)return true;
                                last=c_.frameVersion;
                                if(settled()||!startScreenSafe(pathScreen)||!c_.inTeam()||
                                   countdownActive()||combat_.active()||!raid::sea::rayKeyObjective(pathScreen)||
                                   visibleAction(pathScreen,true))return true;
                                if(localKey(pathScreen,false))return true;
                                target=keyMarker(c_.frame);
                                if(!target)return ++lost>=2;
                                lost=0;
                                const double offCenter=std::abs(target->x()-.50);
                                if(centered&&offCenter>.10)return true; // next segment reacquires lateral alignment
                                centered=centered||offCenter<=keyGuideXTolerance;
                                return false;
                            };
                            const double remaining=deadline-c_.execution.now();
                            if(remaining>.4)world_.walkToBox([&]() -> std::optional<Match>{
                                if(!target)return {};
                                const auto x=qRound(target->x()*c_.frame.cols),y=qRound(target->y()*c_.frame.rows);
                                return Match{"matrix-ray-key",QRect(x-8,y-8,16,16),1.};
                            },stopWalking,std::min(remaining,7.0),keyGuideYOffset,keyGuideXTolerance,false);
                            continue;
                        }
                        if(move.action==StartMove::Turn||move.action==StartMove::Forward){
                            if(!navigated&&c_.info)c_.info("终焉矩阵","已进场，正在按场内标记寻找回音之钥");
                            navigated=true;
                            if(move.action==StartMove::Turn)c_.input.relative(move.amount,0);
                            else c_.input.key("w",move.amount);
                        }
                        c_.sleep(.23);
                    }
                    throw ExecutionFailure("终焉矩阵：已进场，但没找到可确认的「开启挑战」交互。保留成绩，不重复进入或重置。",
                                           raid::matrixRecoveryUnconfirmed);
                });
                } catch(const NavigationFailure &e) {
                    const auto reason=errorText(e);
                    const bool switchBreak=reason.contains("本轮连招中断次数达到上限")&&
                        (reason.contains("切换角色时队伍界面消失")||reason.contains("角色切换超时"));
                    if(!switchBreak&&!raid::sea::recoverableCombatBreak(reason))throw;
                    const auto before=previousSeconds;
                    std::optional<int> last;
                    int confirmed=0;
                    bool resume=false;
                    for(int n=0;n<20;++n){
                        c_.execution.checkpoint();c_.refresh();
                        if(matrixScoreReady(stable))return QStringLiteral("队伍得分");
                        if(caughtUp())return QString{};
                        const auto screen=readWastesScreen();
                        using S=raid::exitflow::State;
                        const auto state=raid::exitflow::classify(screen).state;
                        if(state==S::MatrixTeam){c_.sleep(.32);continue;}
                        if(state!=S::Unknown)break;
                        const auto now=clockSeconds();
                        if(handoff==0&&before&&now&&*now>0&&*now<=*before+1&&
                           (!last||*now<=*last)&&countdownActive()&&c_.inTeam()){
                            last=now;
                            if(++confirmed>=2){resume=true;break;}
                        }else{confirmed=0;last.reset();}
                        c_.sleep(.30);
                    }
                    if(!resume)return QString{};
                    combat_.clearFGrace();
                    if(c_.info)c_.info("终焉矩阵","队伍栏已恢复，核对计时仍在继续；仅接回同一轮，不重开");
                    continue;
                }
                if(returned)return QString{};
                const auto until=c_.execution.now()+40.;
                do{
                    c_.execution.checkpoint();c_.refresh();
                    if(const auto line=findText(.05,.05,.95,.95,settlement))return line->text;
                    if(caughtUp())return QString{};
                    c_.sleep(.40);
                }while(c_.execution.now()<until);
                return QString{};
                }
            };
            QString resumedAccount;
            qint64 resumedTotal=-1;
            const auto started=readWastesScreen();
            if(raid::matrix::resumeArenaShell(started)){
                const auto witness=raid::matrix::PrestartWitness::read(c_.runtimeDataDir,QDateTime::currentSecsSinceEpoch());
                auto prove=[&](const raid::sea::Screen &screen){
                    if(!witness||!raid::matrix::resumeArenaShell(screen)||!c_.inTeam()||countdownActive()||
                       (!raid::matrix::startAction(screen)&&!raid::matrix::keyMarker(c_.frame)))return QString{};
                    auto account=raid::matrix::resumeArenaAccount(screen);
                    if(account.isEmpty()){
                        const auto area=raid::matrix::matrixAccountArea(c_.frame.cols,c_.frame.rows);
                        QStringList a,b;
                        for(const auto &line:c_.textScaled(area,.82,1.6))a<<line.text;
                        for(const auto &line:c_.textScaled(area,.78,2.0))b<<line.text;
                        account=raid::matrix::isolatedMatrixAccount(a);
                        if(account!=raid::matrix::isolatedMatrixAccount(b))return QString{};
                    }
                    return witness->agrees(account,stable,QDateTime::currentSecsSinceEpoch())?account:QString{};
                };
                const auto first=prove(started);
                const auto frame=c_.frameVersion;
                c_.sleep(.25);
                const auto second=prove(readWastesScreen());
                if(first.isEmpty()||first!=second||c_.frameVersion<=frame||!cfg.autoCombat||preparedOnly_)
                    throw NavigationFailure("终焉矩阵：保留现场：已在场内，但无法核对同账号、同协议的未开战记录，未退出或重开。");
                resumedAccount=second;
                resumedTotal=witness->total;
                if(c_.info)c_.info("终焉矩阵",QString("已核对同账号第 %1 队场内开战点，从当前队伍直接接续；原累计 %2 分").arg(witness->team).arg(resumedTotal));
                battle(QRegularExpression("^(?:队伍得分|隊伍得分|当前总积分|當前總積分)(?:[:：]?[0-9,，]+)?$|^(?:下一队伍|下一隊伍|挑战结束|挑戰結束)$"),[]{return false;});
                if(!matrixScoreReady(stable))
                    throw NavigationFailure("终焉矩阵：保留现场：接续后尚未核对到结算，未重开。");
            }
            flow.run([&]{return openPeriodicChallenge(mode);},battle,raid::matrix::Faces::directory(),[&]{
                try{return leaveKnownRaid({},true)&&openPeriodicChallenge(mode);}
                catch(const NavigationFailure &){return false;}
            },cfg.retryCount,resumedAccount,resumedTotal);
        }catch(const NavigationFailure &e){
            const auto why=errorText(e);
            if(!why.contains("终焉矩阵：保留现场：")&&!why.contains("仍在挑战场内，未开启新副本"))throw;
            throw ExecutionFailure(why,raid::matrixRecoveryUnconfirmed);
        }
    }
};

} // namespace

void leaveHighDifficultyBeforeDaily(TaskContext &context, CombatSession &combat) {
    EndgameRunner(context,combat).prepareDailyHandoff();
}

void prepareGameTaskStartup(TaskContext &context, CombatSession &combat) {
    EndgameRunner(context,combat).prepareGameTaskStartup();
}

void runEndgameTask(TaskContext &context, CombatSession &combat, const QString &taskId) {
    EndgameRunner runner(context, combat);
    runner.waitForStartup(taskId);
    context.state->pendingRaidExit=taskId;
    if (taskId == "TowerTask") {
        runner.runTower();
    } else if (taskId == "WastesTask") {
        runner.runWastes();
    } else if (taskId == "MatrixTask") {
        runner.runMatrix();
    } else {
        fail("未知的高难本任务：" + taskId);
    }
    runner.finishRaidNavigation(taskId);
}

} // namespace okww::runtime


