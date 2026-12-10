#include "runtime/task.hpp"
#include "runtime/interaction.hpp"
#include "runtime/stamina.hpp"
#include "runtime/instance_flow.hpp"
#include "runtime/echo_operations.hpp"
#include "runtime/garden.hpp"
#include "runtime/echo_farm.hpp"
#include "runtime/daily.hpp"
#include "runtime/multi_account.hpp"
#include "runtime/combat_session.hpp"
#include "runtime/diagnostics.hpp"
#include "runtime/resource_failure.hpp"
#include "runtime/workflow_abi.hpp"
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <QtTest>
using namespace okww;
using namespace okww::runtime;
namespace {
struct SceneClock : Clock {
    double time = 0;
    double minimumStep = 0;
    std::function<void()> tick;
    double now() const override { return time; }
    void sleep(double seconds) override {
        time += std::max(seconds, minimumStep);
        if (time > 1000)
            fail("离线回放超出时间限制");
        if (tick)
            tick();
    }
};
struct Scenes {
    const QString root = OKWW_SOURCE_ROOT;
    Templates templates{root + "/assets/coco_annotations.json"};
    QTemporaryDir directory;
    Profile profile{directory.path(), root + "/native/resources/catalog.json"};
    Config config = Config::defaults();
    SceneClock clock;
    ExecutionGate gate;
    Execution execution{gate, gate.start(), clock};
    QSize size;
    QString scene = "blank";
    QMap<QString, cv::Mat> frames;
    QMap<QString, QVector<TextLine>> words;
    QVector<QJsonObject> events;
    std::function<void(QJsonObject)> action;
    std::function<QVector<TextLine>(const cv::Mat &, QRect)> scaledText;
    std::function<QVector<TextLine>(QRect, QVector<TextLine>)> textOverride;
    QPoint pointer;
    Input input;
    TaskContext c;
    explicit Scenes(QSize dimensions = {1920, 1080})
        : size(dimensions), input(
                                settings(dimensions), dimensions, true,
                                [this](QJsonObject event) {
                                    events << event;
                                    if (event["op"] == "absolute")
                                        pointer = {event["x"].toInt(), event["y"].toInt()};
                                    if (action)
                                        action(event);
                                    return QJsonObject{};
                                },
                                execution),
          c(
              execution, input, templates, profile, [this] { return frames[scene]; },
              [this](const cv::Mat &image, QRect area, double) {
                  if (image.cols != size.width() && scaledText)
                      return scaledText(image, area);
                  QVector<TextLine> out;
                  for (auto line : words[scene])
                      if (area.contains(line.center().toPoint()))
                          out << line;
                  if (textOverride) return textOverride(area, out);
                  return out;
              }) {
        c.wallTime = [] { return QDateTime(QDate(2030, 1, 2), QTime(12, 0)); };
        frame("blank", {});
        frame("world", {"char_2_text", "char_3_text", "world_earth_icon"});
        frame("realm", {"char_2_text", "char_3_text", "illusive_realm_exit"});
    }
    Config settings(QSize dimensions) {
        config.set("capture.output_width", dimensions.width());
        config.set("capture.output_height", dimensions.height());
        config.set("kmbox.desktop_width", dimensions.width());
        config.set("kmbox.desktop_height", dimensions.height());
        return config;
    }
    void frame(QString name, QStringList features) {
        cv::Mat image(size.height(), size.width(), CV_8UC3, cv::Scalar(17, 23, 31));
        for (auto feature : features) {
            auto r = templates.box(feature, size);
            auto pattern = templates.pattern(feature, size);
            if (pattern.channels() == 1)
                cv::cvtColor(pattern, pattern, cv::COLOR_GRAY2BGR);
            if (r.x() < 0 || r.y() < 0 || r.right() >= size.width() || r.bottom() >= size.height())
                fail("回放模板超出画布：" + feature);
            pattern.copyTo(image(cv::Rect(r.x(), r.y(), r.width(), r.height())));
        }
        frames[name] = image;
    }
    TextLine word(QString text, double x, double y, double w = .12, double h = .03) {
        return {text, gameBox(frames["blank"], x, y, x + w, y + h), .99};
    }
    void show(QString name) {
        scene = name;
        c.refresh();
    }
    bool leftUp(const QJsonObject &e) const {
        return e["op"] == "button" && e["name"] == "left" && !e["down"].toBool();
    }
    bool keyUp(const QJsonObject &e, int key) const {
        return e["op"] == "key" && e["code"].toInt() == key && !e["down"].toBool();
    }
    int clicks() const {
        return int(std::count_if(events.begin(), events.end(), [&](auto e) { return leftUp(e); }));
    }
};
} // namespace
class WorkflowTests : public QObject {
    Q_OBJECT
  private slots:
    void titleConnectRequiresStableButton_data() {
        QTest::addColumn<QString>("scenario");
        QTest::addColumn<bool>("expectedClick");
        QTest::newRow("remote-title") << QString("title") << true;
        QTest::newRow("button-disappears") << QString("loading") << false;
        QTest::newRow("phone-login") << QString("phone") << false;
        QTest::newRow("unrelated-status") << QString("status") << false;
    }
    void titleConnectRequiresStableButton() {
        QFETCH(QString, scenario);
        QFETCH(bool, expectedClick);
        Scenes s;
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        s.c.task = "AutoLoginTask";
        s.frames["title"] = s.frames["blank"];
        s.words["title"] = {s.word(scenario == "status" ? "无法点击连接" : "点击连接", .468, .923, .064)};
        if (scenario == "phone")
            s.words["title"].append(s.word("+86", .45, .43));
        if (scenario == "loading")
            s.clock.tick = [&] { if (s.clock.time >= 4.) s.scene = "blank"; };
        s.show("title");

        QCOMPARE(s.c.login(), expectedClick);
        QCOMPARE(s.clicks(), expectedClick ? 1 : 0);
        if (expectedClick)
            QVERIFY(s.words["title"].front().box.contains(s.pointer));
        QVERIFY(s.input.idle());
    }
    void cameraResetDoesNotMoveCapturedGamePointer() {
        Scenes s;
        s.show("world");
        WorldInteraction(s.c).centerCamera();
        int down=0,up=0;
        for(const auto &e:s.events) {
            QVERIFY(e["op"]!="absolute" && e["op"]!="move");
            if(e["op"]=="button" && e["name"]=="middle") {
                if(e["down"].toBool())++down;else ++up;
            }
        }
        QCOMPARE(down,1);QCOMPARE(up,1);QVERIFY(s.input.idle());
    }
    void nestEntranceMustBeReachedBeforeCombatOrLoot_data() {
        QTest::addColumn<QString>("scenario");
        for(auto name:{"walk-to-entrance","unreachable","direct-team","interaction-stalled"})
            QTest::newRow(name)<<QString(name);
    }
    void nestEntranceMustBeReachedBeforeCombatOrLoot() {
        QFETCH(QString,scenario);
        using Op=rust::WorkflowOp;
        QString page=scenario=="direct-team"?"team":"map";
        int walks=0,interactions=0,starts=0,rounds=0,searches=0,skips=0,leaves=0;
        double now=0;
        rust::workflowRun(rust::WorkflowMethod::NestFight,{},[&](Op op,const double *a,double *out) {
            switch(op) {
            case Op::Now:out[0]=now;break;
            case Op::Checkpoint:case Op::Refresh:case Op::ClickNestTarget:break;
            case Op::Sleep:case Op::ExecutionWait:now+=a[0];break;
            case Op::FindNestInterface:out[0]=page=="map" || page=="team";break;
            case Op::NestInterfaceTeam:out[0]=page=="team";break;
            case Op::FindNestTravel:case Op::NestTravelExists:out[0]=1;break;
            case Op::ClickNestTravel:page="world";break;
            case Op::FindNestConfirm:case Op::NestTravelStillVisible:out[0]=0;break;
            case Op::NestWaitTeam:out[0]=1;break;
            case Op::CombatActive:out[0]=page=="fight";break;
            case Op::NestInteractVisible:out[0]=page=="entrance";break;
            case Op::NestWalkApproach:
                ++walks;out[0]=scenario!="unreachable";
                if(out[0])page="entrance";
                break;
            case Op::Key:
                if(a[0]!=6)fail("聚落进入流程发送了意外按键");
                ++interactions;
                if(scenario!="interaction-stalled")page="team";
                break;
            case Op::NavStartChallenge:++starts;page="fight";break;
            case Op::NestCombatRound:
                if(page!="fight")fail("尚未进入战斗就执行连招");
                ++rounds;out[0]=1;break;
            case Op::CaptureOnly:case Op::Captured:out[0]=1;break;
            case Op::NestWalkInteract:case Op::NestFindEcho:++searches;out[0]=0;break;
            case Op::MarkNestUnreachable:++skips;break;
            case Op::HasInfo:out[0]=0;break;
            case Op::LeaveNest:++leaves;break;
            default:fail("聚落测试遇到未预期的操作："+QString::number(int(op)));
            }
        });
        const bool reached=scenario=="walk-to-entrance" || scenario=="direct-team";
        QCOMPARE(rounds,reached?1:0);QCOMPARE(starts,reached?1:0);
        QCOMPARE(skips,reached?0:1);QCOMPARE(leaves,reached?1:0);
        QCOMPARE(searches,0);
        if(scenario=="walk-to-entrance") {QCOMPARE(walks,1);QCOMPARE(interactions,1);}
        if(scenario=="unreachable") {QCOMPARE(walks,1);QCOMPARE(interactions,0);}
    }
    void selectedCultivationNestDoesNotReuseGuideCoordinates() {
        using Op = rust::WorkflowOp;
        double now = 0.;
        int clicks = 0, rounds = 0, searches = 0, knownTab = 0;
        rust::workflowRun(rust::WorkflowMethod::NestFight, {}, [&](Op op, const double *a, double *out) {
            switch (op) {
            case Op::Now: out[0] = now; break;
            case Op::Sleep: case Op::ExecutionWait: now += a[0]; break;
            case Op::Checkpoint: case Op::Refresh: case Op::SetCaptured: case Op::MiddleClick: break;
            case Op::ClickNestTarget: ++clicks; break;
            case Op::FindNestInterface: case Op::FindNestTravel: case Op::NestTravelExists: case Op::NestWaitTeam:
                out[0] = 1;
                break;
            case Op::ClickNestTravel: break;
            case Op::FindNestConfirm: case Op::NestTravelStillVisible: case Op::NestInterfaceTeam:
            case Op::CaptureOnly: case Op::Captured: case Op::NestWalkInteract:
                out[0] = 0;
                break;
            case Op::CombatActive: out[0] = rounds == 0; break;
            case Op::NestCombatRound: ++rounds; out[0] = 1; break;
            case Op::NestFindEcho: ++searches; out[0] = 0; break;
            case Op::NestTargetTab: ++knownTab; out[0] = -1; break;
            default: fail("养成聚落试图使用未确认的导航动作：" + QString::number(int(op)));
            }
        });
        QCOMPARE(clicks, 1);
        QCOMPARE(rounds, 1);
        QCOMPARE(searches, 1);
        QCOMPARE(knownTab, 1);
    }
    void dailyNestFinishesCombatBeforePostCaptureAndMarksTriedAfterOneRetry() {
        using Op = rust::WorkflowOp;
        double now = 0.;
        int clicks = 0, rounds = 0, searches = 0, skips = 0, combatChecks = 0, picks = 0;
        QCOMPARE(rust::workflowRun(rust::WorkflowMethod::NestCombatCheck, {}, [&](Op op, const double *, double *out) {
            if (op == Op::CaptureOnly) { out[0] = 1; return; }
            if (op == Op::NestPick) { ++picks; out[0] = 1; return; }
            fail("NestCombatCheck unexpectedly ran op " + QString::number(int(op)));
        })[0], 1.);
        QCOMPARE(picks, 0);

        rust::workflowRun(rust::WorkflowMethod::NestFight, {}, [&](Op op, const double *a, double *out) {
            switch (op) {
            case Op::Now: out[0] = now; break;
            case Op::Sleep: case Op::ExecutionWait: now += a[0]; break;
            case Op::Checkpoint: case Op::Refresh: case Op::SetCaptured: case Op::MiddleClick:
            case Op::NavPrepareBook: case Op::OpenBossBook: case Op::NestCategory:
            case Op::ClickNestTravel: case Op::NestRunForward:
                break;
            case Op::ClickNestTarget: ++clicks; break;
            case Op::FindNestInterface: case Op::FindNestTravel: case Op::NestTravelExists:
            case Op::NestWaitTeam: case Op::FindNestTravelProbe:
                out[0] = 1;
                break;
            case Op::FindNestConfirm: case Op::NestTravelStillVisible: case Op::NestInterfaceTeam:
            case Op::CapturedNoticeArea: case Op::CapturedNoticeFeature:
            case Op::Captured: case Op::NestWalkInteract: case Op::HasInfo:
                out[0] = 0;
                break;
            case Op::CaptureOnly: out[0] = 1; break;
            case Op::CombatActive:
                ++combatChecks;
                out[0] = (combatChecks == 1 || combatChecks == 2) ? 1 : 0; // 1st: engage; 2nd: 1-frame flicker after echo search
                break;
            case Op::NestCombatRound: ++rounds; out[0] = 1; break;
            case Op::NestFindEcho: ++searches; out[0] = 0; break;
            case Op::NestTargetTab: out[0] = 0; break;
            case Op::MarkNestUnreachable: ++skips; break;
            default: fail("每日聚落测试遇到未预期操作：" + QString::number(int(op)));
            }
        });
        QCOMPARE(rounds, 1);
        QCOMPARE(clicks, 2);
        QCOMPARE(searches, 2);
        QCOMPARE(skips, 1);
    }
    void guideAtTopSelectsVisibleSecondRowWithoutScrolling() {
        Scenes s;
        s.frame("book",{"gray_book_boss"});s.frame("map",{"gray_teleport"});
        for(int i=0;i<3;++i) {
            const double y=.3+i*.2;
            s.words["book"].append(s.word(QString("副本%1").arg(i+1),.45,y-.05,.2));
            s.words["book"].append(s.word("前往",.89,y,.04));
        }
        int scrolls=0,selected=-1;
        s.action=[&](const auto &e) {
            if(e["op"]=="wheel")++scrolls;
            if(s.leftUp(e) && s.scene=="book") {
                selected=pixelRound((double(s.pointer.y())/s.size.height()-.315)/.2);
                s.scene="map";
            }
        };
        s.show("book");
        QVERIFY(!Navigation(s.c).selectBookEntry(2,3));
        QCOMPARE(selected,1);QCOMPARE(scrolls,0);QVERIFY(s.input.idle());
    }
    void captureCardMustNotTreatGoldenHudAsEnemyLock() {
        for(const QSize size:{QSize(1280,720),QSize(1600,900),QSize(1920,1080),QSize(2560,1440)}) {
            Scenes s(size);s.c.task="AutoCombatTask";
            const auto box=s.templates.box(size.width()==1600?"has_target_169":"has_target",size);
            auto patch=readImage(s.root+"/tests/fixtures/remote-target/golden-unlocked.png");
            cv::resize(patch,patch,{box.width(),box.height()});
            patch.copyTo(s.frames["world"](cv::Rect(box.x(),box.y(),box.width(),box.height())));
            s.frame("fight",{size.width()==1600?"has_target_169":"has_target","char_2_text","char_3_text"});
            for(bool nv12:{false,true}) {
                if(nv12)for(const auto &name:{QString("world"),QString("fight")}) {
                    cv::Mat planar;cv::cvtColor(s.frames[name],planar,cv::COLOR_BGR2YUV_I420);
                    const int pixels=size.width()*size.height();
                    Frame f;f.width=size.width();f.height=size.height();f.stride=f.width;f.format=PixelFormat::NV12;
                    f.bytes.resize(pixels*3/2);std::memcpy(f.bytes.data(),planar.data,size_t(pixels));
                    const auto u=planar.data+pixels,v=u+pixels/4;
                    for(int i=0;i<pixels/4;++i){f.bytes[pixels+i*2]=char(u[i]);f.bytes[pixels+i*2+1]=char(v[i]);}
                    s.frames[name]=inferenceImage(f,s.config);
                }
                s.events.clear();s.show("world");CombatVision vision(s.c,s.root+"/native/resources/characters.json");
                QVERIFY2(!vision.hasTarget(false,true),qPrintable(QString::fromUtf8(QJsonDocument(vision.targetEvidence()).toJson())));
                CombatSession combat(s.c,s.root,s.directory.path());combat.targetEnemyTimeout=.2;
                QVERIFY(!combat.active());QVERIFY(s.events.isEmpty());
                s.show("fight");QVERIFY(vision.hasTarget(false,true));QVERIFY(combat.active());
                s.c.refresh();QVERIFY(combat.active());
                s.clock.time+=2;s.show("world");QVERIFY(!combat.active());
                QVERIFY(!s.c.state->inCombat);QVERIFY(s.input.idle());
            }
        }
    }
    void goldenRemoteBackgroundNeverStartsOrSustainsCombat() {
        for(bool local:{false,true})for(const QSize size:{QSize(1280,720),QSize(1920,1080),QSize(2560,1440)}) {
            Scenes s(size);s.c.streamedCapture=true;s.c.task="AutoCombatTask";
            s.c.localDesktopGame=local;
            const auto box=s.templates.box("has_target",size);
            auto patch=readImage(s.root+"/tests/fixtures/remote-target/golden-unlocked.png");
            cv::resize(patch,patch,{box.width(),box.height()});
            patch.copyTo(s.frames["world"](cv::Rect(box.x(),box.y(),box.width(),box.height())));
            for(int height:{size.height(),540}) {
                cv::Mat small;
                cv::resize(s.frames["world"],small,{height*16/9,height});
                std::vector<uchar> encoded;cv::imencode(".jpg",small,encoded,{cv::IMWRITE_JPEG_QUALITY,45});
                cv::resize(cv::imdecode(encoded,cv::IMREAD_COLOR),s.frames["remote"],{size.width(),size.height()});
                s.show("remote");CombatVision vision(s.c,s.root+"/native/resources/characters.json");
                QVERIFY(!vision.hasTarget(false,true));QVERIFY(!vision.healthBar(true));
                CombatSession combat(s.c,s.root,s.directory.path());combat.targetEnemyTimeout=.2;
                QVERIFY(!combat.active());QVERIFY(s.events.isEmpty());
            }
            s.frame("fight",{"has_target","char_2_text","char_3_text"});s.show("fight");
            CombatSession combat(s.c,s.root,s.directory.path());combat.targetEnemyTimeout=.2;
            QVERIFY(combat.active());s.c.refresh();QVERIFY(combat.active());
            s.clock.time+=1.1;s.show("world");QVERIFY(!combat.active());
            QVERIFY(!s.c.state->inCombat);QVERIFY(s.input.idle());
        }
    }
    void dailyActivityAboveTheRewardThresholdRemainsComplete() {
        for(int points:{100,140,180,240}) {
            Scenes s;s.c.streamedCapture=true;s.frame("daily",{"gray_book_quest"});
            s.words["daily"]={s.word("活跃度",.15,.12),s.word("活跃度",.195,.91),
                s.word(QString::number(points),.195,.84,.06,.05)};
            for(int i=0;i<5;++i)s.words["daily"].append(s.word(QString::number(20*(i+1)),.35+i*.133,.895,.025));
            s.show("daily");QJsonObject observation;
            const auto value=observeDailyProgress(s.c,&observation);
            QCOMPARE(value.points,points);QVERIFY(value.ready());
            QVERIFY(observation["page_confirmed"].toBool());QVERIFY(s.events.isEmpty());
        }
        Scenes s;s.c.streamedCapture=true;s.frame("daily",{"gray_book_quest"});
        s.words["daily"]={s.word("活跃度",.15,.12),s.word("活跃度",.195,.91),
            s.word("999",.195,.84,.06,.05)};s.show("daily");
        QCOMPARE(observeDailyProgress(s.c).points,-1);
    }
    void resourceIconsIdentifyCountersWithoutASlashAndIgnoreTheOverlay() {
        Scenes s;s.c.streamedCapture=true;
        s.frame("resources",{"waveplate_counter_icon_hcenter","reserve_counter_icon_hcenter"});
        s.words["resources"]={s.word("95",.578,.043,.025,.035),s.word("240",.72,.043,.035,.035),
            s.word("FPS",.856,.01),s.word("999",.85,.05,.04,.025)};
        s.show("resources");const auto value=readStamina(s.c);
        QCOMPARE(value.current,240);QCOMPARE(value.reserve,95);QCOMPARE(value.total,335);
        QVERIFY(s.events.isEmpty());
        s.words["resources"].append(s.word("10",.70,.043,.02,.035));s.c.refresh();
        QCOMPARE(readStamina(s.c).current,-1); // Two plausible numbers never consume a resource.
        QVERIFY(s.events.isEmpty());
    }
    void desktopPlayerHudCannotKeepCombatAlive() {
        for (bool desktop : {false,true})
        for (const QSize size : {QSize(1280,720), QSize(1920,1080), QSize(2560,1440)}) {
            Scenes s(size); s.c.streamedCapture=desktop; s.c.task="AutoCombatTask";
            s.frame("fight",{"has_target","char_2_text","char_3_text"});
            auto &world=s.frames["world"];
            const auto draw=[&](double x,double y,double w,double h) {
                cv::rectangle(world,cv::Rect(int(size.width()*x),int(size.height()*y),
                    int(size.width()*w),std::max(3,int(size.height()*h))),cv::Scalar(65,70,200),cv::FILLED);
            };
            draw(.36,.95,.19,.006); // Player forte/HP.
            draw(.89,.13,.05,.006); // Remote-client/performance overlay.
            draw(.02,.06,.05,.006); // Minimap decoration.
            s.show("fight");
            CombatSession combat(s.c,s.root,s.directory.path()); combat.targetEnemyTimeout=.2;
            QVERIFY(combat.active()); s.c.refresh(); QVERIFY(combat.active());
            s.clock.time+=1.1; s.show("world");
            CombatVision vision(s.c,s.root+"/native/resources/characters.json");
            QVERIFY(!vision.healthBar(true));
            QVERIFY(!combat.active()); QVERIFY(!s.c.state->inCombat); QVERIFY(s.input.idle());
            cv::rectangle(world,cv::Rect(size.width()/3,size.height()/3,size.width()/12,
                std::max(3,size.height()/180)),cv::Scalar(65,70,200),cv::FILLED);
            s.show("world"); QVERIFY(vision.healthBar(true));
        }
    }
    void echoFinishingKeepsAConfirmedSliverAndExpiresOnAnUnchangedFrame_data() {
        QTest::addColumn<QString>("mode");
        QTest::newRow("dxgi-local") << QString("local");
        QTest::newRow("dxgi-remote") << QString("remote");
        QTest::newRow("capture-card") << QString("card");
    }
    void echoFinishingKeepsAConfirmedSliverAndExpiresOnAnUnchangedFrame() {
        QFETCH(QString, mode);
        Scenes s;
        s.c.task = mode == "card" ? "FarmEchoTask" : "FarmEchoTask2";
        s.c.streamedCapture = mode != "card";
        s.c.localDesktopGame = mode == "local";
        s.frame("locked", {"has_target", "char_2_text", "char_3_text"});
        s.frame("low", {"no_target", "char_2_text", "char_3_text"});
        cv::rectangle(s.frames["low"], {680, 56, 7, 10}, cv::Scalar(60, 175, 234), cv::FILLED);
        if (mode == "remote") {
            cv::Mat small;
            cv::resize(s.frames["low"], small, {1280, 720}, 0, 0, cv::INTER_AREA);
            std::vector<uchar> encoded;
            cv::imencode(".jpg", small, encoded, {cv::IMWRITE_JPEG_QUALITY, 42});
            cv::resize(cv::imdecode(encoded, cv::IMREAD_COLOR), s.frames["low"], {1920, 1080});
        }
        s.words["low"] = {s.word("Lv. 90 Boss", .44, .014, .12, .025)};
        s.frames["no-title"] = s.frames["low"].clone();
        s.show("low");
        CombatVision vision(s.c, s.root + "/native/resources/characters.json");
        QVERIFY(!vision.healthBar(true));
        QVERIFY(!vision.shiftedHealthBar());
        QVERIFY(vision.lowBossHealth());
        CombatSession combat(s.c, s.root, s.directory.path());
        combat.targetEnemyTimeout = .2;
        QVERIFY(!combat.active());
        QVERIFY(s.events.isEmpty());
        s.show("locked");
        QVERIFY(combat.active());
        s.clock.time += .3;
        s.show("low");
        QVERIFY(combat.active());
        s.clock.time += .3;
        s.show("no-title");
        QVERIFY(!vision.lowBossHealth());
        QVERIFY(combat.active());
        s.clock.time += 1.6;
        QVERIFY(!combat.active());
        QVERIFY(!s.c.state->inCombat);
        QVERIFY(s.input.idle());
    }
    void echoRoundCanReenterWithOnlyConfirmedBossSliver() {
        Scenes s;
        s.c.task = "FarmEchoTask2";
        s.c.streamedCapture = true;
        s.frame("low", {"no_target", "char_2_text", "char_3_text"});
        cv::rectangle(s.frames["low"], {680, 56, 7, 10}, cv::Scalar(60, 175, 234), cv::FILLED);
        s.words["low"] = {s.word("Lv. 90 Boss", .44, .014, .12, .025)};
        s.show("low");

        CombatSession combat(s.c, s.root, s.directory.path());
        QVERIFY(!combat.active());
        QVERIFY(combat.hasEchoBossHealth());
        bool entered = false;
        combat.onCombatCheck = [&]() -> bool {
            entered = true;
            throw Cancelled{};
        };
        CombatOptions options;
        options.waitSeconds = 1.;
        options.target = true;
        QVERIFY_THROWS_EXCEPTION(Cancelled, combat.combatOnce(options));
        QVERIFY(entered);
        QVERIFY(s.input.idle());
    }
    void localDesktopBgraFramesRecognizeEachMemberAndStopAtTheEndOfCombat() {
        for(const auto backend:QStringList{"DXGI","WIN32"})for(const QSize size:
            {QSize(1280,720),QSize(1920,1080),QSize(2560,1440)}) {
            Scenes s(size);s.c.streamedCapture=true;s.c.task="AutoCombatTask";
            s.c.observeDesktopImage({{"executable","Client-Win64-Shipping.exe"}});
            QVERIFY(!s.c.streamedImage());
            for(int current=0;current<3;++current) {
                QStringList markers{"has_target","world_earth_icon"};
                for(int i=0;i<3;++i)if(i!=current)markers<<QString("char_%1_text").arg(i+1);
                const auto name=backend+QString::number(current);s.frame(name,markers);
                cv::Mat bgra;cv::cvtColor(s.frames[name],bgra,cv::COLOR_BGR2BGRA);
                Frame f;f.width=bgra.cols;f.height=bgra.rows;f.stride=int(bgra.step[0]);
                f.format=PixelFormat::BGRA32;
                f.bytes=QByteArray(reinterpret_cast<const char *>(bgra.data),f.stride*f.height);
                auto config = s.config;
                config.set("capture.source", "desktop");
                config.set("capture.local_backend", backend);
                config.set("original_pc.recognition_width", size.width());
                config.set("original_pc.recognition_height", size.height());
                s.frames[name]=inferenceImage(f,config);
                QCOMPARE(s.frames[name].cols, size.width());
                QCOMPARE(s.frames[name].rows, size.height());
                s.show(name);
                const auto hud=s.c.party();QVERIFY(hud.visible);QCOMPARE(hud.current,current);QCOMPARE(hud.size,3);
                CombatVision vision(s.c,s.root+"/native/resources/characters.json");
                QVERIFY(vision.hasTarget());
                CombatSession combat(s.c,s.root,s.directory.path());combat.targetEnemyTimeout=.2;
                QVERIFY(combat.active());s.c.refresh();QVERIFY(combat.active());
                s.clock.time+=1.1;s.show("world");
                QVERIFY(!vision.hasTarget());QVERIFY(!vision.healthBar(true));
                QVERIFY(!combat.active());QVERIFY(s.input.idle());
            }
        }
    }
    void desktopRecognitionKeepsTheSelectedModeAcrossWindowChanges() {
        Scenes s;s.c.streamedCapture=true;
        s.c.desktopRecognitionMode="local";
        QJsonObject environment{{"executable","OKWW-DualPC-Native-Dev.exe"}};
        s.c.desktopEnvironment=[&]{return environment;};
        s.c.refresh();QVERIFY(s.c.localDesktopGame);
        environment={{"executable","Client-Win64-Shipping.exe"}};
        s.c.refresh();QVERIFY(s.c.localDesktopGame);
        environment={{"executable","Moonlight.exe"}};
        s.c.refresh();QVERIFY(s.c.localDesktopGame);
        s.c.desktopRecognitionMode="remote";
        s.c.refresh();QVERIFY(!s.c.localDesktopGame);
        environment={{"executable","OKWW-DualPC-Native-Dev.exe"}};
        s.c.refresh();QVERIFY(!s.c.localDesktopGame);
        environment={{"executable","Client-Win64-Shipping.exe"}};
        s.c.refresh();QVERIFY(!s.c.localDesktopGame);
        s.c.streamedCapture=false;
        environment={{"executable","Moonlight.exe"}};
        s.c.refresh();QVERIFY(!s.c.localDesktopGame);
        QVERIFY(!s.c.streamedImage());
    }
    void remoteCompletionOverridesALingeringTarget() {
        for(bool tolerance:{false,true}) {
        Scenes s; s.c.streamedCapture=true; s.c.task="AutoCombatTask";
        s.profile.set("Cloud Game","Compressed Image Tolerance",tolerance);
        s.frame("fight",{"has_target","char_2_text","char_3_text"});s.show("fight");
        CombatSession combat(s.c,s.root,s.directory.path());
        QVERIFY(combat.active());
        combat.combatEndCondition=[] { return true; };
        s.c.refresh(); QVERIFY(!combat.active());
        QVERIFY(!s.c.state->inCombat); QVERIFY(s.input.idle());
        }
    }
    void displacedRemoteTargetNeverOpensTheExitMenu() {
        for(bool tolerance:{false,true}) {
        Scenes s; s.c.streamedCapture=true;
        s.profile.set("Cloud Game","Compressed Image Tolerance",tolerance);
        const auto box=s.templates.box("has_target",s.size);
        auto pattern=s.templates.pattern("has_target",s.size);
        if(pattern.channels()==1) cv::cvtColor(pattern,pattern,cv::COLOR_GRAY2BGR);
        pattern.copyTo(s.frames["world"](cv::Rect(box.x(),box.y()-box.height()/3,pattern.cols,pattern.rows)));
        s.show("world");
        CombatVision vision(s.c,s.root+"/native/resources/characters.json");
        const auto target=vision.targetObservation(false,true);
        QVERIFY(target.matched && target.locked && target.extended);
        CombatSession combat(s.c,s.root,s.directory.path());
        QVERIFY(combat.targetLocked()); QVERIFY(s.events.isEmpty()); QCOMPARE(s.clock.time,0.);
        }
    }
    void remoteLoadingWaitDoesNotPressEscape() {
        Scenes s; s.c.streamedCapture=true; s.show("blank");
        s.clock.tick=[&] { if(s.clock.time>=.4) s.scene="realm"; };
        Navigation nav(s.c); QVERIFY(nav.waitTeam(3,true,true));
        QVERIFY(s.events.isEmpty()); QVERIFY(s.clock.time>=.4);
    }
    void remoteRecognizedMenuCanStillBeClosed() {
        Scenes s; s.c.streamedCapture=true; s.profile.set("Monthly Card Config","Check Monthly Card",false);
        s.frame("book",{"gray_book_all_monsters"});s.show("book");
        s.action=[&](const auto &event) { if(s.keyUp(event,Input::keyCode("esc")))s.scene="world"; };
        Navigation nav(s.c); nav.ensureMain(5,true);
        QVERIFY(s.c.inTeam());
        QCOMPARE(std::count_if(s.events.begin(),s.events.end(),[&](const auto &e){
            return s.keyUp(e,Input::keyCode("esc"));}),1);
    }
    void remoteExitRequiresTheWorldIconToReturn() {
        Scenes s; s.c.streamedCapture=true;
        s.frame("unknown-location",{"char_2_text","char_3_text"});s.show("unknown-location");
        s.clock.tick=[&] {if(s.clock.time>=4.4)s.scene="world";};
        Navigation nav(s.c);nav.exitRealm(2);
        QVERIFY(s.clock.time>=4.4);QVERIFY(nav.inWorld());
    }
    void freshRemoteEchoEntryDoesNotRunExitInteractions() {
        using O=rust::WorkflowOp;
        rust::workflowRun(rust::WorkflowMethod::EchoInteractions,{},[](O op,const double *,double *out) {
            if(op==O::DesktopCapture || op==O::EchoJustEntered) out[0]=1;
            else fail("Fresh entry unexpectedly requested action "+QString::number(int(op)));
        });
    }
    void remotePartyRecognizesEveryActiveSlot_data() {
        QTest::addColumn<int>("active");
        for(int i=0;i<3;++i) QTest::newRow(qPrintable(QString::number(i+1)))<<i;
    }
    void remotePartyRecognizesEveryActiveSlot() {
        QFETCH(int,active);
        Scenes s;
        s.c.streamedCapture=true;
        QStringList markers;
        for(int i=0;i<3;++i) if(i!=active) markers.append(QString("char_%1_text").arg(i+1));
        s.frame("fight",markers);
        cv::Mat small; cv::resize(s.frames["fight"],small,{960,540},0,0,cv::INTER_AREA);
        std::vector<uchar> encoded; cv::imencode(".jpg",small,encoded,{cv::IMWRITE_JPEG_QUALITY,35});
        cv::resize(cv::imdecode(encoded,cv::IMREAD_COLOR),s.frames["compressed"],cv::Size(s.size.width(),s.size.height()));
        s.show("compressed");
        const auto hud=s.c.party();
        QVERIFY(hud.visible); QCOMPARE(hud.current,active); QCOMPARE(hud.size,3);
        QVERIFY(s.events.isEmpty());
    }
    void remotePartialHudNeverShrinksOrGuessesATrio() {
        Scenes s;
        s.c.streamedCapture=true;
        s.frame("complete",{"char_2_text","char_3_text"});
        s.show("complete"); QCOMPARE(s.c.party().size,3);
        for(int marker=1;marker<=3;++marker) {
            s.frame("partial",{QString("char_%1_text").arg(marker)});
            s.show("partial");
            const auto hud=s.c.party();
            QVERIFY(hud.visible); QCOMPARE(hud.current,-1); QCOMPARE(hud.size,3);
            s.clock.time+=2.; // Missing evidence is never a reason to shrink a live trio.
        }
        s.show("blank"); QVERIFY(!s.c.party().visible);
        s.frame("duo",{"char_1_text"});s.show("duo");
        QCOMPARE(s.c.party().size,2); QCOMPARE(s.c.party().current,1);
        QVERIFY(s.events.isEmpty());
    }
    void remoteBattleLossHasABoundedHoldAndHonorsCompletion() {
        for(bool remote:{false,true}) {
            Scenes s;
            s.c.streamedCapture=remote;
            s.frame("fight",{"has_target","char_2_text","char_3_text"});
            s.frame("lost",{"no_target","char_2_text","char_3_text"});
            s.c.task="AutoCombatTask";s.show("fight");
            CombatSession combat(s.c,s.root,s.directory.path());
            QVERIFY(combat.active());s.c.refresh();QVERIFY(combat.active());
            s.clock.time+=.2;s.show("lost");
            if(remote) {
                QVERIFY(combat.active());
                s.clock.time+=.3;s.c.refresh();QVERIFY(combat.active());
                combat.combatEndCondition=[] { return true; };
                s.c.refresh();QVERIFY(!combat.active());
            } else QVERIFY(!combat.active());
        }
        Scenes s;s.c.streamedCapture=true;
        s.frame("fight",{"has_target","char_2_text","char_3_text"});
        s.frame("lost",{"no_target","char_2_text","char_3_text"});
        s.c.task="AutoCombatTask";s.show("fight");
        CombatSession combat(s.c,s.root,s.directory.path());
        QVERIFY(combat.active());s.c.refresh();QVERIFY(combat.active());
        s.clock.time+=1.1;s.show("lost");QVERIFY(!combat.active());
    }
    void ambiguousRemoteActorWaitsBeforePerforming_data() {
        QTest::addColumn<bool>("restores");
        QTest::newRow("restored")<<true; QTest::newRow("still-unknown")<<false;
    }
    void ambiguousRemoteActorWaitsBeforePerforming() {
        QFETCH(bool,restores);
        using O=rust::SessionOp;
        bool restored=false;int released=0,performed=0;
        QVector<int> selected;
        const auto run=[&] {
            rust::sessionRun(rust::SessionMethod::PerformCurrent,{},[&](O op,const double *a,double *out,const std::exception_ptr &) {
                switch(op) {
                case O::ReadHud:out[0]=1;out[1]=3;out[2]=restored?0:-1;break;
                case O::StreamedImage:out[0]=1;break;
                case O::ReleaseInput:++released;break;
                case O::WaitCurrentRestore:restored=restores;out[0]=restores;break;
                case O::PartySize:out[0]=3;break;
                case O::MemberIndex:out[0]=a[0];break;
                case O::SetMemberCurrent:if(a[1]!=0)selected.append(int(a[0]));break;
                case O::CurrentExists:out[0]=restored;break;
                case O::Now:out[0]=1;break;
                case O::MacroExists:out[0]=0;break;
                case O::ActorPerform:QVERIFY(restored);++performed;break;
                case O::SetActorPerform:case O::PublishParty:break;
                case O::Throw:throw CombatInterrupted("unknown actor");
                default:fail("Unexpected remote actor operation "+QString::number(int(op)));
                }
            });
        };
        if(restores) {run();QCOMPARE(performed,1);QCOMPARE(selected,QVector<int>{0});}
        else {QVERIFY_EXCEPTION_THROWN(run(),CombatInterrupted);QCOMPARE(performed,0);}
        QCOMPARE(released,1);
    }
    void remoteCompressionKeepsPartyAndTargetRecognition_data() {
        QTest::addColumn<int>("quality");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("locked");
        QTest::newRow("clear")<<95<<1080<<true;
        QTest::newRow("remote-720p")<<45<<720<<true;
        QTest::newRow("remote-540p")<<35<<540<<true;
        QTest::newRow("empty-720p")<<45<<720<<false;
        QTest::newRow("empty-540p")<<35<<540<<false;
    }
    void remoteSwitchWaitsForTwoFreshFramesWithoutClicking() {
        using O = rust::SessionOp;
        double now = 1.;
        int frame = 0, taps = 0, attacks = 0, committedAt = -1;
        const std::array args{1., 0.};
        rust::sessionRun(rust::SessionMethod::SwitchNext, args,
            [&](O op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case O::DesktopCapture: case O::StreamedImage: out[0] = 1.; break;
                case O::Now: out[0] = now; break;
                case O::PartySize: out[0] = 3.; break;
                case O::ChooseDecision: case O::TargetIndex: out[0] = 1.; break;
                case O::SwitchFrameSequence: out[0] = frame >= 5 ? 4 : frame; break;
                case O::ReadHud:
                    out[0] = 1.; out[1] = 3.;
                    out[2] = frame <= 1 ? 0 : frame == 2 || frame == 4 ? 1 : frame == 3 ? -1 : 1;
                    break;
                case O::TapTargetIndex: ++taps; QCOMPARE(a[0], .05); break;
                case O::ClickDefault: ++attacks; break;
                case O::NextFrame: ++frame; now += .034; break;
                case O::Sleep: now += a[0]; break;
                case O::SetTargetCurrent: committedAt = frame; break;
                case O::Throw: fail("remote switch did not settle");
                default: break;
                }
                // Keep the first two copies of the final target observation at
                // the same sequence, then release one distinctly new frame.
                if (op == O::SwitchFrameSequence && frame >= 7) out[0] = 5.;
            });
        QCOMPARE(committedAt, 7);
        QCOMPARE(taps, 1);
        QCOMPARE(attacks, 0);
    }
    void switchTargetFallingDuringRotationUsesCurrentCharacter() {
        using O = rust::SessionOp;
        double now = 1.;
        int frame = 0, choices = 0, taps = 0, attacks = 0;
        const std::array args{1., 0.};
        rust::sessionRun(rust::SessionMethod::SwitchNext, args,
            [&](O op, const double *a, double *out, const std::exception_ptr &) {
                switch (op) {
                case O::Now: out[0] = now; break;
                case O::PartySize: out[0] = 2.; break;
                case O::ChooseDecision: out[0] = ++choices == 1 ? 0. : 1.; break;
                case O::DecisionMatchesPrevious: out[0] = choices > 1; break;
                case O::PreviousIndex: out[0] = 1.; break;
                case O::ReadHud: out[0] = 1.; out[1] = 2.; out[2] = 1.; break;
                case O::TargetDowned: out[0] = frame > 0; break;
                case O::TapTargetIndex: ++taps; break;
                case O::PreviousNormalAttack: ++attacks; QCOMPARE(a[0], .2); break;
                case O::NextFrame: ++frame; now += .03; break;
                case O::Sleep: now += a[0]; break;
                case O::Throw: QFAIL("a confirmed downed target must not exhaust switch timeout"); break;
                default: break;
                }
            });
        QCOMPARE(choices, 2);
        QCOMPARE(taps, 1);
        QCOMPARE(attacks, 1);
    }
    void towerDownedPortraitReplay() {
        const auto replay = qEnvironmentVariable("OKWW_TOWER_DOWNED_REPLAY");
        if (replay.isEmpty())
            QSKIP("Set OKWW_TOWER_DOWNED_REPLAY to the folder containing the recorded tower frames");
        Scenes s;
        CombatVision vision(s.c, s.root + "/native/resources/characters.json");
        for (const auto &[capture, downed] : {std::pair{"dec01-beta104-tower-active1423", false},
                                             std::pair{"dec01-beta104-tower-combat-finished", true}}) {
            const auto frame = readImage(replay + '/' + capture + "/capture-frame.png");
            QVERIFY(!frame.empty());
            s.c.frame = frame;
            ++s.c.frameVersion;
            const auto hud = vision.party();
            QVERIFY(hud.visible);
            QCOMPARE(hud.size, 2);
            if (downed)
                QCOMPARE(hud.current, 1);
            QCOMPARE(vision.downedMember(0, "char_danjin"), downed);
            QVERIFY(!vision.downedMember(1, "char_verina"));
            QVERIFY(!vision.downedMember(2, "char_danjin"));
            QVERIFY(!vision.downedMember(0, "char_chisa"));
        }
    }
    void remoteCompressionKeepsPartyAndTargetRecognition() {
        QFETCH(int,quality); QFETCH(int,height);
        QFETCH(bool,locked);
        Scenes s;
        s.frame("fight",{locked?"has_target":"no_target","char_2_text","char_3_text"});
        auto image=s.frames["fight"];
        cv::Mat small,compressed;
        cv::resize(image,small,{height*16/9,height},0,0,cv::INTER_AREA);
        std::vector<uchar> encoded;
        cv::imencode(".jpg",small,encoded,{cv::IMWRITE_JPEG_QUALITY,quality});
        compressed=cv::imdecode(encoded,cv::IMREAD_COLOR);
        cv::resize(compressed,compressed,image.size(),0,0,cv::INTER_LINEAR);
        compressed.convertTo(compressed,-1,.82,8);
        s.frames["remote"]=compressed;
        s.show("remote");
        const auto hud=s.c.party();
        QVERIFY(hud.visible); QCOMPARE(hud.current,0); QCOMPARE(hud.size,3);
        CombatVision vision(s.c,s.root+"/native/resources/characters.json");
        QVERIFY2(vision.hasTarget()==locked,qPrintable(QString::fromUtf8(QJsonDocument(vision.targetEvidence()).toJson())));
        s.show("blank");
        QVERIFY(!s.c.party().visible);
        QVERIFY(!vision.hasTarget());
        QVERIFY(s.events.isEmpty());
    }
    void cooldownCountersSurviveDimmingAndTemporaryOcrLoss() {
        Scenes s;
        s.words["world"]={s.word("12,3",.83,.89,.02),s.word("8",.93,.89,.02),
                           s.word("2",.83,.86,.01,.01)};
        s.show("world");
        CombatVision vision(s.c,s.root+"/native/resources/characters.json");
        FreezeTimeline timeline;
        vision.refreshCooldowns(0);
        QCOMPARE(vision.cooldown(Skill::Resonance,0,timeline,0),12.3);
        QCOMPARE(vision.cooldown(Skill::Liberation,0,timeline,0),8.);
        s.words["world"]={}; s.clock.time=1; s.c.refresh();
        vision.refreshCooldowns(0);
        QVERIFY(std::abs(vision.cooldown(Skill::Liberation,0,timeline,1)-7.)<.001);
        s.scaledText=[&](const cv::Mat &,QRect) {return QVector<TextLine>{{"6.4",{100,80,30,20},.9}};};
        s.clock.time=2; s.c.refresh(); vision.refreshCooldowns(0);
        QCOMPARE(vision.cooldown(Skill::Resonance,0,timeline,2),6.4);
        vision.reset();
        QCOMPARE(vision.cooldown(Skill::Liberation,0,timeline,2),0.);
    }
    void rewardModeChoosesTheCorrectButtonAndDoesNotExceedQuota_data() {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("available");
        QTest::addColumn<int>("remaining"); QTest::addColumn<int>("expected");
        QTest::newRow("double")<<QString("Prefer Double")<<240<<120<<120;
        QTest::newRow("single-selected")<<QString("Single")<<240<<120<<60;
        QTest::newRow("last-one")<<QString("Prefer Double")<<240<<60<<60;
        QTest::newRow("not-enough-for-double")<<QString("Prefer Double")<<60<<120<<60;
    }
    void rewardModeChoosesTheCorrectButtonAndDoesNotExceedQuota() {
        QFETCH(QString,mode); QFETCH(int,available); QFETCH(int,remaining); QFETCH(int,expected);
        Scenes s;
        s.c.task="TacetTask2"; s.c.taskOverrides={{"Reward Claim Mode",mode}};
        s.frame("claim",{"claim_stamina_sign","cancel_button_hcenter_vcenter","confirm_btn_hcenter_vcenter"});
        s.frame("world",{});
        s.words["claim"]={s.word(QString("%1/240").arg(available),.7,.03)};
        // Spend confirmation now requires a receipt or a balance change. The
        // offline world scene has no stamina counters, so give it a receipt.
        s.words["world"]={s.word("获得物品",.5,.25),s.word("点击空白处关闭",.45,.85)};
        const auto wanted=s.templates.box(expected==120?"confirm_btn_hcenter_vcenter":"cancel_button_hcenter_vcenter",s.size).center();
        int claims=0;
        s.action=[&](auto event) {
            if (s.leftUp(event)) {
                QVERIFY((s.pointer-wanted).manhattanLength()<5);
                ++claims; s.scene="world";
            }
        };
        s.show("claim");
        auto result=claimStamina(s.c,60,remaining,true);
        QCOMPARE(result.used,expected); QCOMPARE(claims,1);
        QVERIFY(result.used<=remaining);
    }
    void combatCanStartFromEnemyHealthWhenTheLockMarkerIsMissing() {
        Scenes s;
        s.frame("bar-only", {"char_2_text", "char_3_text"});
        cv::rectangle(s.frames["bar-only"],cv::Rect(500,220,160,6),cv::Scalar(65,70,200),cv::FILLED);
        s.c.task="AutoCombatTask";
        s.show("bar-only");
        CombatSession combat(s.c,s.root,s.directory.path());
        combat.targetEnemyTimeout=.4;
        QVERIFY(combat.active());
        QVERIFY(s.c.state->inCombat);
        QVERIFY(s.input.idle());
    }
    void remoteSystemDialogIsDismissedAndCombatResumesWithoutRetryingTheTask() {
        Scenes s;
        s.frame("fight", {"has_target", "char_2_text", "char_3_text"});
        s.words["fight"]={s.word("Windows将根据所输入的名称打开相应程序",.03,.8,.28),
                          s.word("打开(O)：",.02,.86),s.word("浏览(B)",.16,.93)};
        s.c.task="AutoCombatTask"; s.show("fight");
        CombatSession combat(s.c,s.root,s.directory.path());
        QVERIFY(combat.active());
        s.clock.time=2;
        int escapes=0;
        s.action=[&](auto event) {
            if(s.keyUp(event,Input::keyCode("esc"))) { ++escapes; s.words["fight"]={}; }
        };
        combat.refreshObservation();
        QCOMPARE(escapes,1);
        QVERIFY(combat.active());
        QVERIFY(s.c.state->inCombat);
        QVERIFY(s.input.idle());
        for(auto event:s.events) {
            if(event["op"]=="key") QCOMPARE(event["code"].toInt(),Input::keyCode("esc"));
            else QCOMPARE(event["op"].toString(),QString("release"));
        }
        QVERIFY(!systemRunDialogConfirmed(s.words["fight"]));
    }
    void combatWaitsForTransientHiddenHudWithoutInputsOrEndCallbacks() {
        Scenes s;
        s.frame("fight", {"has_target", "char_2_text", "char_3_text"});
        s.c.task="AutoCombatTask";
        s.show("fight");
        CombatSession combat(s.c,s.root,s.directory.path());
        QVERIFY(combat.active());
        s.show("blank");
        s.clock.tick=[&] { if(s.clock.time>=.5) s.scene="fight"; };
        QVERIFY(combat.active());
        QVERIFY(s.c.state->inCombat);
        QVERIFY(s.clock.time>=.5 && s.clock.time<2);
        for(auto event:s.events) QCOMPARE(event["op"].toString(),QString("release"));
    }
    void shiftedHudNumbersAndHighlightedEnemyBarRemainRecognizable() {
        Scenes s;
        auto image=s.frames["blank"].clone();
        for(const auto &name:{"char_1_text","char_2_text"}) {
            auto box=s.templates.box(name,s.size);
            auto pattern=s.templates.pattern(name,s.size);
            if(pattern.channels()==1) cv::cvtColor(pattern,pattern,cv::COLOR_GRAY2BGR);
            pattern.copyTo(image(cv::Rect(box.x(),box.y()+9,pattern.cols,pattern.rows)));
        }
        const cv::Rect bar(870,239,306,16);
        cv::rectangle(image,bar,cv::Scalar(100,140,245),cv::FILLED);
        for(int x=900;x<1160;x+=45) cv::rectangle(image,cv::Rect(x,241,5,10),cv::Scalar(250,250,250),cv::FILLED);
        s.frames["shifted-hud"]=image;
        s.words["shifted-hud"]={s.word("Lv.",.53,.19,.03),s.word("88",.562,.19,.025)};
        s.show("shifted-hud");
        auto hud=s.c.party();
        QVERIFY(hud.visible); QCOMPARE(hud.current,2); QCOMPARE(hud.size,3);
        CombatVision vision(s.c,s.root+"/native/resources/characters.json");
        QVERIFY(vision.shiftedHealthBar());
        s.words["shifted-hud"]={};
        QVERIFY(!vision.shiftedHealthBar()); // Red UI alone is never combat evidence.
    }
    void displacedEmptyTargetDoesNotPressEscapeDuringCombat() {
        Scenes s;
        const auto box=s.templates.box("has_target",s.size);
        auto pattern=s.templates.pattern("no_target",s.size);
        if (pattern.channels()==1) cv::cvtColor(pattern,pattern,cv::COLOR_GRAY2BGR);
        const cv::Rect at(box.x(), box.y()-box.height()/3, pattern.cols, pattern.rows);
        pattern.copyTo(s.frames["world"](at));
        s.show("world");
        CombatVision vision(s.c,s.root+"/native/resources/characters.json");
        const auto observation=vision.targetObservation(false,true);
        QVERIFY(observation.matched);
        QVERIFY(!observation.locked);
        QVERIFY(observation.extended);
        CombatSession combat(s.c,s.root,s.directory.path());
        QVERIFY(!combat.targetLocked());
        QVERIFY(s.events.isEmpty());
        QCOMPARE(s.clock.time,0.);
    }
    void combatReacquisitionAcceptsHealthReturningWithoutALockMarker() {
        Scenes s;
        s.frame("locked", {"has_target", "char_2_text", "char_3_text"});
        s.frame("bar", {"char_2_text", "char_3_text"});
        cv::rectangle(s.frames["bar"], cv::Rect(500,220,160,6), cv::Scalar(65,70,200), cv::FILLED);
        s.c.task = "AutoCombatTask";
        s.show("locked");
        CombatSession combat(s.c,s.root,s.directory.path());
        combat.targetEnemyTimeout = .4;
        QVERIFY(combat.active());
        s.show("world");
        s.action = [&](auto e) {
            if (e["op"] == "button" && e["name"] == "middle" && !e["down"].toBool()) s.scene = "bar";
        };
        QVERIFY(combat.active());
        QCOMPARE(s.scene,QString("bar"));
        QVERIFY(s.c.state->inCombat);
        QVERIFY(s.input.idle());
    }
    void localCombatSurvivesBriefHudSignalLossAndStopsWhenEvidenceExpires_data() {
        QTest::addColumn<bool>("autoTarget");
        QTest::newRow("relock-enabled") << true;
        QTest::newRow("manual-lock") << false;
    }
    void localCombatSurvivesBriefHudSignalLossAndStopsWhenEvidenceExpires() {
        QFETCH(bool, autoTarget);
        Scenes s;
        s.c.streamedCapture = true;
        s.c.observeDesktopImage({{"executable", "Client-Win64-Shipping.exe"}});
        QVERIFY(s.c.localDesktopGame);
        s.clock.minimumStep = .025;
        s.c.task = "AutoCombatTask";
        s.profile.set("AutoCombatTask", "Auto Target", autoTarget);
        s.frame("lock", {"has_target", "char_2_text", "char_3_text"});
        s.frame("bar", {"char_2_text", "char_3_text"});
        cv::rectangle(s.frames["bar"], {500, 220, 160, 6}, cv::Scalar(65, 70, 200), cv::FILLED);
        s.show("lock");
        CombatSession combat(s.c, s.root, s.directory.path());
        QVERIFY(combat.active());
        s.clock.time = .25;
        s.show("world");
        QVERIFY(combat.active());
        QCOMPARE(s.clock.time, .25);
        QVERIFY(s.events.isEmpty());
        s.clock.time = .65;
        s.show("bar");
        QVERIFY(combat.active());
        QVERIFY(s.events.isEmpty());
        s.clock.time = 1.1;
        s.show("world");
        QVERIFY(combat.active()); // The health-only frame refreshed the recovery window.
        s.clock.time = 1.5;
        QVERIFY(!combat.active()); // The same absent frame must not renew the window.
        QVERIFY(!s.c.state->inCombat);
        QVERIFY(s.input.idle());
        const auto attempts = std::count_if(s.events.begin(), s.events.end(), [](const auto &event) {
            return event["op"] == "button" && event["name"] == "middle" && !event["down"].toBool();
        });
        if (autoTarget)
            QVERIFY(attempts > 0 && attempts <= 4);
        else
            QCOMPARE(attempts, 0);
        QVERIFY(s.clock.time < 2.45);
    }
    void localAutoCombatKeepsConfirmedLowBossHealthOnlyAfterEngaging() {
        Scenes s;
        s.c.streamedCapture = true;
        s.c.observeDesktopImage({{"executable", "Client-Win64-Shipping.exe"}});
        QVERIFY(s.c.localDesktopGame);
        s.c.task = "AutoCombatTask";
        s.frame("lock", {"has_target", "char_2_text", "char_3_text"});
        s.frame("low", {"char_2_text", "char_3_text"});
        cv::rectangle(s.frames["low"], {680, 56, 7, 10}, cv::Scalar(60, 175, 234), cv::FILLED);
        s.words["low"] = {s.word("Lv. 90 Boss", .44, .014, .12, .025)};
        s.show("low");
        CombatSession combat(s.c, s.root, s.directory.path());
        QVERIFY(!combat.active());
        QVERIFY(s.events.isEmpty());
        s.show("lock");
        QVERIFY(combat.active());
        s.clock.time = 1.1;
        s.show("low");
        QVERIFY(combat.active());
        QVERIFY(s.events.isEmpty());
    }
    void dailyRecoversStaminaFromScrolledPanelAndClosesEveryRewardPopover_data() {
        QTest::addColumn<bool>("fullscreenReward");
        QTest::newRow("inline-item-popover") << false;
        QTest::newRow("fullscreen-reward") << true;
    }
    void dailyRecoversStaminaFromScrolledPanelAndClosesEveryRewardPopover() {
        QFETCH(bool, fullscreenReward);
        Scenes s;
        s.frame("top", {"gray_book_quest"}); s.frame("bottom", {"gray_book_quest"}); s.frame("reward", {});
        const QVector<TextLine> header{s.word("活跃度", .15, .12), s.word("活跃度", .195, .91),
            s.word("40", .195, .843, .035)};
        s.words["top"] = header; s.words["top"].append(s.word("0/180", .24, .4));
        s.words["bottom"] = header; s.words["bottom"].append(s.word("获得任意1个声骸 0/1", .24, .6, .4));
        s.words["reward"] = {s.word("获得", .46, .23), s.word("点击空白处继续", .42, .87, .2)};
        s.profile.set("DailyTask2", "Farm Nightmare Nest for Daily Echo", false);
        bool popover = false;
        int topScrolls = 0, downScrolls = 0, dismissals = 0;
        QVector<int> claimed;
        QStringList stamina;
        s.c.info = [&](QString key, QString value) {
            if (key == "每日体力进度") stamina.append(value);
            if (key == "当前任务" && value == "补做体力目标") throw Cancelled();
        };
        s.action = [&](auto event) {
            if (s.keyUp(event, Input::keyCode("f2"))) s.scene = "bottom";
            if (s.keyUp(event, Input::keyCode("esc"))) s.scene = "world";
            if (event["op"] == "wheel") {
                if (event["steps"].toInt() > 0) { ++topScrolls; s.scene = "top"; }
                else { ++downScrolls; s.scene = "bottom"; }
            }
            if (!s.leftUp(event)) return;
            if (popover) { popover = false; ++dismissals; return; }
            if (s.scene == "reward") { s.scene = "top"; ++dismissals; return; }
            if (s.scene != "top" && s.scene != "bottom") return;
            for (int tier = 1; tier <= 2; ++tier) {
                if ((s.pointer - gamePoint(s.size, .392 + (tier - 1) * .1335, .889)).manhattanLength() >= 8) continue;
                claimed.append(tier * 20);
                if (fullscreenReward) s.scene = "reward";
                else popover = true;
            }
        };
        s.show("world");
        CombatSession combat(s.c, s.root, s.directory.path());
        EchoDetector detector(s.root + "/assets/echo_model/echo.onnx");
        QVERIFY_THROWS_EXCEPTION(Cancelled, Daily(s.c, combat, detector, s.root, s.directory.path()).run(true));
        // 40 points selects the second milestone; one click claims that tier
        // and all lower rewards in the current game UI.
        QCOMPARE(claimed, QVector<int>({40}));
        QCOMPARE(dismissals, 1);
        QCOMPARE(topScrolls, 1);
        QCOMPARE(downScrolls, 0);
        QVERIFY(!stamina.isEmpty());
        QVERIFY(std::all_of(stamina.begin(), stamina.end(), [](const QString &value) { return value == "0/180"; }));
        QVERIFY(!popover);
        QVERIFY(!QFile::exists(s.directory.path() + "/configs-dualpc/DailyStaminaUsage.json"));
    }
    void guidebookRejectsWorldHudEvenIfASidebarIconMatches_data() {
        QTest::addColumn<bool>("reuse");
        QTest::newRow("normal") << false;
        QTest::newRow("reuse") << true;
    }
    void guidebookRejectsWorldHudEvenIfASidebarIconMatches() {
        QFETCH(bool,reuse);
        Scenes s;
        s.frame("world", {"world_earth_icon", "char_2_text", "char_3_text", "gray_book_quest"});
        s.profile.set("Task Recovery", "Resume Interrupted Tasks", false);
        int sidebarClicks = 0;
        s.action = [&](auto event) {
            if (s.leftUp(event) && s.pointer.x() < s.size.width() * .1) ++sidebarClicks;
        };
        s.show("world");
        QVERIFY_THROWS_EXCEPTION(NavigationFailure, Navigation(s.c).openBook("gray_book_quest",reuse));
        QCOMPARE(sidebarClicks, 0);
        QCOMPARE(s.scene, QString("world"));
        QVERIFY(s.clock.time < 15);
    }
    void remoteGuideRecognizesMinimapIconsBelowAWindowBorder() {
        Scenes s;
        s.c.streamedCapture = true;
        const auto shiftIcon = [&](const QString &scene, const QString &feature) {
            auto &frame = s.frames[scene];
            const auto box = s.templates.box(feature, s.size);
            const cv::Rect original(box.x(), box.y(), box.width(), box.height());
            const auto icon = frame(original).clone();
            frame(original).setTo(cv::Scalar(17, 23, 31));
            icon.copyTo(frame(original + cv::Point(0, 24)));
        };
        shiftIcon("realm", "illusive_realm_exit");
        shiftIcon("world", "world_earth_icon");
        Navigation navigation(s.c);
        s.show("realm");
        QVERIFY(navigation.inRealm());
        QVERIFY(!navigation.inWorld());
        s.show("world");
        QVERIFY(navigation.inWorld());
        QVERIFY(!navigation.inRealm());
        s.c.localDesktopGame = true;
        QVERIFY(!navigation.inWorld());
    }
    void beginningANewTaskLeavesOnlyAnExplicitlyFailedChallenge() {
        Scenes s;
        s.c.streamedCapture = true;
        s.c.state->loggedIn = true;
        s.profile.set("Task Recovery", "Resume Interrupted Tasks", false);
        s.frame("result", {});
        const auto exit = s.word("退出副本", .34, .84, .065);
        s.words["result"] = {s.word("挑战成功", .44, .28, .12), exit};
        s.action = [&](const QJsonObject &event) {
            if (s.leftUp(event) && (s.pointer - exit.center().toPoint()).manhattanLength() < 12)
                s.scene = "world";
        };
        s.show("result");
        QVERIFY_THROWS_EXCEPTION(NavigationFailure, Navigation(s.c).ensureMain(2., true));
        QCOMPARE(s.clicks(), 0);
        s.words["result"][0].text = "挑战失败";
        Navigation(s.c).ensureMain(4., true);
        QCOMPARE(s.clicks(), 1);
        QCOMPARE(s.scene, QString("world"));
    }
    void shieldedBossNeedsAlignedGaugesAndAnEnemyLevel() {
        Scenes s;
        s.frame("boss", {});
        auto &frame = s.frames["boss"];
        cv::rectangle(frame, cv::Rect(678, 56, 400, 10), cv::Scalar(8, 231, 249), cv::FILLED);
        cv::rectangle(frame, cv::Rect(678, 77, 266, 6), cv::Scalar(250, 250, 250), cv::FILLED);
        s.show("boss");
        CombatVision vision(s.c, s.root + "/native/resources/characters.json");
        QVERIFY(!vision.shieldedBossHealth());
        s.words["boss"] = {s.word("Lv.90 千傀重楼·渊底遗音", .417, .018, .17, .024)};
        QVERIFY(vision.shieldedBossHealth());
        frame(cv::Rect(678, 77, 266, 6)).setTo(cv::Scalar(17, 23, 31));
        QVERIFY(!vision.shieldedBossHealth());
        auto shield = s.templates.pattern("boss_break_shield", s.size);
        if (shield.channels() == 1) cv::cvtColor(shield, shield, cv::COLOR_GRAY2BGR);
        const auto box = s.templates.box("boss_break_shield", s.size);
        shield.copyTo(frame(cv::Rect(box.x(), box.y(), box.width(), box.height())));
        s.show("boss");
        QVERIFY(vision.shieldedBossHealth());
        s.words["boss"].clear();
        QVERIFY(!vision.shieldedBossHealth());
    }
    void replaysCapturedShortGoldBossHealthAndVictory() {
        const auto alive = qEnvironmentVariable("OKWW_SHORT_GOLD_BOSS_REPLAY");
        const auto victory = qEnvironmentVariable("OKWW_BOSS_VICTORY_REPLAY");
        const auto models = qEnvironmentVariable("OKWW_REPLAY_OCR_MODELS");
        if (alive.isEmpty() || victory.isEmpty() || models.isEmpty())
            QSKIP("Set the captured live and finished boss frames and OCR model directory");
        Scenes s;
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        s.frames["alive"] = readImage(alive);
        s.frames["victory"] = readImage(victory);
        QVERIFY(!s.frames["alive"].empty());
        QVERIFY(!s.frames["victory"].empty());
        Ocr ocr(models);
        s.textOverride = [&](QRect area, QVector<TextLine>) {
            return ocr.read(s.frames[s.scene], area, .65);
        };
        CombatVision vision(s.c, s.root + "/native/resources/characters.json");
        s.show("alive");
        QVERIFY(!vision.healthBar(true));
        QVERIFY(!vision.lowBossHealth());
        QVERIFY(vision.shieldedBossHealth());
        QVERIFY(domainCombatObjective(s.c));
        QVERIFY(!domainRewardObjective(s.c));
        s.show("victory");
        QVERIFY(!vision.shieldedBossHealth());
        QVERIFY(!domainCombatObjective(s.c));
        QVERIFY(domainRewardObjective(s.c));
        QVERIFY(s.events.isEmpty());
    }
    void finishedBossChoosesTheRightExitButton() {
        Scenes s;
        s.frame("dialog", {});
        const auto heading = s.word("确认离开", .46, .46, .07, .04);
        const auto retry = s.word("重新挑战", .30, .61, .07, .04);
        const auto confirm = s.word("确认", .63, .61, .05, .04);
        s.words["dialog"] = {heading, retry, confirm};
        s.action = [&](const QJsonObject &event) {
            if (s.leftUp(event) && confirm.box.contains(s.pointer))
                s.scene = "world";
        };
        s.show("dialog");
        settleBossExitDialog(s.c);
        QCOMPARE(s.clicks(), 1);
        QCOMPARE(s.scene, QStringLiteral("world"));

        s.words["dialog"][0].text = "确认消耗结晶波片";
        s.show("dialog");
        settleBossExitDialog(s.c);
        QCOMPARE(s.clicks(), 1);
        QCOMPARE(s.scene, QStringLiteral("dialog"));
    }
    void replaysCapturedBossExitDialog() {
        const auto sample = qEnvironmentVariable("OKWW_BOSS_EXIT_REPLAY");
        const auto models = qEnvironmentVariable("OKWW_REPLAY_OCR_MODELS");
        if (sample.isEmpty() || models.isEmpty()) QSKIP("Set the 1080p boss-exit replay and OCR model paths");
        Scenes s;
        const auto frame = readImage(sample);
        QVERIFY(!frame.empty());
        QCOMPARE(QSize(frame.cols, frame.rows), s.size);
        s.frames["dialog"] = frame;
        Ocr ocr(models);
        s.textOverride = [&](QRect area, QVector<TextLine> fallback) {
            return s.scene == "dialog" ? ocr.read(frame, area, .65) : fallback;
        };
        s.action = [&](const QJsonObject &event) {
            if (s.leftUp(event) && QRect(1170, 625, 235, 110).contains(s.pointer))
                s.scene = "world";
        };
        s.show("dialog");
        settleBossExitDialog(s.c);
        QCOMPARE(s.clicks(), 1);
        QCOMPARE(s.scene, QStringLiteral("world"));
    }
    void capturedRetryDialogRequiresEvidenceThatTheBossRestarted_data() {
        QTest::addColumn<bool>("acceptSecondClick");
        QTest::addColumn<bool>("cloud");
        QTest::newRow("first-click-missed") << true << false;
        QTest::newRow("all-clicks-missed") << false << false;
        QTest::newRow("cloud-first-click-missed") << true << true;
        QTest::newRow("cloud-all-clicks-missed") << false << true;
    }
    void capturedRetryDialogRequiresEvidenceThatTheBossRestarted() {
        QFETCH(bool, acceptSecondClick);
        QFETCH(bool, cloud);
        const auto sample = qEnvironmentVariable("OKWW_BOSS_EXIT_REPLAY");
        const auto models = qEnvironmentVariable("OKWW_REPLAY_OCR_MODELS");
        if (sample.isEmpty() || models.isEmpty()) QSKIP("Set the recorded restart dialog and OCR model paths");
        Scenes s;
        const auto frame = readImage(sample);
        QVERIFY(!frame.empty());
        QCOMPARE(QSize(frame.cols, frame.rows), s.size);
        s.c.streamedCapture = !cloud;
        s.c.browserCapture = cloud;
        s.c.desktopRecognitionMode = "remote";
        s.frames["dialog"] = frame;
        Ocr ocr(models);
        int loadingReads = 0;
        QVector<QPoint> clicks;
        QString restartConfirmation;
        s.c.info = [&](QString key, QString value) {
            if (key == "再次挑战") restartConfirmation = value;
        };
        s.textOverride = [&](QRect area, QVector<TextLine> fallback) {
            if (s.scene == "dialog") return ocr.read(frame, area, .65);
            if (s.scene == "blank" && ++loadingReads == 2) s.scene = "realm";
            return fallback;
        };
        const QRect retryButton(540, 620, 212, 116);
        s.action = [&](const QJsonObject &event) {
            if (!s.leftUp(event)) return;
            clicks << s.pointer;
            if (acceptSecondClick && clicks.size() == 2 && retryButton.contains(s.pointer)) s.scene = "blank";
        };
        s.show("dialog");
        const auto newEnemy = [&] { return s.scene == "realm"; };
        if (acceptSecondClick) {
            restartBossDomain(s.c, newEnemy);
            QCOMPARE(clicks.size(), 2);
            QVERIFY(restartConfirmation.startsWith("下一轮副本已确认加载完成"));
        } else {
            QVERIFY_THROWS_EXCEPTION(RestartNavigationFailure, restartBossDomain(s.c, newEnemy));
            QCOMPARE(clicks.size(), 3);
            QVERIFY(restartConfirmation.isEmpty());
        }
        for (const auto &point : clicks) QVERIFY(retryButton.contains(point));
        QVERIFY(s.input.idle());
    }
    void recordedTacetChestHandsOffToSingleClaim_data() {
        QTest::addColumn<bool>("streamed");
        QTest::addColumn<QString>("capture");
        QTest::addColumn<QString>("counters");
        QTest::addColumn<int>("expectedCurrent");
        QTest::addColumn<bool>("acknowledgeClaim");
        const QString dxgi = "dec01-beta115-dxgi-tacet-resumed";
        const QString nv12 = "dec01-beta115-nv12-tacet-last-practice";
        const QString dxgiCounters = "dec02-beta119-uu-sixty-verified";
        const QString nv12Counters = "dec01-beta100-card-forgery-stamina-proof";
        QTest::newRow("dxgi") << true << dxgi << dxgiCounters << 60 << true;
        QTest::newRow("nv12") << false << nv12 << nv12Counters << 200 << true;
        QTest::newRow("dxgi-claim-unconfirmed") << true << dxgi << dxgiCounters << 60 << false;
        QTest::newRow("nv12-claim-unconfirmed") << false << nv12 << nv12Counters << 200 << false;
    }
    void recordedTacetChestHandsOffToSingleClaim() {
        QFETCH(bool, streamed);
        QFETCH(QString, capture);
        QFETCH(QString, counters);
        QFETCH(int, expectedCurrent);
        QFETCH(bool, acknowledgeClaim);
        const auto directory = qEnvironmentVariable("OKWW_TACET_FINISH_REPLAY");
        const auto models = qEnvironmentVariable("OKWW_REPLAY_OCR_MODELS");
        if (directory.isEmpty() || models.isEmpty()) QSKIP("Set the recorded Tacet finish and OCR model paths");
        Scenes s;
        s.c.streamedCapture = streamed;
        s.c.desktopRecognitionMode = "remote";
        s.c.task = "TacetTask";
        s.profile.set("TacetTask", "Reward Claim Mode", "Single");
        for (const auto &name : {"combat-objective", "treasure-before-claim", "world-after-exit"}) {
            const auto frame = readImage(directory + '/' + capture + '/' + name + ".png");
            QVERIFY2(!frame.empty(), name);
            QCOMPARE(QSize(frame.cols, frame.rows), s.size);
            s.frames[name] = frame;
        }
        s.frame("claim", {"claim_stamina_sign", "cancel_button_hcenter_vcenter", "confirm_btn_hcenter_vcenter"});
        const auto capturedCounters = readImage(directory + '/' + counters + "/capture-frame.png");
        QVERIFY(!capturedCounters.empty());
        QCOMPARE(QSize(capturedCounters.cols, capturedCounters.rows), s.size);
        // The interaction and return frames are from play. No full claim modal
        // was kept, so replay that transition using production template assets.
        const cv::Rect rail(0, 0, s.size.width(), qRound(s.size.height() * .10));
        capturedCounters(rail).copyTo(s.frames["claim"](rail));
        Ocr ocr(models);
        s.textOverride = [&](QRect area, QVector<TextLine> fallback) {
            return s.scene == "blank" ? fallback : ocr.read(s.frames[s.scene], area, .68);
        };
        Navigation navigation(s.c);
        const QString claimText = "领取奖励|領取獎勵|Claim Rewards";
        s.show("combat-objective");
        QVERIFY(navigation.inRealm());
        QVERIFY(!findInteract(s.c, claimText));
        QVERIFY(!s.c.find("claim_stamina_sign"));

        int interactions = 0, current = -1;
        QPoint clickedReward;
        const auto singleButton = s.templates.box("cancel_button_hcenter_vcenter", s.size);
        s.c.info = [&](QString key, QString value) {
            if (key == "当前体力") current = value.toInt();
        };
        s.action = [&](const QJsonObject &event) {
            if (s.keyUp(event, Input::keyCode("f")) && s.scene == "treasure-before-claim") {
                ++interactions;
                s.scene = "claim";
            } else if (s.leftUp(event) && s.scene == "claim") {
                clickedReward = s.pointer;
                if (acknowledgeClaim && singleButton.contains(s.pointer)) s.scene = "blank";
            }
        };
        s.show("treasure-before-claim");
        QVERIFY(findInteract(s.c, claimText));
        QVERIFY(!s.c.find("claim_stamina_sign"));
        QVERIFY(WorldInteraction(s.c).pick(false));
        QCOMPARE(interactions, 1);
        QCOMPARE(s.scene, QString("claim"));
        if (!acknowledgeClaim) {
            QVERIFY_THROWS_EXCEPTION(std::runtime_error, claimStamina(s.c, 60, 60, true));
            QCOMPARE(current, expectedCurrent);
            QCOMPARE(s.clicks(), 1);
            QVERIFY(singleButton.contains(clickedReward));
            QCOMPARE(s.scene, QString("claim"));
            QVERIFY(s.input.idle());
            return;
        }
        const auto claim = claimStamina(s.c, 60, 60, true);
        QCOMPARE(current, expectedCurrent);
        QCOMPARE(claim.used, 60);
        QVERIFY(!claim.repeat);
        QCOMPARE(s.clicks(), 1);
        QVERIFY(singleButton.contains(clickedReward));
        QCOMPARE(s.scene, QString("blank"));

        s.show("world-after-exit");
        QVERIFY(navigation.inWorld());
        QVERIFY(!navigation.inRealm());
        const auto events = s.events.size();
        navigation.ensureMain(2);
        QCOMPARE(s.events.size(), events);
        QVERIFY(s.input.idle());
    }
    void completedWeeklyEchoOpensAndConfirmsExit() {
        Scenes s;
        s.frame("realm", {"char_2_text", "char_3_text", "illusive_realm_exit"});
        s.frame("dialog", {});
        const auto confirm = s.word("确认", .63, .61, .05, .04);
        int escapeCount = 0;
        s.action = [&](const QJsonObject &event) {
            if (s.keyUp(event, Input::keyCode("esc"))) {
                ++escapeCount;
                s.scene = "dialog";
            }
            if (s.leftUp(event) && confirm.box.contains(s.pointer))
                s.scene = "world";
        };
        s.show("realm");
        s.words["dialog"] = {s.word("确认离开", .46, .46, .07, .04),
                             s.word("重新挑战", .30, .61, .07, .04), confirm};
        settleBossExitDialog(s.c, true);
        QCOMPARE(escapeCount, 1);
        QCOMPARE(s.clicks(), 1);
        QCOMPARE(s.scene, QStringLiteral("world"));

        settleBossExitDialog(s.c, true);
        QCOMPARE(escapeCount, 1);
        QCOMPARE(s.clicks(), 1);
    }
    void completedWeeklyEchoRetriesOnlyTheSameExitPrompt() {
        Scenes s;
        s.frame("dialog", {});
        const auto confirm = s.word("确认", .63, .61, .05, .04);
        s.words["dialog"] = {s.word("确认离开", .46, .46, .07, .04),
                             s.word("重新挑战", .30, .61, .07, .04), confirm};
        int confirmations = 0;
        s.action = [&](const QJsonObject &event) {
            if (s.leftUp(event) && confirm.box.contains(s.pointer) && ++confirmations == 2)
                s.scene = "world";
        };
        s.show("dialog");
        settleBossExitDialog(s.c, true);
        QCOMPARE(s.clicks(), 2);
        QCOMPARE(s.scene, QStringLiteral("world"));

        s.frame("other", {});
        s.words["other"] = s.words["dialog"];
        s.words["other"][0].text = "确认消耗结晶波片";
        s.action = [&](const QJsonObject &event) {
            if (s.leftUp(event) && confirm.box.contains(s.pointer))
                s.scene = "other";
        };
        s.show("dialog");
        QVERIFY_THROWS_EXCEPTION(NavigationFailure, settleBossExitDialog(s.c, true));
        QCOMPARE(s.clicks(), 3);
        QCOMPARE(s.scene, QStringLiteral("other"));
    }
    void browserEchoWaitsForTheSelectedCategoryAndStopsScrollingIfItChanges() {
        Scenes s;
        s.c.browserCapture = true;
        s.profile.set("Task Recovery", "Resume Interrupted Tasks", false);
        const QStringList features{"gray_book_boss", "gray_book_quest"};
        s.frame("cultivation", features);
        s.frame("weekly", features);
        const auto weekly = s.word("战歌重奏", .15, .585, .068, .03);
        s.words["cultivation"] = {weekly};
        s.words["weekly"] = {weekly};
        const auto tile = gameBox(s.frames["weekly"], .102, .565, .346, .653);
        cv::rectangle(s.frames["weekly"], {tile.x(), tile.y(), tile.width(), tile.height()},
                      cv::Scalar(212, 214, 213), cv::FILLED);
        int categoryClicks = 0;
        int wheels = 0;
        const auto target = weekly.center().toPoint();
        s.action = [&](const QJsonObject &event) {
            if (s.leftUp(event) && (s.pointer - target).manhattanLength() < 8 && ++categoryClicks == 2)
                s.scene = "weekly";
            if (event["op"] == "wheel") {
                ++wheels;
                s.scene = "blank";
            }
        };
        s.show("cultivation");
        Navigation navigation(s.c);
        navigation.bookCategory("zhange", .1);
        QCOMPARE(s.scene, QString("weekly"));
        QCOMPARE(categoryClicks, 2);
        QCOMPARE(wheels, 0);
        QVERIFY_THROWS_EXCEPTION(NavigationFailure, navigation.selectBookEntry(6, 9, {}, false, "zhange"));
        QCOMPARE(wheels, 1);
        QCOMPARE(categoryClicks, 2);
    }
    void dailyFarmReusesTheOpenGuidebookWithoutEscapeOrF2() {
        Scenes s;
        s.frame("book", {"gray_book_boss"});
        int escapes = 0, opens = 0, tabs = 0;
        s.action = [&](auto event) {
            if (s.keyUp(event,Input::keyCode("esc"))) {++escapes; s.scene="world";}
            if (s.keyUp(event,Input::keyCode("f2"))) {++opens; s.scene="book";}
            if (s.leftUp(event)) ++tabs;
        };
        s.show("book");
        Navigation(s.c).openBook("gray_book_boss",true);
        QCOMPARE(escapes,0);
        QCOMPARE(opens,0);
        QCOMPARE(tabs,1);
        QCOMPARE(s.scene,QString("book"));
        QVERIFY(s.clock.time < 3);
    }
    void desktopGuideRecognizesResizedTabsAt4K_data() {
        QTest::addColumn<bool>("reuse");
        QTest::newRow("from-world") << false;
        QTest::newRow("already-open") << true;
    }
    void desktopGuideRecognizesResizedTabsAt4K() {
        QFETCH(bool, reuse);
        Scenes s({3840, 2160});
        s.c.streamedCapture = true;
        s.c.localDesktopGame = true;
        s.frame("book", {});
        QPoint expected;
        for (const auto &feature : {QString("gray_book_quest"), QString("gray_book_weekly")}) {
            const auto box = s.templates.box(feature, s.size);
            auto icon = s.templates.pattern(feature, s.size);
            cv::resize(icon, icon, {}, .72, .72, cv::INTER_AREA);
            if (icon.channels() == 1)
                cv::cvtColor(icon, icon, cv::COLOR_GRAY2BGR);
            const auto center = box.center() + QPoint(12, 38);
            icon.copyTo(s.frames["book"](cv::Rect(center.x() - icon.cols / 2, center.y() - icon.rows / 2,
                                                 icon.cols, icon.rows)));
            if (feature == "gray_book_quest")
                expected = center;
        }
        s.show("book");
        QVERIFY(!s.c.find("gray_book_quest", {.threshold = .6,
            .search = s.templates.box("box_gray_book", s.size), .grayscale = true}));
        s.show(reuse ? "book" : "world");
        s.c.state->loggedIn = true;
        int escapes = 0, opens = 0;
        s.action = [&](auto event) {
            if (s.keyUp(event, Input::keyCode("esc")))
                ++escapes;
            if (s.keyUp(event, Input::keyCode("f2"))) {
                ++opens;
                s.scene = "book";
            }
        };
        auto result = Navigation(s.c).openBook("gray_book_quest", true);
        QCOMPARE(s.clicks(), 1);
        QCOMPARE(opens, reuse ? 0 : 1);
        QCOMPARE(escapes, 0);
        QVERIFY((result.center().toPoint() - expected).manhattanLength() < 5);
    }
    void desktopGuideKeepsRecognizedPageOpenIfRequestedTabIsMissing() {
        Scenes s;
        s.c.streamedCapture = true;
        s.c.localDesktopGame = true;
        s.profile.set("Task Recovery", "Resume Interrupted Tasks", false);
        s.frame("book", {"gray_book_boss", "gray_book_weekly"});
        s.show("book");
        QJsonObject diagnostic;
        s.c.diagnostic = [&](QString title, QJsonObject details) {
            QCOMPARE(title, QString("索拉指南导航失败"));
            diagnostic = details;
        };
        QVERIFY_THROWS_EXCEPTION(NavigationFailure, Navigation(s.c).openBook("gray_book_quest"));
        QVERIFY(s.events.isEmpty());
        QCOMPARE(diagnostic.value("tab").toString(), QString("gray_book_quest"));
        QCOMPARE(diagnostic.value("hotkey_attempts").toInt(-1), 0);
        QCOMPARE(diagnostic.value("last_guide_visible"), QJsonValue(true));
        QCOMPARE(diagnostic.value("tab_observation").toObject().value("scaled_match"), QJsonValue(false));
    }
    void desktopGuideReportsThatTheGuideDidNotOpenWhenTeamHudRemains() {
        Scenes s;
        s.c.streamedCapture = true;
        s.c.localDesktopGame = true;
        s.c.state->loggedIn = true;
        s.profile.set("Task Recovery", "Resume Interrupted Tasks", false);
        s.show("world");
        double keyDown = -1, hold = 0;
        const auto key = Input::keyCode("f2");
        s.action = [&](auto event) {
            if (event["op"] != "key" || event["code"].toInt() != key)
                return;
            if (event["down"].toBool())
                keyDown = s.clock.now();
            else
                hold = s.clock.now() - keyDown;
        };
        QString error;
        QJsonObject diagnostic;
        s.c.diagnostic = [&](QString, QJsonObject details) { diagnostic = details; };
        try {
            Navigation(s.c).openBook("gray_book_boss");
        } catch (const NavigationFailure &failure) {
            error = QString::fromUtf8(failure.what());
        }
        QVERIFY(error.contains("未打开索拉指南"));
        QVERIFY(hold >= .119);
        QCOMPARE(diagnostic.value("hotkey_attempts").toInt(), 1);
        QCOMPARE(s.scene, QString("world"));
    }
    void localGuideChecksSidebarWhilePartyHudIsStillVisible() {
        Scenes s;
        s.c.streamedCapture = true;
        s.c.localDesktopGame = true;
        s.frame("transition", {"char_2_text", "char_3_text", "gray_book_boss", "gray_book_weekly"});
        s.show("world");
        int opened = 0, otherInput = 0;
        s.action = [&](auto event) {
            if (s.keyUp(event, Input::keyCode("f2"))) {
                ++opened;
                s.scene = "transition";
            }
            if (s.keyUp(event, Input::keyCode("alt")) || s.keyUp(event, Input::keyCode("esc")))
                ++otherInput;
        };
        Navigation(s.c).openBook("gray_book_boss");
        QCOMPARE(opened, 1);
        QCOMPARE(otherInput, 0);
        QCOMPARE(s.clicks(), 1);
    }
    void loginMarksOnlyTheRecognizedLauncherClick_data() {
        QTest::addColumn<bool>("desktop");
        QTest::addColumn<bool>("local");
        QTest::newRow("local") << true << true;
        QTest::newRow("remote") << true << false;
        QTest::newRow("capture-card") << false << false;
    }
    void loginMarksOnlyTheRecognizedLauncherClick() {
        QFETCH(bool, desktop);
        QFETCH(bool, local);
        Scenes s;
        s.c.streamedCapture = desktop;
        s.c.localDesktopGame = local;
        s.c.recognitionEnvironment = {{"exe", "C:/Wuthering Waves/launcher_main.exe"},
            {"class", "HwndWrapper[launcher_main;;fixture]"}, {"title", "鸣潮"}, {"hwnd", "512"}};
        s.words["blank"] = {s.word("进入游戏", .73, .77)};
        s.show("blank");
        QVERIFY(s.c.login());
        QCOMPARE(s.clicks(), 1);
        int guardedInputs = 0;
        for (const auto &event : s.events) {
            if (event["op"] == "absolute" || (event["op"] == "button" && event["down"].toBool())) {
                QCOMPARE(event.value("game_entry_window").toString(), local ? QString("512") : QString());
                ++guardedInputs;
            }
        }
        QCOMPARE(guardedInputs, 2);
        s.c.clickRelative(.5, .5);
        QCOMPARE(s.clicks(), 2);
        QVERIFY(!s.events.last().contains("game_entry_window"));
    }
    void resourcePageWaitsForDelayedOrDroppedRemoteClicks_data() {
        QTest::addColumn<int>("dropped");QTest::addColumn<double>("delay");
        QTest::newRow("first-click")<<0<<0.;
        QTest::newRow("remote-delay")<<0<<3.;
        QTest::newRow("dropped-click")<<1<<0.;
    }
    void resourcePageWaitsForDelayedOrDroppedRemoteClicks() {
        QFETCH(int,dropped);QFETCH(double,delay);
        Scenes s;s.c.streamedCapture=true;
        s.frame("daily",{"gray_book_quest","gray_book_boss"});
        s.frame("resource",{"gray_book_boss_highlight"});
        s.words["daily"]={s.word("活跃度",.2,.9),s.word("20",.2,.84)};
        s.words["resource"]={s.word("120/240",.68,.04)};
        int tabs=0,escapes=0,opens=0;double pending=-1;
        const auto boss=s.templates.box("gray_book_boss",s.size).center();
        s.action=[&](auto e) {
            if(s.keyUp(e,Input::keyCode("esc")))++escapes;
            if(s.keyUp(e,Input::keyCode("f2")))++opens;
            if(s.leftUp(e) && (s.pointer-boss).manhattanLength()<8 && ++tabs>dropped)pending=s.clock.time+delay;
        };
        s.clock.tick=[&]{if(pending>=0 && s.clock.time>=pending)s.scene="resource";};
        s.show("daily");QVERIFY(!resourceBookVisible(s.c));
        Navigation(s.c).ensureBookPage("gray_book_boss","体力与副本页面",[&]{return resourceBookVisible(s.c);});
        QCOMPARE(s.scene,QString("resource"));QCOMPARE(tabs,dropped+1);
        QCOMPARE(escapes,0);QCOMPARE(opens,0);
        QCOMPARE(readStamina(s.c).current,120);
        const auto oldEvents=s.events.size();
        Navigation(s.c).ensureBookPage("gray_book_boss","体力与副本页面",[&]{return resourceBookVisible(s.c);});
        QCOMPARE(s.events.size(),oldEvents);
    }
    void resourcePageFailurePreservesDailyAndNeverSpendsMaterials() {
        Scenes s;s.frame("daily",{"gray_book_quest","gray_book_boss"});s.show("daily");
        bool recorded=false;int tabs=0;
        s.action=[&](auto e){if(s.leftUp(e))++tabs;
            if(s.keyUp(e,Input::keyCode("esc"))||s.keyUp(e,Input::keyCode("f2")))fail("Unexpected menu close/reopen");};
        s.c.diagnostic=[&](QString,QJsonObject evidence){QCOMPARE(s.scene,QString("daily"));QCOMPARE(evidence["attempts"].toInt(),3);recorded=true;};
        QVERIFY_THROWS_EXCEPTION(NavigationFailure,Navigation(s.c).ensureBookPage("gray_book_boss","体力与副本页面",[&]{return resourceBookVisible(s.c);}));
        QVERIFY(recorded);QCOMPARE(tabs,3);QVERIFY(s.input.idle());
    }
    void dailyReusesItsPageAndRecoversDelayedOrClosedMenus_data() {
        QTest::addColumn<int>("missingFrames");
        QTest::addColumn<bool>("closeMenu");
        QTest::newRow("already-readable") << 0 << false;
        QTest::newRow("remote-frame-lag") << 2 << false;
        QTest::newRow("menu-closed-before-daily-tab") << 0 << true;
    }
    void dailyReusesItsPageAndRecoversDelayedOrClosedMenus() {
        QFETCH(int, missingFrames); QFETCH(bool, closeMenu);
        const int expectedOpens = closeMenu ? 2 : 1;
        Scenes s;
        s.frame("book", {"gray_book_quest"});
        s.words["book"] = {s.word("活跃度", .15, .12), s.word("活跃度", .195, .91),
            s.word("100", .195, .843, .035), s.word("180/180", .2, .4),
            s.word("吸收声骸 1/1", .2, .55, .3)};
        int opens = 0, stripReads = 0, claims = 0;
        s.textOverride = [&](QRect area, QVector<TextLine> words) {
            if (s.scene == "book" && area.top() >= s.size.height() * .78 && ++stripReads <= missingFrames)
                return QVector<TextLine>{};
            return words;
        };
        s.c.info = [&](QString key, QString value) {
            if (key == "当前任务" && value == "邮件") throw Cancelled();
        };
        s.action = [&](auto event) {
            if (s.keyUp(event, Input::keyCode("f2"))) { ++opens; s.scene = "book"; }
            if (s.keyUp(event, Input::keyCode("esc"))) s.scene = "world";
            if (!s.leftUp(event) || s.scene != "book") return;
            if (closeMenu && (s.pointer - gamePoint(s.size, .17, .12)).manhattanLength() < 8) {
                closeMenu = false; s.scene = "world";
            }
            // 100 points selects the highest milestone; a single click claims
            // this tier and every lower reward.
            if ((s.pointer - gamePoint(s.size, .392 + 4 * .1335, .889)).manhattanLength() < 8) ++claims;
        };
        s.profile.set("DailyTask2", "Additional Tasks to Run After Daily Task", QJsonArray{});
        s.show("world");
        CombatSession combat(s.c, s.root, s.directory.path());
        EchoDetector detector(s.root + "/assets/echo_model/echo.onnx");
        QVERIFY_THROWS_EXCEPTION(Cancelled, Daily(s.c, combat, detector, s.root, s.directory.path()).run(true));
        QCOMPARE(opens, expectedOpens);
        QCOMPARE(claims, 1);
        QVERIFY(!QFile::exists(s.directory.path() + "/configs-dualpc/DailyStaminaUsage.json"));
    }
    void challengeResultsRequireTitleAndActionAndInterruptOnlyConfirmedOutcomes_data() {
        QTest::addColumn<QSize>("dimensions");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("button");
        QTest::addColumn<int>("outcome");
        for (const auto size : {QSize(1280, 720), QSize(1920, 1080), QSize(2560, 1440)}) {
            const auto name = QString::number(size.height());
            QTest::newRow(qPrintable(name+"-success")) << size << QString("挑战成功") << QString("确认成绩") << 1;
            QTest::newRow(qPrintable(name+"-failure")) << size << QString("挑战失败") << QString("再次挑战") << 0;
            QTest::newRow(qPrintable(name+"-traditional")) << size << QString("挑戰成功") << QString("確認成績") << 1;
            QTest::newRow(qPrintable(name+"-english")) << size << QString("Challenge Failed") << QString("Challenge Again") << 0;
            QTest::newRow(qPrintable(name+"-animation")) << size << QString("共鸣解放") << QString{} << -1;
            QTest::newRow(qPrintable(name+"-title-only")) << size << QString("挑战成功") << QString{} << -1;
            QTest::newRow(qPrintable(name+"-button-only")) << size << QString{} << QString("再次挑战") << -1;
        }
    }
    void challengeResultsRequireTitleAndActionAndInterruptOnlyConfirmedOutcomes() {
        QFETCH(QSize, dimensions);
        QFETCH(QString, title);
        QFETCH(QString, button);
        QFETCH(int, outcome);
        Scenes s(dimensions);
        s.words["blank"] = {s.word(title, .4, .3), s.word(button, .5, .84)};
        s.show("blank");
        CombatVision vision(s.c, s.root+"/native/resources/characters.json");
        const auto result = vision.challengeResult();
        QCOMPARE(bool(result), outcome >= 0);
        if (result) QCOMPARE(*result, outcome == 1);
        CombatSession combat(s.c, s.root, s.directory.path());
        combat.macroBusy = true;
        s.clock.sleep(1.1); // Result watchdog polls once per second during a segment.
        if (outcome == 0)
            QVERIFY_THROWS_EXCEPTION(CombatInterrupted, combat.workshopCheckpoint());
        else if (outcome == 1)
            QVERIFY_THROWS_EXCEPTION(CombatEnded, combat.workshopCheckpoint());
        else
            combat.workshopCheckpoint();
        // The watchdog observes/relinquishes input; it never dismisses results.
        QCOMPARE(s.clicks(), 0);
        for (auto event : s.events)
            QVERIFY(!(event["op"] == "key" && event["down"].toBool()));
    }
    void shortTargetDistinguishesEnemyFromEmptyMarker_data() {
        QTest::addColumn<QSize>("dimensions");
        QTest::addColumn<QString>("marker");
        for (const auto size : {QSize(1280, 720), QSize(1920, 1080)})
            for (const auto &marker : {QString("has_target"), QString("no_target")})
                QTest::newRow(qPrintable(QString::number(size.height()) + '-' + marker)) << size << marker;
    }
    void shortTargetDistinguishesEnemyFromEmptyMarker() {
        QFETCH(QSize, dimensions);
        QFETCH(QString, marker);
        Scenes s(dimensions);
        const auto region = s.templates.box("target_box_short", dimensions);
        auto image = s.frames["blank"].clone();
        auto pattern = s.templates.pattern(marker, dimensions);
        if (pattern.channels() == 1) cv::cvtColor(pattern, pattern, cv::COLOR_GRAY2BGR);
        const cv::Rect at(region.x() + (region.width() - pattern.cols) / 2,
                          region.y() + (region.height() - pattern.rows) / 2, pattern.cols, pattern.rows);
        pattern.copyTo(image(at));
        s.frames["short"] = image;
        s.show("short");
        CombatVision vision(s.c, s.root + "/native/resources/characters.json");
        QVERIFY(!vision.targetObservation(false, false).matched);
        const auto observed = vision.targetObservation(true, false);
        QVERIFY(observed.matched);
        QCOMPARE(observed.locked, marker == "has_target");
        QVERIFY(!observed.extended);
        QVERIFY(s.events.isEmpty());
    }
    void memoryReserveRetriesRecognitionOnceAndKeepsOtherFailures() {
        EmergencyMemory reserve(4096);
        QVERIFY(reserve.available());
        int reads = 0, reports = 0;
        const auto result = reserve.read([&] {
            if (++reads == 1)
                throw cv::Exception(cv::Error::StsNoMem, "fixture: image allocation", "read", "fixture", 1);
            return 42;
        }, [&] { ++reports; });
        QCOMPARE(result, 42);
        QCOMPARE(reads, 2);
        QCOMPARE(reports, 1);
        QVERIFY(!reserve.available());
        QVERIFY_EXCEPTION_THROWN(reserve.read([&]() -> int {
            ++reads;
            throw std::bad_alloc();
        }, [&] { ++reports; }), std::bad_alloc);
        QCOMPARE(reads, 3);
        QCOMPARE(reports, 1);
        EmergencyMemory other(4096);
        QVERIFY_EXCEPTION_THROWN(other.read([]() -> int { throw std::runtime_error("fixture: logic error"); },
                                           [&] { ++reports; }), std::runtime_error);
        QVERIFY(other.available());
        QCOMPARE(reports, 1);
        QVERIFY(memoryFailure(std::bad_alloc()));
        QVERIFY(!memoryFailure(std::runtime_error("fixture: logic error")));
        QVERIFY(taskFailureText(std::bad_alloc()).contains("系统内存不足"));
        QCOMPARE(taskFailureText(std::runtime_error("fixture: logic error")), QString("fixture: logic error"));
        EmergencyMemory persistent(4096);
        int attempts = 0;
        QVERIFY_EXCEPTION_THROWN(persistent.read([&]() -> int { ++attempts; throw std::bad_alloc(); }, [] {}),
                                 std::bad_alloc);
        QCOMPARE(attempts, 2);
    }
    void screenshotLeaveDialogChoosesConfirmInsteadOfRestart_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("720p") << QSize(1280, 720);
        QTest::newRow("1080p") << QSize(1920, 1080);
    }
    void screenshotLeaveDialogChoosesConfirmInsteadOfRestart() {
        QFETCH(QSize, size);
        Scenes s(size);
        s.frame("confirm", {});
        s.words["confirm"] = {s.word("提示", .24, .32), s.word("确认离开", .46, .53),
                              s.word("重新挑战", .28, .68), s.word("确认", .65, .68)};
        QVERIFY(nestExitContext(s.words["confirm"]));
        auto confirm = nestExitConfirmation(s.words["confirm"], size.width());
        QVERIFY(confirm && confirm->text == "确认");
        s.action = [&](auto event) {
            if (s.leftUp(event)) {
                QVERIFY(confirm->box.contains(s.pointer));
                s.scene = "world";
            }
        };
        s.show("confirm");
        leaveNest(s.c, false);
        QCOMPARE(s.scene, QString("world"));
        QCOMPARE(s.clicks(), 1);
        QVERIFY(s.input.idle());
    }
    void recognizedPartyAndSlotChangesPublishWithoutAnyInput() {
        Scenes s;
        const auto arrange = [&](QStringList characters) {
            auto image = s.frames["world"].clone();
            for (int i = 0; i < characters.size(); ++i) {
                auto pattern = s.templates.pattern(characters[i], s.size);
                if (pattern.channels() == 1) cv::cvtColor(pattern, pattern, cv::COLOR_GRAY2BGR);
                const auto area = s.templates.box(QString("box_char_%1").arg(i+1), s.size);
                pattern.copyTo(image(cv::Rect(area.x(), area.y(), pattern.cols, pattern.rows)));
            }
            s.frames["party"] = image;
            s.show("party");
        };
        QJsonObject reported;
        s.c.combatInfo = [&](QJsonObject value) { reported = value; };
        arrange({"char_baizhi", "char_mortefi", "char_verina"});
        CombatSession combat(s.c, s.root, s.directory.path());
        QVERIFY(combat.loadParty());
        QCOMPARE(reported["mode"].toString(), QString("builtin"));
        QCOMPARE(reported["members"].toArray().size(), 3);
        QCOMPARE(reported["members"].toArray()[0].toObject()["class"].toString(), QString("Baizhi"));
        QVERIFY(reported["members"].toArray()[0].toObject()["current"].toBool());
        arrange({"char_mortefi", "char_baizhi", "char_verina"});
        QVERIFY(combat.loadParty());
        QCOMPARE(reported["members"].toArray()[0].toObject()["class"].toString(), QString("Mortefi"));
        QVERIFY(s.events.isEmpty());
    }
    void multiAccountDailyVisitsEachSavedAccountAndStopsAtTheEnd() {
        Scenes s;
        s.frame("menu", {"esc_setting"});
        s.frame("confirm-logout", {"confirm_btn_hcenter_vcenter"});
        s.frame("account-login", {});
        s.frame("account-list", {});
        const QStringList names{"first****@mail.com", "next****@mail.com"};
        int current = 0, completed = 0;
        const auto loginWords = [&] {
            s.words["account-login"] = {s.word(names[current], .4, .42, .2), s.word("登录", .45, .58)};
        };
        loginWords();
        s.words["account-list"] = {s.word(names[0], .4, .42, .2), s.word(names[1], .4, .49, .2)};
        s.action = [&](auto event) {
            if (s.keyUp(event, Input::keyCode("esc"))) {
                if (s.scene == "world") s.scene = "menu";
                else if (s.scene == "account-list") s.scene = "account-login";
            }
            if (s.leftUp(event)) {
                if (s.scene == "menu") s.scene = "confirm-logout";
                else if (s.scene == "confirm-logout") { loginWords(); s.scene = "account-login"; }
                else if (s.scene == "account-login") {
                    if (s.pointer.y() < s.size.height() * .5) s.scene = "account-list";
                    else s.scene = "world";
                } else if (s.scene == "account-list") {
                    current = s.pointer.y() > s.size.height() * .48 ? 1 : 0;
                    loginWords(); s.scene = "account-login";
                }
            }
        };
        s.show("world"); s.c.task = "MultiAccountDailyTask";
        MultiAccountDaily(s.c).run([&] {
            QCOMPARE(s.scene, QString("world"));
            QCOMPARE(current, completed);
            ++completed;
        });
        QCOMPARE(completed, 2);
        QCOMPARE(s.scene, QString("account-login"));
        QVERIFY(s.input.idle());
    }
    void loginThenMonthlyClaimThenResultThenWorld_data() {
        QTest::addColumn<QSize>("size");
        QTest::newRow("720p") << QSize(1280, 720);
        QTest::newRow("1080p") << QSize(1920, 1080);
        QTest::newRow("1440p") << QSize(2560, 1440);
    }
    void loginThenMonthlyClaimThenResultThenWorld() {
        QFETCH(QSize, size);
        Scenes s(size);
        for (auto name : {"entry", "monthly", "reward"})
            s.frame(name, {});
        s.words["entry"] = {s.word("进入游戏", .6, .8)};
        s.words["monthly"] = {s.word("点击领取今日月相", .4, .8, .2), s.word("剩余28天", .45, .9)};
        s.words["reward"] = {s.word("获得奖励", .45, .2), s.word("月相", .45, .5),
                             s.word("点击空白处关闭", .4, .9, .2)};
        s.action = [&](auto e) {
            if (s.leftUp(e)) {
                if (s.scene == "entry")
                    s.scene = "monthly";
                else if (s.scene == "monthly")
                    s.scene = "reward";
                else if (s.scene == "reward")
                    s.scene = "world";
                else
                    fail("不应点击已经恢复的大世界");
            }
        };
        s.show("entry");
        QVERIFY(s.c.login());
        QCOMPARE(s.scene, QString("monthly"));
        QVERIFY(s.c.login());
        QCOMPARE(s.scene, QString("world"));
        QCOMPARE(s.clicks(), 3);
        QVERIFY(!s.c.login());
        QCOMPARE(s.clicks(), 3);
        QVERIFY(s.c.state->loggedIn);
        QVERIFY(s.input.idle());
    }
    void credentialsAndUnrelatedRewardScreensAreNotClicked() {
        Scenes s;
        s.words["blank"] = {s.word("登录", .4, .4), s.word("+86", .4, .5)};
        s.show("blank");
        QVERIFY(!s.c.login());
        QCOMPARE(s.clicks(), 0);
        s.words["blank"] = {s.word("领取每日任务奖励", .4, .8, .25), s.word("剩余28天", .45, .9)};
        QVERIFY(!s.c.monthlyCard());
        QCOMPARE(s.clicks(), 0);
    }
    void configuredMonthlyWindowResumesSameWaitAndDoesNotReenter() {
        Scenes s;
        s.frame("monthly", {});
        s.frame("reward", {});
        s.words["monthly"] = {s.word("点击领取今日月相", .4, .8, .2), s.word("剩余28天", .45, .9)};
        s.words["reward"] = {s.word("获得奖励", .45, .2), s.word("月相", .45, .5),
                             s.word("点击空白处关闭", .4, .9, .2)};
        s.c.wallTime = [&] {
            return QDateTime(QDate(2030, 1, 2), QTime(3, 59, 30)).addMSecs(qint64(s.clock.time * 1000));
        };
        bool appeared = false;
        s.clock.tick = [&] {
            if (!appeared && s.clock.time >= 5) {
                appeared = true;
                s.scene = "monthly";
            }
        };
        s.action = [&](auto e) {
            if (s.leftUp(e)) {
                if (s.scene == "monthly")
                    s.scene = "reward";
                else if (s.scene == "reward")
                    s.scene = "world";
                else
                    fail("月卡等待不应点击其他页面");
            }
        };
        s.show("world");
        s.c.sleep(.1);
        QCOMPARE(s.scene, QString("world"));
        QCOMPARE(s.clicks(), 2);
        QVERIFY(s.clock.time >= 5 && s.clock.time < 10);
        const auto before = s.clock.time;
        s.c.sleep(.5);
        QVERIFY(s.clock.time - before < .6);
        QVERIFY(s.input.idle());
        s.c.state->monthlyWindowHandled.clear();
        s.c.state->inCombat = true;
        const auto combatTime = s.clock.time;
        s.c.sleep(.2);
        QVERIFY(s.clock.time - combatTime < .3);
        QCOMPARE(s.clicks(), 2);
    }
    void cancelledMonthlyWaitReleasesKeys() {
        Scenes s;
        s.show("world");
        s.c.wallTime = [] { return QDateTime(QDate(2030, 1, 2), QTime(3, 59, 45)); };
        s.clock.tick = [&] {
            if (s.clock.time > 1)
                s.gate.stop();
        };
        QVERIFY_EXCEPTION_THROWN(s.c.sleep(.1), Cancelled);
        QVERIFY(s.clock.time < 1.1);
        QVERIFY(s.input.idle());
        QCOMPARE(s.clicks(), 0);
    }
    void nightmareExitUsesTemplateOnlyAfterVerifiedExitContext() {
        for (bool resource : {false, true}) {
            Scenes s;
            s.frame("confirm", {"confirm_btn_hcenter_vcenter"});
            s.words["confirm"] = {
                s.word(resource ? "是否消耗星声退出当前副本？" : "是否退出当前副本？", .3, .4, .4)};
            double leaveAt = -1;
            s.action = [&](auto e) {
                if (s.leftUp(e)) {
                    if (resource)
                        fail("资源弹窗不应使用退出模板兜底");
                    const auto expected = s.templates.box("confirm_btn_hcenter_vcenter", s.size);
                    if (!expected.contains(s.pointer))
                        fail("未点击退出按钮范围");
                    s.scene = "blank";
                    leaveAt = s.clock.time + 2;
                }
            };
            s.clock.tick = [&] {
                if (leaveAt >= 0 && s.clock.time >= leaveAt)
                    s.scene = "world";
            };
            s.show("confirm");
            if (resource) {
                QVERIFY_EXCEPTION_THROWN(leaveNest(s.c), NavigationFailure);
                QCOMPARE(s.clicks(), 0);
            } else {
                leaveNest(s.c);
                QCOMPARE(s.scene, QString("world"));
                QCOMPARE(s.clicks(), 1);
            }
            QVERIFY(s.input.idle());
        }
    }
    void cycleExitReplaysWorldWithPerformanceOverlay() {
        const auto worldPath = qEnvironmentVariable("OKWW_CYCLE_RETURN_REPLAY");
        const auto realmPath = qEnvironmentVariable("OKWW_CYCLE_INSIDE_REPLAY");
        if (worldPath.isEmpty() || realmPath.isEmpty())
            QSKIP("Set the captured cycle world and dungeon frames");
        Scenes s;
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        s.frames["overlay-world"] = readImage(worldPath);
        s.frames["overlay-realm"] = readImage(realmPath);
        QVERIFY(!s.frames["overlay-world"].empty());
        QVERIFY(!s.frames["overlay-realm"].empty());
        s.show("overlay-realm");
        Navigation navigation{s.c};
        QVERIFY(navigation.inRealm());
        QVERIFY(!navigation.inWorld());
        int escapes = 0;
        s.action = [&](const QJsonObject &event) {
            if (s.keyUp(event, Input::keyCode("esc"))) {
                ++escapes;
                s.scene = "overlay-world";
            }
        };
        navigation.exitRealm(10);
        QVERIFY(navigation.inWorld());
        QVERIFY(!navigation.inRealm());
        QCOMPARE(escapes, 1);
        QVERIFY(s.clock.time < 7.);
    }
    void nightmareExitReplaysWorldWithPerformanceOverlay() {
        const auto worldPath = qEnvironmentVariable("OKWW_NEST_RETURN_REPLAY");
        const auto realmPath = qEnvironmentVariable("OKWW_NEST_INSIDE_REPLAY");
        if (worldPath.isEmpty() || realmPath.isEmpty())
            QSKIP("Set the saved world and dungeon frames");
        Scenes s;
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        for (const auto &entry : {qMakePair(QString("overlay-world"), worldPath),
                                  qMakePair(QString("overlay-realm"), realmPath)}) {
            const auto frame = readImage(entry.second);
            QVERIFY(!frame.empty());
            s.frames[entry.first] = frame;
        }
        s.show("overlay-world");
        QVERIFY(s.c.inTeam());
        leaveNest(s.c, false);
        QVERIFY(s.events.isEmpty());
        s.show("overlay-realm");
        QVERIFY_THROWS_EXCEPTION(NavigationFailure, leaveNest(s.c, false));
        QVERIFY(s.events.isEmpty());
    }
    void repeatedDomainWaitsForVerifiedNextRound_data() {
        QTest::addColumn<bool>("fast");
        QTest::newRow("loading-then-party") << false;
        QTest::newRow("local-skip-loading") << true;
    }
    void repeatedDomainWaitsForVerifiedNextRound() {
        QFETCH(bool, fast);
        Scenes s;
        s.c.streamedCapture = fast;
        s.c.desktopRecognitionMode = "local";
        s.c.task = "FarmEchoTask2";
        s.frame("restart", {});
        s.frames["new-boss"] = s.frames["realm"].clone();
        cv::rectangle(s.frames["new-boss"], {680, 58, 430, 8}, cv::Scalar(40, 120, 250), cv::FILLED);
        s.words["restart"] = {s.word("重新挑战", .6, .5)};
        double requested = -1;
        s.action = [&](auto e) {
            if (s.keyUp(e, 0x29) && s.scene == "realm")
                s.scene = "restart";
            if (s.leftUp(e) && s.scene == "restart") {
                requested = s.clock.time;
                s.scene = "realm";
            }
        };
        s.clock.tick = [&] {
            if (requested < 0)
                return;
            const auto age = s.clock.time - requested;
            if (fast) {
                if (age >= .25)
                    s.scene = "new-boss";
            } else if (age > .75 && age < 1.75)
                s.scene = "blank";
            else if (age >= 1.75)
                s.scene = "realm";
        };
        s.show("realm");
        CombatSession combat(s.c, s.root, s.directory.path());
        restartBossDomain(s.c, [&] { return combat.hasHealthBar(); });
        QCOMPARE(s.clicks(), 1);
        QCOMPARE(s.scene, fast ? QString("new-boss") : QString("realm"));
        if (fast)
            QVERIFY(s.clock.time - requested < 1.75);
        else
            QVERIFY(s.clock.time - requested >= 1.75);
        QVERIFY(s.input.idle());
    }
    void remoteRestartChecksForNewRound_data() {
        QTest::addColumn<QString>("scenario");
        for (const auto *name : {"new-health", "scaled-button", "timer-reset", "old-health", "timer-kept-running",
                                 "unrecognized-confirm", "overworld", "duplicate-frame", "previous-reward"})
            QTest::newRow(name) << QString(name);
    }
    void remoteRestartChecksForNewRound() {
        QFETCH(QString, scenario);
        Scenes s;
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        s.c.localDesktopGame = false;
        s.c.task = "FarmEchoTask";
        s.frame("restart", {});
        s.frame("arena-without-exit-icon", {"char_2_text"});
        s.frame("previous-reward", {"char_2_text", "illusive_realm_exit"});
        s.words["previous-reward"] = {s.word("领取奖励", .032, .254)};
        if (scenario == "scaled-button") {
            s.scaledText = [&](const cv::Mat &, QRect) -> QVector<TextLine> {
                if (s.scene == "restart")
                    return {{"再 次 挑 战", {1400, 520, 180, 44}, .82}};
                return {};
            };
        } else {
            s.words["restart"] = {s.word("重新挑战", .55, .5)};
        }
        s.words["realm"] = {s.word("01:43:12", .47, .121, .06)};
        double requested = -1;
        int escapeCount = 0, requests = 0;
        uint64_t frameSequence = 0;
        s.c.sourceSequence = [&] { return ++frameSequence; };
        s.action = [&](const auto &event) {
            if (s.keyUp(event, 0x29)) {
                ++escapeCount;
                s.scene = "restart";
            }
            if (s.leftUp(event) && s.scene == "restart") {
                ++requests;
                requested = s.clock.time;
                if (scenario == "previous-reward")
                    s.scene = requests == 1 ? "blank" : "arena-without-exit-icon";
                else
                    s.scene = scenario == "overworld" ? "world" : "arena-without-exit-icon";
            }
        };
        s.clock.tick = [&] {
            if (requested < 0)
                return;
            const auto age = s.clock.time - requested;
            if (scenario == "previous-reward" && requests == 1 && s.scene == "blank" && age > .5) {
                s.scene = "previous-reward";
            } else if (scenario == "timer-reset" || scenario == "timer-kept-running") {
                const QString timer = scenario == "timer-reset"
                    ? (age < .4 ? "03:58:95" : "03:58:78")
                    : (age < .4 ? "01:42:98" : "01:42:77");
                s.words[s.scene] = {s.word(timer, .47, .121, .06)};
            } else if (scenario == "unrecognized-confirm") {
                s.words[s.scene] = {s.word("确认", .62, .65)};
            } else if (age > .25 && scenario == "duplicate-frame") {
                s.c.sourceSequence = [&] { return frameSequence; };
            }
        };
        QJsonObject diagnostic;
        s.c.diagnostic = [&](QString, QJsonObject details) { diagnostic = details; };
        s.show("realm");
        const auto health = [&] {
            return scenario == "old-health"
                || (scenario == "previous-reward" && requests == 2)
                || (requested >= 0 && (scenario == "new-health" || scenario == "scaled-button" || scenario == "overworld"
                                       || scenario == "unrecognized-confirm" || scenario == "duplicate-frame"));
        };
        if (scenario == "new-health" || scenario == "scaled-button" || scenario == "timer-reset"
            || scenario == "previous-reward") {
            restartBossDomain(s.c, health);
            QVERIFY(s.clock.time - requested < 2.);
            QVERIFY(diagnostic.isEmpty());
        } else {
            QVERIFY_EXCEPTION_THROWN(restartBossDomain(s.c, health), NavigationFailure);
            QCOMPARE(diagnostic["clicks"].toArray().size(), 1);
            QCOMPARE(diagnostic["request_sent"].toBool(), true);
            if (scenario == "overworld")
                QVERIFY(diagnostic["last_observation"].toObject()["world_marker"].toBool());
            if (scenario == "unrecognized-confirm")
                QVERIFY(diagnostic["last_observation"].toObject()["pending_modal"].toBool());
        }
        const int expectedRequests = scenario == "previous-reward" ? 2 : 1;
        QCOMPARE(s.clicks(), expectedRequests);
        QCOMPARE(escapeCount, expectedRequests);
        QVERIFY(s.input.idle());
    }
    void mergeRequiresResultAndHandlesSuppressedConfirmation() {
        Scenes s;
        s.frame("merge", {});
        s.frame("result", {});
        s.words["result"] = {s.word("获得声骸", .4, .15)};
        s.show("merge");
        s.clock.tick = [&] {
            if (s.clock.time >= 1)
                s.scene = "result";
        };
        awaitEchoMergeResult(s.c);
        QCOMPARE(s.scene, QString("result"));
        QCOMPARE(s.clicks(), 0);
        s.clock.tick = {};
        s.show("merge");
        QVERIFY_EXCEPTION_THROWN(awaitEchoMergeResult(s.c), std::runtime_error);
        QCOMPARE(s.clicks(), 0);
    }
    void mergeOnlySubmitsAFullBatchAndStopsWithoutAResult_data() {
        QTest::addColumn<QString>("selection");
        QTest::addColumn<bool>("confirmed");
        QTest::newRow("short-batch") << QString("99/100") << false;
        QTest::newRow("wrong-numerator") << QString("1100/100") << false;
        QTest::newRow("wrong-denominator") << QString("100/1000") << false;
        QTest::newRow("missing-count") << QString() << false;
        QTest::newRow("exact-count") << QString("100/100") << true;
        QTest::newRow("formatted-count") << QString("已选数量：100 ／ 100") << true;
    }
    void mergeRejectsAmbiguousEntry_data() {
        QTest::addColumn<QString>("body");
        QTest::addColumn<QString>("outsideBody");
        QTest::addColumn<bool>("enters");
        QTest::newRow("generic-cancel") << QString("确认离开挑战") << QString("取消") << false;
        QTest::newRow("no-merge-in-body") << QString("已弃置的声骸过多") << QString("数据融合") << false;
        QTest::newRow("smart-discard") << QString("已弃置的声骸可使用智能弃置或数据融合") << QString() << false;
        QTest::newRow("no-discard-in-body") << QString("声骸可前往数据融合") << QString() << false;
        QTest::newRow("simplified") << QString("已弃置的声骸过多，请前往数据融合") << QString("取消") << true;
        QTest::newRow("traditional") << QString("已棄置的聲骸過多，請前往數據融合") << QString("取消") << true;
        QTest::newRow("english") << QString("You have many discarded Echoes. Go to Data Merge.") << QString("Cancel") << true;
    }
    void mergeRejectsAmbiguousEntry() {
        QFETCH(QString, body);
        QFETCH(QString, outsideBody);
        QFETCH(bool, enters);
        Scenes s;
        s.frame("prompt", {"cancel_button_hcenter_vcenter"});
        s.frame("inventory", {"echo_select_all"});
        s.words["prompt"] = {s.word(body, .42, .42), s.word(outsideBody, .235, .62)};
        int promptClicks = 0;
        s.action = [&](const QJsonObject &event) {
            if (s.keyUp(event, Input::keyCode("b"))) {
                s.scene = "prompt";
            } else if (s.leftUp(event) && s.scene == "prompt") {
                ++promptClicks;
                s.scene = "inventory";
            } else if (s.keyUp(event, Input::keyCode("esc"))) {
                s.scene = "world";
            }
        };
        s.show("world");
        EchoOperations operations{s.c, s.directory.path()};
        QCOMPARE(operations.merge(), 0);
        QCOMPARE(promptClicks, enters ? 1 : 0);
        QVERIFY(enters || s.clicks() == 0);
        QVERIFY(s.input.idle());
    }
    void mergeOnlySubmitsAFullBatchAndStopsWithoutAResult() {
        QFETCH(QString, selection);
        QFETCH(bool, confirmed);
        Scenes s;
        s.frame("prompt", {"cancel_button_hcenter_vcenter"});
        s.frame("inventory", {"echo_select_all"});
        s.words["prompt"] = {s.word("已弃置的声骸过多，请前往数据融合", .42, .42)};
        s.words["inventory"] = {s.word(selection, .71, .8)};
        const QPoint submit = gameBox(s.frames["blank"], .781, .909, .784, .912).center();
        int submissions = 0;
        int inventoryVisits = 0;
        s.action = [&](const QJsonObject &event) {
            if (s.keyUp(event, Input::keyCode("b"))) {
                s.scene = "prompt";
            } else if (s.leftUp(event) && s.scene == "prompt") {
                ++inventoryVisits;
                s.scene = "inventory";
            } else if (s.leftUp(event) && (s.pointer - submit).manhattanLength() <= 5) {
                ++submissions;
                s.scene = "blank";
            } else if (s.keyUp(event, Input::keyCode("esc"))) {
                s.scene = "world";
            }
        };
        s.show("world");
        EchoOperations operations{s.c, s.directory.path()};
        try {
            QCOMPARE(operations.merge(), 0);
            QVERIFY2(!confirmed, "The missing merge result should abort the task");
        } catch (const std::exception &error) {
            QVERIFY2(confirmed, qPrintable(errorText(error)));
            QCOMPARE(errorText(error), QString("合成结果未确认，停止重复合成"));
        }
        QCOMPARE(inventoryVisits, 1);
        QCOMPARE(submissions, confirmed ? 1 : 0);
        QVERIFY(s.input.idle());
    }
    void reconstructRequiresRecognizedMainAndExactOption_data() {
        QTest::addColumn<QStringList>("current");
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("error");
        QTest::newRow("numeric-only") << QStringList{"22.0%", "100"} << QString("暴击")
                                     << QString("找不到当前主属性");
        QTest::newRow("conflicting-labels") << QStringList{"暴击", "生命"} << QString("攻击")
                                          << QString("找不到当前主属性");
        QTest::newRow("same-property") << QStringList{"主属性：暴击伤害 44.0%"} << QString("暴击伤害")
                                       << QString("目标属性和当前属性相同，请修改声骸过滤条件");
        QTest::newRow("matching-prefix") << QStringList{"暴击伤害", "44.0%"} << QString("暴击")
                                        << QString("未能确认重构结果，停止继续消耗材料");
        QTest::newRow("attack-with-icon") << QStringList{"生命", "33.0%"} << QString("攻击")
                                         << QString("未能确认重构结果，停止继续消耗材料");
    }
    void reconstructRequiresRecognizedMainAndExactOption() {
        QFETCH(QStringList, current);
        QFETCH(QString, target);
        QFETCH(QString, error);
        Scenes s;
        s.profile.set("ChangeEchoTask", "目标属性", target);
        for (const auto &scene : {"bag", "enhance", "main", "choices", "confirm", "submit"})
            s.frame(scene, {});
        s.words["bag"] = {s.word("培养", .86, .90, .08), s.word("声骸技能", .67, .49, .09)};
        s.words["enhance"] = {s.word("声骸强化", .44, .10)};
        for (int index = 0; index < current.size(); ++index)
            s.words["enhance"].append(s.word(current[index], .135 + index * .1, .24, .08));
        s.words["main"] = {s.word("主音属性", .20, .44)};
        const auto crit = s.word("暴击", .40, .4);
        const auto attack = s.word("X攻击", .155, .28);
        s.words["choices"] = {s.word("暴击伤害", .20, .4), crit, attack};
        s.words["confirm"] = {s.word("确认", .77, .83)};
        s.words["submit"] = {s.word("数据重构", .43, .90)};
        QPoint selected;
        int submissions = 0;
        s.action = [&](const QJsonObject &event) {
            if (!s.leftUp(event))
                return;
            if (s.scene == "bag") {
                s.scene = "enhance";
            } else if (s.scene == "enhance") {
                s.scene = "main";
            } else if (s.scene == "main") {
                s.scene = "choices";
            } else if (s.scene == "choices") {
                selected = s.pointer;
                s.scene = "confirm";
            } else if (s.scene == "confirm") {
                s.scene = "submit";
            } else if (s.scene == "submit") {
                ++submissions;
                s.scene = "blank";
            }
        };
        s.show("bag");
        EchoOperations operations{s.c, s.directory.path()};
        QString actualError;
        try {
            operations.change();
        } catch (const std::exception &caught) {
            actualError = errorText(caught);
        }
        QCOMPARE(actualError, error);
        if (s.scene == "blank") {
            const auto expected = target == "攻击" ? attack.center() : crit.center();
            QVERIFY((selected - expected.toPoint()).manhattanLength() <= 3);
            QCOMPARE(submissions, 1);
        } else {
            QCOMPARE(s.scene, QString("enhance"));
            QCOMPARE(submissions, 0);
        }
        QVERIFY(s.input.idle());
    }
    void weeklyMaterialConfirmationIsNotARewardReceipt() {
        Scenes s;
        s.frame("result", {});
        s.words["blank"] = {s.word("确认消耗60结晶波片领取奖励？", .2, .4, .5), s.word("取消", .3, .65),
                            s.word("确认", .6, .65)};
        s.words["result"] = {s.word("获得奖励", .4, .2), s.word("再次挑战", .6, .85)};
        s.show("blank");
        QVERIFY(!weeklyMaterialRewardConfirmed(s.words["blank"]));
        s.clock.tick = [&] {
            if (s.clock.time > 1)
                s.scene = "result";
        };
        awaitWeeklyMaterialReward(s.c);
        QCOMPARE(s.scene, QString("result"));
        QCOMPARE(s.clicks(), 0);
        s.clock.tick = {};
        s.show("blank");
        QVERIFY_EXCEPTION_THROWN(awaitWeeklyMaterialReward(s.c), std::runtime_error);
        QCOMPARE(s.clicks(), 0);
        QVERIFY(s.input.idle());
    }
    void weeklyCompletedDoesNotEnterAnotherRound() {
        Scenes s;
        s.frame("book", {"gray_book_quest"});
        s.words["book"] = {s.word("周度游历", .3, .12), s.word("本周游历值已满", .1, .8, .22)};
        bool book = false;
        int claims = 0;
        s.action = [&](auto e) {
            if (s.keyUp(e, 0x3b)) {
                s.scene = "book";
                book = true;
            }
            if (s.leftUp(e) && s.scene == "book") {
                const auto enter = gamePoint(s.size, .246, .486);
                if ((s.pointer - enter).manhattanLength() < 5)
                    fail("游历值已满仍点击开始乐园");
                const auto claim = gamePoint(s.size, .927, .893);
                if ((s.pointer - claim).manhattanLength() < 5)
                    ++claims;
            }
        };
        s.show("world");
        Garden(s.c, s.root).run();
        QVERIFY(book);
        QCOMPARE(claims, 2);
        QVERIFY(s.input.idle());
    }
    void weeklyOverviewCounterSurvivesIsolatedDigitOcrFailure_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("counter");
        QTest::addColumn<int>("expected");
        for (const auto size : {QSize(1280, 720), QSize(1920, 1080), QSize(2560, 1440)})
            for (const auto &counter : {QString("0"), QString("3000"), QString("6,000"), QString(""), QString("6001"), QString("5900/6000"), QString("6001/6000")}) {
                const auto name = QString::number(size.height()) + '-' + (counter.isEmpty() ? "missing" : counter);
                QTest::newRow(qPrintable(name)) << size << counter
                    << (counter.isEmpty() || counter.startsWith("6001") ? -1 : QString(counter).section('/', 0, 0).remove(',').toInt());
            }
    }
    void weeklyOverviewCounterSurvivesIsolatedDigitOcrFailure() {
        QFETCH(QSize, size);
        QFETCH(QString, counter);
        QFETCH(int, expected);
        Scenes s(size);
        s.frame("book", {"gray_book_quest"});
        s.words["book"] = {s.word("周度游历", .3, .12), s.word(counter, .195, .84, .06, .045),
                           s.word("游历值", .195, .9, .06), s.word("6000", .88, .9, .05),
                           s.word("3000-6000", .27, .68)};
        // Recorded PP-OCR behavior: isolated zero is missed in the small crop,
        // but detected when the complete horizontal reward strip is available.
        s.textOverride = [&](QRect area, QVector<TextLine> lines) {
            if (area.width() < size.width() / 2)
                lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const auto &line) {
                    return line.text == counter;
                }), lines.end());
            return lines;
        };
        s.show("book");
        Garden garden(s.c, s.root);
        QCOMPARE(garden.weeklyProgress(), expected < 0 ? std::optional<int>{} : std::optional(expected));
        QCOMPARE(garden.weeklyObservation()["weekly_heading"].toBool(), true);
        QCOMPARE(s.clicks(), 0);
        // Both tab headings remain visible on the daily page. Its activity
        // number must not become weekly progress when selecting the tab failed.
        for (auto &line : s.words["book"])
            if (line.text == "游历值") line.text = "活跃度";
        s.c.refresh();
        if (!counter.contains('/')) QVERIFY(!garden.weeklyProgress());
        // A bare number or reward scale without the weekly page heading must
        // not permit another run, including an apparently valid 6000 counter.
        s.words["book"].removeFirst();
        s.c.refresh();
        QVERIFY(!garden.weeklyProgress());
    }
    void weeklyTabRetriesBeforeClaimingAndDoesNotStartCompletedRound() {
        Scenes s;
        s.frame("book", {"gray_book_quest"});
        int opens = 0, tabs = 0, claims = 0;
        s.action = [&](auto e) {
            if (s.keyUp(e, Input::keyCode("esc"))) s.scene = "world";
            if (s.keyUp(e, Input::keyCode("f2"))) { s.scene = "book"; ++opens; }
            if (!s.leftUp(e) || s.scene != "book") return;
            const auto nearPoint = [&](double x, double y) {
                return (s.pointer - gamePoint(s.size, x, y)).manhattanLength() < 10;
            };
            if (nearPoint(.343, .129) && ++tabs == 2)
                s.words["book"] = {s.word("周度游历", .3, .12), s.word("本周游历值已满", .1, .8, .22)};
            if (nearPoint(.927, .893)) {
                if (tabs < 2) fail("周常页面确认前点击领奖");
                ++claims;
            }
            if (nearPoint(.246, .486)) fail("周常完成后仍开始下一轮");
        };
        s.show("world");
        Garden(s.c, s.root).run();
        QCOMPARE(opens, 1); // Retrying the weekly tab reuses the already open guide.
        QCOMPARE(tabs, 2);
        QCOMPARE(claims, 2);
        QVERIFY(s.input.idle());
    }
    void weeklyUnknownProgressPreservesPageAndOcrBeforeDailyRecovery() {
        Scenes s;
        s.frame("book", {"gray_book_quest"});
        s.words["book"] = {s.word("周度游历", .3, .12), s.word("游历值", .195, .9, .06),
                           s.word("6000", .88, .9, .05)};
        bool saved = false;
        s.c.diagnostic = [&](QString, QJsonObject event) {
            QCOMPARE(s.scene, QString("book"));
            QCOMPARE(s.c.task, QString("GardenTask"));
            QVERIFY(event["weekly_observation"].toObject()["weekly_heading"].toBool());
            QVERIFY(!event["weekly_observation"].toObject().contains("progress"));
            saved = true;
        };
        s.action = [&](auto e) {
            if (s.keyUp(e, Input::keyCode("f2"))) s.scene = "book";
            if (s.keyUp(e, Input::keyCode("esc"))) s.scene = "world";
            if (!s.leftUp(e) || s.scene != "book") return;
            for (const auto point : {gamePoint(s.size, .246, .486), gamePoint(s.size, .927, .893)})
                if ((s.pointer - point).manhattanLength() < 10)
                    fail("未识别当前游历值仍点击开始或领奖");
        };
        s.show("world");
        QVERIFY_EXCEPTION_THROWN(Garden(s.c, s.root).run(), NavigationFailure);
        QVERIFY(saved);
        QCOMPARE(s.scene, QString("book"));
        QVERIFY(s.input.idle());
    }
    void shopBuysRecommendedThenInOrderReservesTenAndStopsOnUncertainDebit_data() {
        QTest::addColumn<bool>("confirmed");
        QTest::newRow("confirmed") << true;
        QTest::newRow("unconfirmed") << false;
    }
    void shopBuysRecommendedThenInOrderReservesTenAndStopsOnUncertainDebit() {
        QFETCH(bool, confirmed);
        Scenes s;
        s.frame("shop", {"garden_shop_close"});
        const auto base = s.frames["shop"].clone();
        const QVector<int> prices{15, 40, 10, 5, 25, 80, 90, 90};
        int balance = 65, selected = -1, closeCount = 0;
        QSet<int> sold;
        QVector<int> bought;
        auto badge = readImage(s.root + "/assets/dualpc/garden_recommended.png");
        cv::Mat crop, gray;
        cv::cvtColor(badge(cv::Rect(6, 6, 35, 36)), gray, cv::COLOR_BGR2GRAY);
        cv::resize(gray, gray, {pixelRound(35 * .72), pixelRound(36 * .72)});
        cv::cvtColor(gray, crop, cv::COLOR_GRAY2BGR);
        const auto update = [&] {
            s.frames["shop"] = base.clone();
            auto &image = s.frames["shop"];
            for (int i = 0; i < 8; ++i) {
                const double x = .198 + .080 * (i % 6), row = i / 6;
                auto box = gameBox(image, x + .006, .372 + .191 * row, x + .032, .400 + .191 * row);
                image(cv::Rect(box.x(), box.y(), box.width(), box.height()))
                    .setTo(cv::Scalar(sold.contains(i) ? 99 : i + 40, 23, 31));
                if (i == 2 && !sold.contains(i))
                    crop.copyTo(image(cv::Rect(pixelRound((x + .014) * image.cols),
                                               pixelRound((.302 - .07) * image.rows), crop.cols, crop.rows)));
            }
            s.words["shop"] = {s.word(QString::number(balance), .70, .045, .03)};
            if (selected >= 0)
                s.words["shop"] << s.word(sold.contains(selected) ? "已售罄"
                                                                  : QString("购买 %1").arg(prices[selected]),
                                          .70, .68, .1);
        };
        s.scaledText = [&](const cv::Mat &image, QRect area) -> QVector<TextLine> {
            const int i = image.at<cv::Vec3b>(0, 0)[0] - 40;
            return i >= 0 && i < 8 ? QVector<TextLine>{{QString::number(prices[i]), area, .99}}
                                   : QVector<TextLine>{};
        };
        s.action = [&](auto e) {
            if (!s.leftUp(e))
                return;
            const auto close = s.templates.box("garden_shop_close", s.size);
            if (close.contains(s.pointer)) {
                ++closeCount;
                s.scene = "world";
                return;
            }
            if (s.pointer.y() >= .66 * s.size.height()) {
                if (selected < 0 || sold.contains(selected))
                    fail("没有有效商品时执行购买");
                bought << selected;
                if (confirmed) {
                    balance -= prices[selected];
                    if (balance < 10)
                        fail("商店花掉了预留的 10 币");
                    sold.insert(selected);
                }
            } else {
                const int row = s.pointer.y() > .4 * s.size.height() ? 1 : 0;
                selected = pixelRound((double(s.pointer.x()) / s.size.width() - .198) / .080) + row * 6;
                if (selected < 0 || selected >= 8)
                    fail("商店商品点击位置无效");
            }
            update();
        };
        update();
        s.show("shop");
        const auto count = Garden(s.c, s.root).shop();
        QCOMPARE(bought, confirmed ? QVector<int>({2, 0, 3, 4}) : QVector<int>({2}));
        QCOMPARE(count, confirmed ? 4 : 0);
        QCOMPARE(balance, confirmed ? 10 : 65);
        QCOMPARE(closeCount, 1);
        QVERIFY(s.input.idle());
    }
    void remoteWeeklyEventWaitsForConfirmationAndReturnsToWeeklyRewards_data() {
        QTest::addColumn<bool>("cloud");
        QTest::newRow("remote-desktop") << false;
        QTest::newRow("cloud") << true;
    }
    void remoteWeeklyEventWaitsForConfirmationAndReturnsToWeeklyRewards() {
        QFETCH(bool, cloud);
        Scenes s;
        s.c.streamedCapture = !cloud;
        s.c.browserCapture = cloud;
        s.frame("event", {});
        s.frame("opening", {});
        s.frame("confirm", {});
        s.frame("finish", {"garden_next_day"});
        s.frame("book", {"gray_book_quest"});
        s.words["book"] = {s.word("周度游历", .3, .12), s.word("本周游历值已满", .1, .8, .22)};
        const auto paint = [&](const QString &page, const QString &feature, const QPoint &offset) {
            const auto box = s.templates.box(feature, s.size).translated(offset);
            auto icon = s.templates.pattern(feature, s.size);
            if (icon.channels() == 1)
                cv::cvtColor(icon, icon, cv::COLOR_GRAY2BGR);
            icon.copyTo(s.frames[page](cv::Rect(box.x(), box.y(), box.width(), box.height())));
            return box.center();
        };
        paint("event", "garden_not_interested", {12, 24});
        const auto last = paint("event", "garden_not_interested", {12, 287});
        const auto confirm = paint("confirm", "garden_not_interested_confirm", {17, 5});
        const auto back = paint("finish", "a_garden_back", {16, 4});
        paint("finish", "a_garden_restart", {16, 4});
        for (const auto &page : {"event", "confirm", "finish"}) {
            std::vector<uchar> bytes;
            cv::imencode(".jpg", s.frames[page], bytes, {cv::IMWRITE_JPEG_QUALITY, 48});
            s.frames[page] = cv::imdecode(bytes, cv::IMREAD_COLOR);
        }
        int choices = 0, confirmations = 0, returns = 0;
        double readyAt = -1;
        s.clock.tick = [&] {
            if (s.scene == "opening" && s.clock.now() >= readyAt)
                s.scene = "confirm";
        };
        s.action = [&](auto event) {
            if (s.keyUp(event, Input::keyCode("f2"))) {
                s.scene = "book";
                return;
            }
            if (!s.leftUp(event))
                return;
            const auto at = [&](QPoint point) { return (s.pointer - point).manhattanLength() < 12; };
            if (s.scene == "event" && at(last)) {
                ++choices;
                s.scene = "opening";
                readyAt = s.clock.now() + 3.6;
            } else if (s.scene == "confirm" && at(confirm)) {
                ++confirmations;
                s.scene = "finish";
            } else if (s.scene == "finish" && (s.pointer - back).manhattanLength() < 24) {
                ++returns;
                s.scene = "world";
            } else if (s.scene != "book") {
                fail("远程周常点错特殊事件选项、未等确认出现，或未优先退出结算页");
            }
        };
        s.show("event");
        QVERIFY(!s.c.find("garden_not_interested", {.vertical = .4}));
        try {
            Garden(s.c, s.root).run();
        } catch (const std::exception &error) {
            QFAIL(qPrintable(QString("%1 · %2 · (%3, %4)")
                .arg(QString::fromUtf8(error.what()), s.scene).arg(s.pointer.x()).arg(s.pointer.y())));
        }
        QCOMPARE(choices, 1);
        QCOMPARE(confirmations, 1);
        QCOMPARE(returns, 1);
        QCOMPARE(s.scene, QString("book"));
    }
    void weeklyStageObjectiveCanResumeWithTheCenteredConfirm_data() {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("replayVariable");
        QTest::addColumn<bool>("isStageObjective");
        QTest::addColumn<QString>("locale");
        QTest::newRow("card-objective") << "card" << "" << true << "zh_CN";
        QTest::newRow("remote-objective") << "remote" << "" << true << "zh_TW";
        QTest::newRow("local-objective") << "local" << "" << true << "en_US";
        QTest::newRow("generic-confirm") << "card" << "" << false << "zh_CN";
        QTest::newRow("captured-dxgi-objective") << "remote" << "OKWW_GARDEN_STAGE_DXGI_REPLAY" << true << "zh_CN";
        QTest::newRow("captured-nv12-objective") << "card" << "OKWW_GARDEN_STAGE_NV12_REPLAY" << true << "zh_CN";
    }
    void weeklyStageObjectiveCanResumeWithTheCenteredConfirm() {
        QFETCH(QString, source);
        QFETCH(QString, replayVariable);
        QFETCH(bool, isStageObjective);
        QFETCH(QString, locale);
        Scenes s;
        s.c.streamedCapture = source != "card";
        s.c.desktopRecognitionMode = source == "local" ? "local" : "remote";
        s.frame("dialog", {"garden_confirm"});
        s.frame("finish", {"a_garden_back", "a_garden_restart"});
        s.frame("book", {"gray_book_quest"});
        s.words["book"] = {s.word("周度游历", .3, .12), s.word("本周游历值已满", .1, .8, .22)};
        const auto confirm = s.word(locale == "en_US" ? "Confirm" : locale == "zh_TW" ? "確認" : "确认",
            .48, .64, .04, .042);
        QString heading = "乐园阶段1/7目标", body = "本阶段天数";
        if (locale == "en_US") {
            heading = "Garden Stage 2 / 7 Objectives";
            body = "Please complete the current stage objectives.";
        } else if (locale == "zh_TW") {
            heading = "樂園階段 3／7 目標";
            body = "本階段天數";
        }
        s.words["dialog"] = {confirm, s.word(body, .276, .415, .1, .036),
            s.word(isStageObjective ? heading : QStringLiteral("乐园商店"), .415, .205, .21, .056)};
        std::unique_ptr<Ocr> ocr;
        if (!replayVariable.isEmpty()) {
            const auto sample = qEnvironmentVariable(replayVariable.toLatin1().constData());
            const auto models = qEnvironmentVariable("OKWW_REPLAY_OCR_MODELS");
            if (sample.isEmpty() || models.isEmpty())
                QSKIP("Set the saved Garden stage frame and OCR model directory");
            s.frames["dialog"] = readImage(sample);
            QVERIFY(!s.frames["dialog"].empty());
            ocr = std::make_unique<Ocr>(models);
            s.textOverride = [&](QRect area, QVector<TextLine> current) {
                return s.scene == "dialog" ? ocr->read(s.frames[s.scene], area, .75) : current;
            };
        }
        int confirmed = 0;
        s.action = [&](const QJsonObject &event) {
            if (s.keyUp(event, Input::keyCode("esc")) && s.scene == "dialog")
                s.scene = "world";
            if (s.keyUp(event, Input::keyCode("f2")))
                s.scene = "book";
            if (!s.leftUp(event))
                return;
            if (s.scene == "dialog") {
                if (!isStageObjective || !confirm.box.contains(s.pointer))
                    fail("周常误点通用确认，或未点击识别到的阶段目标按钮");
                ++confirmed;
                s.scene = "finish";
            } else if (s.scene == "finish") {
                if (!s.templates.box("a_garden_back", s.size).contains(s.pointer))
                    fail("周常未从结算返回");
                s.scene = "world";
            }
        };
        s.show("dialog");
        QVERIFY(!s.c.find("garden_new_stage"));
        Garden(s.c, s.root).run();
        QCOMPARE(confirmed, isStageObjective ? 1 : 0);
        QCOMPARE(s.scene, QString("book"));
        QVERIFY(s.input.idle());
    }
    void weeklyRoundUsesMaxAndChecksSkillEachTurnThenReturnsToWeeklyRewards() {
        Scenes s;
        s.frame("day", {"garden_next_day"});
        s.frame("blessing", {});
        s.frame("finish", {"a_garden_back", "a_garden_restart"});
        s.frame("book", {"gray_book_quest"});
        s.words["book"] = {s.word("周度游历", .3, .12), s.word("本周游历值已满", .1, .8, .22)};
        int day = 1, speed = 1, opened = 0, used = 0, claims = 0, advanced = 0;
        const auto update = [&] {
            const auto stage = s.word(QString("阶段1/7 第%1天").arg(day), .03, .11, .18);
            s.words["day"] = {stage, s.word(speed < 3 ? QString("x%1").arg(speed) : "MAX", .64, .04, .04)};
            s.words["blessing"] = {stage, s.word("使用祝福", .07, .72, .10),
                                   s.word(QString("剩余次数：%1").arg(day == 1 ? 1 : 0), .07, .77, .10)};
        };
        s.action = [&](auto e) {
            if (s.keyUp(e, Input::keyCode("f2"))) {
                s.scene = "book";
                return;
            }
            if (!s.leftUp(e))
                return;
            const auto nearPoint = [&](double x, double y) {
                return (s.pointer - gamePoint(s.size, x, y)).manhattanLength() < 12;
            };
            if (s.scene == "day") {
                if (s.pointer.y() < .1 * s.size.height())
                    ++speed;
                else if (nearPoint(.18, .785)) {
                    ++opened;
                    s.scene = "blessing";
                } else if (s.templates.box("garden_next_day", s.size).contains(s.pointer)) {
                    if (speed != 3 || opened != day)
                        fail("进入下一天前未完成倍速与技能检查");
                    ++advanced;
                    if (++day > 2)
                        s.scene = "finish";
                } else
                    fail("周常主界面点击位置不符合预期");
            } else if (s.scene == "blessing") {
                if (day == 1 && s.pointer.y() < .77 * s.size.height()) {
                    ++used;
                    s.scene = "day";
                } else if (day == 2 && nearPoint(.5, .8))
                    s.scene = "day";
                else
                    fail("无次数时错误使用祝福或未关闭面板");
            } else if (s.scene == "finish") {
                if (!s.templates.box("a_garden_back", s.size).contains(s.pointer))
                    fail("完成后直接重开，未返回检查周任务");
                s.scene = "world";
            } else if (s.scene == "book") {
                if (nearPoint(.246, .486))
                    fail("游历值已满后又开始一轮");
                if (nearPoint(.927, .893))
                    ++claims;
            }
            update();
        };
        update();
        s.show("day");
        Garden(s.c, s.root).run();
        QCOMPARE(speed, 3);
        QCOMPARE(opened, 2);
        QCOMPARE(used, 1);
        QCOMPARE(advanced, 2);
        QCOMPARE(claims, 2);
        QCOMPARE(s.scene, QString("book"));
        QVERIFY(s.input.idle());
    }
    void completedDailyClaimsMailPassAndWeeklyWithoutSpendingOrStartingCombat() {
        Scenes s;
        s.frame("book", {"gray_book_quest"});
        s.frame("pass", {});
        s.frame("menu", {});
        s.frame("mail", {});
        s.words["pass"] = {s.word("50", .23, .16, .03)};
        const auto dailyWords = QVector<TextLine>{s.word("活跃度", .15, .12), s.word("活跃度", .195, .91),
            s.word("180/180", .2, .4), s.word("100", .2, .85, .035)};
        s.words["book"] = dailyWords;
        for (auto key : {"Tacet Suppression Count", "Forgery Challenge Count", "Simulation Challenge Count"})
            s.profile.set("DailyTask2", key, 0);
        s.profile.set("DailyTask2", "Farm Nightmare Nest for Daily Echo", false);
        s.profile.set("DailyTask2", "Additional Tasks to Run After Daily Task",
                      QJsonArray{"Check Weekly Garden"});
        QStringList stages;
        QJsonArray firstPlan, finalPlan;
        s.c.progress = [&](QJsonObject patch) {
            if (!patch.contains("flow")) return;
            if (firstPlan.isEmpty()) firstPlan = patch["flow"].toArray();
            finalPlan = patch["flow"].toArray();
        };
        int mailClaims = 0, passClaims = 0, weeklyClaims = 0;
        bool weekly = false;
        s.c.info = [&](QString key, QString value) {
            if (key == "当前任务")
                stages << value;
        };
        s.action = [&](auto e) {
            if (s.keyUp(e, Input::keyCode("f2"))) {
                weekly = false;
                s.words["book"] = dailyWords;
                s.scene = "book";
            }
            if (s.keyUp(e, Input::keyCode("esc")))
                s.scene = s.scene == "world" ? "menu" : "world";
            if (!s.leftUp(e))
                return;
            const auto nearPoint = [&](double x, double y) {
                return (s.pointer - gamePoint(s.size, x, y)).manhattanLength() < 10;
            };
            if (s.scene == "world" && nearPoint(.86, .05))
                s.scene = "pass";
            else if (s.scene == "menu" && nearPoint(.64, .95))
                s.scene = "mail";
            else if (s.scene == "mail" && nearPoint(.14, .9))
                ++mailClaims;
            else if (s.scene == "pass" && nearPoint(.68, .91))
                ++passClaims;
            else if (s.scene == "book") {
                if (nearPoint(.343, .129)) {
                    weekly = true;
                    s.words["book"] = {s.word("周度游历", .3, .12), s.word("本周游历值已满", .1, .8, .22)};
                }
                if (weekly && nearPoint(.927, .893))
                    ++weeklyClaims;
                if (weekly && nearPoint(.246, .486))
                    fail("周任务已完成仍进入乐园");
            }
        };
        s.show("world");
        CombatSession combat(s.c, s.root, s.directory.path());
        EchoDetector detector(s.root + "/assets/echo_model/echo.onnx");
        Daily(s.c, combat, detector, s.root, s.directory.path()).run(true);
        QCOMPARE(stages,
                 QStringList({"检查每日目标与奖励", "领取每日奖励", "检查每日目标", "每日奖励", "邮件", "先约电台", "周常乐园", "每日任务已完成"}));
        QCOMPARE(mailClaims, 1);
        QCOMPARE(passClaims, 2);
        QCOMPARE(weeklyClaims, 2);
        QCOMPARE(firstPlan.size(),7);
        QCOMPARE(finalPlan.size(),7);
        QCOMPARE(firstPlan.last().toObject()["name"].toString(),QString("周常乐园"));
        for (auto value : firstPlan) QCOMPARE(value.toObject()["state"].toString(),QString("pending"));
        for (auto value : finalPlan) {
            const auto step=value.toObject();
            QCOMPARE(step["state"].toString(),step["id"]=="完成每日目标" ? QString("skipped") : QString("completed"));
        }
        QVERIFY(s.input.idle());
        QVERIFY(!QFile::exists(s.directory.path() + "/configs-dualpc/DailyStaminaUsage.json"));
    }
    void dailyReselectsActivityWhenCaptureCardStartsOnMaterials() {
        Scenes s;
        const auto reported = qEnvironmentVariable("OKWW_DAILY_MATERIALS_REPLAY");
        s.frame("materials", {"gray_book_quest", "gray_book_boss_highlight"});
        if (!reported.isEmpty()) {
            const auto image = readImage(reported);
            QVERIFY(!image.empty());
            s.frames["materials"] = image;
        }
        s.frame("activity", {"gray_book_quest"});
        s.words["materials"] = {s.word("素材获取", .054, .045, .065)};
        s.words["activity"] = {s.word("活跃度", .15, .12), s.word("活跃度", .195, .91),
                                s.word("100", .195, .843, .035)};
        int questClicks = 0, guideHotkeys = 0;
        s.action = [&](const auto &event) {
            if (s.keyUp(event, Input::keyCode("f2"))) ++guideHotkeys;
            if (!s.leftUp(event) || s.scene != "materials") return;
            QVERIFY((s.pointer - QPoint(76, 190)).manhattanLength() < 24);
            if (++questClicks == 2) s.scene = "activity";
        };
        s.c.info = [&](const QString &key, const QString &value) {
            if (key == "每日活跃度" && value == "100") throw Cancelled();
        };
        s.show("materials");
        CombatSession combat(s.c, s.root, s.directory.path());
        EchoDetector detector(s.root + "/assets/echo_model/echo.onnx");
        QVERIFY_THROWS_EXCEPTION(Cancelled, Daily(s.c, combat, detector, s.root, s.directory.path()).run(true));
        QCOMPARE(questClicks, 2);
        QCOMPARE(guideHotkeys, 0);
    }
    void unrecognizedDailyProgressDoesNotSpendOrStartExtras() {
        Scenes s;
        s.frame("book",{"gray_book_quest"});
        s.words["book"]={s.word("活跃度",.15,.12),s.word("活跃度",.195,.91),
            s.word("0/180",.2,.4),s.word("吸收1个声骸 0/1",.2,.55,.32)};
        s.profile.set("DailyTask2","Use Stamina Cubes for Daily",false);
        s.profile.set("DailyTask2","Additional Tasks to Run After Daily Task",QJsonArray{"Auto Farm all Nightmare Nest","Check Weekly Garden"});
        QStringList stages;
        QJsonObject diagnostic;
        QString diagnosticScene;
        s.c.info=[&](QString key,QString value) { if (key=="当前任务") stages.append(value); };
        s.c.diagnostic=[&](QString,QJsonObject event) { diagnostic=event; diagnosticScene=s.scene; };
        s.action=[&](auto event) {
            if (s.keyUp(event,Input::keyCode("f2"))) s.scene="book";
            if (s.keyUp(event,Input::keyCode("esc"))) s.scene="world";
            if (s.leftUp(event) && s.scene=="book" &&
                (s.pointer-gamePoint(s.size,.930,.882)).manhattanLength()<10) fail("未确认每日页面就点击领奖");
        };
        s.show("world");
        CombatSession combat(s.c,s.root,s.directory.path());
        EchoDetector detector(s.root+"/assets/echo_model/echo.onnx");
        QVERIFY_THROWS_EXCEPTION(std::runtime_error,Daily(s.c,combat,detector,s.root,s.directory.path()).run(true));
        QCOMPARE(diagnostic["daily_points"].toInt(),-1);
        QCOMPARE(diagnosticScene,QString("book"));
        QVERIFY(!diagnostic["daily_observation"].toObject()["reward_strip_lines"].toArray().isEmpty());
        QCOMPARE(stages,QStringList{"检查每日目标与奖励"});
        QVERIFY(s.clock.time<30);
        QVERIFY(!stages.contains("获取每日声骸 · 残像聚落"));
        QVERIFY(!stages.contains("清理聚落")); QVERIFY(!stages.contains("周常乐园"));
        QVERIFY(!QFile::exists(s.directory.path()+"/configs-dualpc/DailyStaminaUsage.json"));
    }
    void dailyCounterUsesWideStripAndRejectsMilestonesOrWeekly_data() {
        QTest::addColumn<QSize>("dimensions");
        QTest::addColumn<QString>("label");
        QTest::addColumn<int>("points");
        for (const auto size : {QSize(1280,720),QSize(1920,1080),QSize(2560,1440)}) {
            for (const int value : {0,80,100,-1})
                QTest::newRow(qPrintable(QString::number(size.height())+"-"+QString::number(value)))
                    << size << QString("活跃度") << value;
            QTest::newRow(qPrintable(QString::number(size.height())+"-weekly"))
                << size << QString("游历值") << -2;
        }
    }
    void dailyCounterUsesWideStripAndRejectsMilestonesOrWeekly() {
        QFETCH(QSize,dimensions); QFETCH(QString,label); QFETCH(int,points);
        Scenes s(dimensions);
        s.words["blank"]={s.word("活跃度",.15,.12),s.word("周度游历",.3,.12),
            s.word(label,.195,.91),s.word("100",.86,.91,.035),s.word("20",.35,.91,.035)};
        if (points!=-1) s.words["blank"].append(s.word(QString::number(std::max(0,points)),.195,.843,.025));
        // Actual PP-OCR misses the yellow isolated 0 in the old narrow crop.
        s.textOverride=[&](QRect area,QVector<TextLine> words) {
            if (area.top()>=.78*s.size.height() && area.width()<.8*s.size.width()) return QVector<TextLine>{};
            return words;
        };
        s.show("blank");
        QJsonObject observation;
        const auto progress=observeDailyProgress(s.c,&observation);
        QCOMPARE(progress.points,points==-2?-1:points);
        QCOMPARE(observation["page_confirmed"].toBool(),points!=-2);
        QVERIFY(!observation["reward_strip_lines"].toArray().isEmpty());
        QVERIFY(s.events.isEmpty());
    }
    void dailyZeroClaimsCompletedObjectiveBeforeSpendingAndDoesNotClickStaleRow_data() {
        QTest::addColumn<bool>("acknowledged");
        QTest::newRow("acknowledged") << true;
        QTest::newRow("stale-remote-video") << false;
    }
    void dailyZeroClaimsCompletedObjectiveBeforeSpendingAndDoesNotClickStaleRow() {
        QFETCH(bool,acknowledged);
        Scenes s;
        s.frame("book",{"gray_book_quest"}); s.frame("reward",{});
        auto dailyWords=[&](int points) { return QVector<TextLine>{s.word("活跃度",.15,.12),
            s.word("活跃度",.195,.91),s.word(QString::number(points),.195,.843,.035),
            s.word("0/180",.2,.4),s.word("吸收声骸 1/1",.2,.55,.3)}; };
        s.words["book"]=dailyWords(0);
        s.words["book"].append(s.word("领取",.86,.23,.04));
        s.words["reward"]={s.word("获得",.46,.23),s.word("点击空白处继续",.42,.87,.2)};
        int objectiveClaims=0,earlyClaims=0;
        QString diagnosticScene;
        s.c.diagnostic=[&](QString,QJsonObject) { diagnosticScene=s.scene; };
        s.c.info=[&](QString key,QString value) {
            if (key=="当前任务" && value=="补做体力目标") throw Cancelled();
        };
        s.action=[&](auto event) {
            if (s.keyUp(event,Input::keyCode("f2"))) s.scene="book";
            if (s.keyUp(event,Input::keyCode("esc"))) s.scene="world";
            if (!s.leftUp(event)) return;
            const auto at=[&](double x,double y) { return (s.pointer-gamePoint(s.size,x,y)).manhattanLength()<12; };
            if (s.scene=="book" && at(.88,.245)) {
                ++objectiveClaims;
                if (acknowledged) s.words["book"]=dailyWords(20);
            } else if (s.scene=="book" && at(.392,.889)) {
                if (!objectiveClaims) fail("目标尚未领取就点击活跃度奖励");
                ++earlyClaims; s.scene="reward";
            } else if (s.scene=="reward" && at(.5,.89)) s.scene="book";
            else if (s.scene=="book" && at(.926,.889)) fail("只有20活跃度却点击100分宝箱");
        };
        s.show("world");
        CombatSession combat(s.c,s.root,s.directory.path());
        EchoDetector detector(s.root+"/assets/echo_model/echo.onnx");
        if (acknowledged) {
            QVERIFY_THROWS_EXCEPTION(Cancelled,Daily(s.c,combat,detector,s.root,s.directory.path()).run(true));
            QCOMPARE(earlyClaims,1);
        } else {
            QVERIFY_THROWS_EXCEPTION(std::runtime_error,Daily(s.c,combat,detector,s.root,s.directory.path()).run(true));
            QCOMPARE(earlyClaims,0); QCOMPARE(diagnosticScene,QString("book"));
        }
        QCOMPARE(objectiveClaims,1);
        QVERIFY(s.clock.time<40);
        QVERIFY(!QFile::exists(s.directory.path()+"/configs-dualpc/DailyStaminaUsage.json"));
    }
    void dailyRewardsPrecedeConfiguredFarmingAndOnlyMissingEchoRunsEarly_data() {
        QTest::addColumn<bool>("enhanced");
        QTest::addColumn<int>("points");
        QTest::addColumn<QString>("next");
        QTest::newRow("complete-basic") << false << 100 << QString("清理聚落");
        QTest::newRow("complete-enhanced") << true << 100 << QString("清理体力 · 无音区");
        QTest::newRow("one-echo-basic") << false << 80 << QString("获取每日声骸 · 残像聚落");
        QTest::newRow("one-echo-enhanced") << true << 80 << QString("获取每日声骸 · 残像聚落");
    }
    void dailyRewardsPrecedeConfiguredFarmingAndOnlyMissingEchoRunsEarly() {
        QFETCH(bool,enhanced); QFETCH(int,points); QFETCH(QString,next);
        Scenes s;
        s.frame("book",{"gray_book_quest"});
        s.words["book"]={s.word("活跃度",.15,.12),s.word("活跃度",.195,.91),
            s.word("0/180",.2,.4),s.word("吸收1个声骸 0/1",.2,.55,.32),s.word(QString::number(points),.2,.85,.035)};
        const QString id=enhanced?"DailyTask2":"DailyTask";
        s.profile.set(id,"Use Stamina Cubes for Daily",false);
        s.profile.set(id,"Additional Tasks to Run After Daily Task",QJsonArray{"Auto Farm all Nightmare Nest","Check Weekly Garden"});
        s.profile.set("NightmareNestTask","Which to Farm",QJsonArray{"Tacet Discord Nest"});
        if (enhanced) s.profile.set(id,"Tacet Suppression Count",9999);
        int claims=0;
        QStringList stages;
        s.c.info=[&](QString key,QString value) {
            if (key!="当前任务") return;
            stages.append(value);
            if (value==next) {
                if (!claims) fail("执行刷取任务前没有先领取可用每日奖励");
                throw Cancelled();
            }
        };
        const int tier = qMin(5, points / 20);
        s.action=[&](auto e) {
            if (s.keyUp(e,Input::keyCode("f2"))) s.scene="book";
            if (s.keyUp(e,Input::keyCode("esc"))) s.scene="world";
            if (s.leftUp(e) && s.scene=="book" &&
                (s.pointer-gamePoint(s.size,.392 + (tier - 1) * .1335,.889)).manhattanLength()<10) ++claims;
        };
        s.show("world");
        CombatSession combat(s.c,s.root,s.directory.path());
        EchoDetector detector(s.root+"/assets/echo_model/echo.onnx");
        QVERIFY_THROWS_EXCEPTION(Cancelled,Daily(s.c,combat,detector,s.root,s.directory.path()).run(enhanced));
        QCOMPARE(claims,1);
        QCOMPARE(stages.last(),next);
        QVERIFY(!stages.contains("补做体力目标"));
        QVERIFY(!stages.contains("周常乐园"));
        if (points==100) QVERIFY(!stages.contains("获取每日声骸 · 残像聚落"));
        QVERIFY(!QFile::exists(s.directory.path()+"/configs-dualpc/DailyStaminaUsage.json"));
    }
    void combatRoundDistinguishesVictoryInterruptionDeathAndCancellation_data() {
        QTest::addColumn<QString>("scenario");
        for (auto name : {"complete", "resume", "retry-exhausted", "death", "cancel"})
            QTest::newRow(name) << QString(name);
    }
    void realtimeInterruptionDoesNotRunCombatEndHealerSwitch() {
        Scenes s;
        s.clock.minimumStep = .02;
        s.frame("fight", {"has_target", "char_2_text", "char_3_text", "world_earth_icon"});
        const QStringList names{"char_mortefi", "char_baizhi", "char_verina"};
        for (int i = 0; i < names.size(); ++i) {
            auto pattern = s.templates.pattern(names[i], s.size);
            if (pattern.channels() == 1) cv::cvtColor(pattern, pattern, cv::COLOR_GRAY2BGR);
            const auto area = s.templates.box(QString("box_char_%1").arg(i+1), s.size);
            pattern.copyTo(s.frames["fight"](cv::Rect(area.x(), area.y(), pattern.cols, pattern.rows)));
        }
        s.c.task = "AutoCombatTask";
        s.profile.set("AutoCombatTask", "_enabled", true);
        s.profile.set("AutoCombatTask", "Switch to Healer before and after Combat", false);
        s.show("fight");
        CombatSession combat(s.c, s.root, s.directory.path());
        int eventsAtInterruption = -1;
        combat.onCombatCheck = [&]() -> bool {
            eventsAtInterruption = s.events.size();
            s.profile.set("AutoCombatTask", "Switch to Healer before and after Combat", true);
            throw CombatInterrupted("temporary observation interruption");
        };
        QVERIFY(combat.runAutoCombat());
        QCOMPARE(combat.characters().size(), 3);
        QCOMPARE(combat.characters()[0]->state.className, QString("Mortefi"));
        QCOMPARE(combat.characters()[1]->state.role, Role::Healer);
        QVERIFY(eventsAtInterruption >= 0);
        for (int i = eventsAtInterruption; i < s.events.size(); ++i)
            QVERIFY2(s.events[i]["op"] == "release", "Interrupted combat sent a cleanup key or click");
        QVERIFY(!s.c.state->inCombat);
        QVERIFY(s.input.idle());
    }
    void downedTeammateTrialSwitchHandlesAllBranches_data() {
        QTest::addColumn<QString>("scenario");
        for (auto name : {"brief-flicker", "alive-switches", "potion-popup", "no-potion-fail", "auto-combat-ignored"})
            QTest::newRow(name) << QString(name);
    }
    void downedTeammateTrialSwitchHandlesAllBranches() {
        QFETCH(QString, scenario);
        try {
        Scenes s;
        s.clock.minimumStep = .02;
        const QStringList names{"char_mortefi", "char_encore", "char_verina"};
        auto makeCombatFrame = [&](const QString &name, int curSlot, bool downed1) {
            QStringList items{"has_target", "world_earth_icon"};
            for (int j = 0; j < 3; ++j)
                if (j != curSlot)
                    items << QString("char_%1_text").arg(j + 1);
            s.frame(name, items);
            for (int i = 0; i < names.size(); ++i) {
                auto pattern = s.templates.pattern(names[i], s.size);
                if (pattern.channels() == 1) cv::cvtColor(pattern, pattern, cv::COLOR_GRAY2BGR);
                const auto area = s.templates.box(QString("box_char_%1").arg(i + 1), s.size);
                if (i == 1 && downed1) {
                    const int scaledTop = qRound(15 * s.size.height() / 1080.);
                    const int scaledH = qRound(48 * s.size.height() / 1080.);
                    const int hy = area.top() + qRound(79 * s.size.height() / 1080.);
                    const int hh = std::max(2, qRound(3 * s.size.height() / 1080.));
                    const int hx = area.left() - qRound(2 * s.size.height() / 1080.);
                    const int hw = qRound(78 * s.size.height() / 1080.);
                    cv::rectangle(s.frames[name], cv::Rect(area.left() + qRound(.20 * area.width()), area.top() + scaledTop,
                                  qRound(.74 * area.width()), scaledH), cv::Scalar(90, 90, 90), -1);
                    cv::rectangle(s.frames[name], cv::Rect(hx, hy, hw, hh), cv::Scalar(40, 40, 40), -1);
                } else {
                    pattern.copyTo(s.frames[name](cv::Rect(area.x(), area.y(), pattern.cols, pattern.rows)));
                }
            }
        };
        makeCombatFrame("combat0_downed", 0, true);
        makeCombatFrame("combat0_alive", 0, false);
        makeCombatFrame("combat1_alive", 1, false);
        makeCombatFrame("combat2_downed", 2, true);
        makeCombatFrame("combat2_alive", 2, false);
        s.frame("death", {});
        s.words["death"] = {s.word("选择复苏物品", .3, .2, .3), s.word("复苏", .6, .8)};
        s.profile.set("AutoCombatTask", "Switch to Healer before and after Combat", false);
        s.profile.set("AutoCombatTask", "_enabled", true);
        s.profile.set("Task Recovery", "Recovery Retry Limit", 1);

        int tapped2DuringTrial = 0, deadRecovered = 0, checks = 0;
        QStringList logs;
        s.c.info = [&](QString, QString text) { logs << text; };
        s.action = [&](auto e) {
            if (s.scene == "death" && s.keyUp(e, Input::keyCode("esc"))) {
                s.scene = "world";
                return;
            }
            if (e["op"] == "key" && !e["down"].toBool()) {
                const int code = e["code"].toInt();
                const bool isDownedScene = s.scene.endsWith("_downed");
                if (code == Input::keyCode("1")) {
                    s.scene = isDownedScene ? "combat0_downed" : "combat0_alive";
                } else if (code == Input::keyCode("3")) {
                    s.scene = isDownedScene ? "combat2_downed" : "combat2_alive";
                } else if (code == Input::keyCode("2")) {
                    if (isDownedScene)
                        ++tapped2DuringTrial;
                    if (!isDownedScene || scenario == "alive-switches")
                        s.scene = "combat1_alive";
                    else if (scenario == "potion-popup")
                        s.scene = "death";
                }
            }
        };

        s.show("combat0_alive");
        CombatSession combat(s.c, s.root, s.directory.path());
        combat.targetEnemyTimeout = .05;
        combat.onCombatCheck = [&] {
            ++checks;
            if (scenario == "brief-flicker") {
                const bool flicker = s.clock.time >= .2 && s.clock.time < .6;
                if (s.scene.startsWith("combat0")) s.scene = flicker ? "combat0_downed" : "combat0_alive";
                if (s.scene.startsWith("combat2")) s.scene = flicker ? "combat2_downed" : "combat2_alive";
            } else if (s.clock.time >= .2) {
                if (s.scene == "combat0_alive") s.scene = "combat0_downed";
                if (s.scene == "combat2_alive") s.scene = "combat2_downed";
            }
            if ((scenario == "brief-flicker" || scenario == "alive-switches" || scenario == "auto-combat-ignored") &&
                s.clock.time >= 4.2) {
                s.scene = "world";
            }
            return true;
        };

        if (scenario == "auto-combat-ignored") {
            s.c.task = "AutoCombatTask";
            QVERIFY(combat.runAutoCombat());
            QVERIFY(std::none_of(logs.begin(), logs.end(), [](const QString &m) { return m.contains("尝试切人确认"); }));
            QCOMPARE(deadRecovered, 0);
        } else {
            s.c.task = "FarmEchoTask";
            CombatOptions opts{.waitSeconds = 2, .required = true, .target = true, .useLiberation = false, .recover = [&] { ++deadRecovered; }};
            if (scenario == "potion-popup" || scenario == "no-potion-fail") {
                bool threwRevived = false;
                try {
                    combat.combatOnce(opts);
                } catch (const CharacterRevived &) {
                    threwRevived = true;
                } catch (const std::exception &e) {
                    QFAIL(qPrintable(QString("Unexpected: %1 | logs: %2").arg(e.what(), logs.join(" ; "))));
                }
                QVERIFY2(threwRevived, qPrintable(logs.join(" ; ")));
                QVERIFY2(tapped2DuringTrial >= 1, qPrintable(logs.join(" ; ")));
                QCOMPARE(deadRecovered, 1);
            } else if (scenario == "brief-flicker") {
                QVERIFY(combat.combatOnce(opts));
                QCOMPARE(tapped2DuringTrial, 0);
                QCOMPARE(deadRecovered, 0);
            } else if (scenario == "alive-switches") {
                QVERIFY(combat.combatOnce(opts));
                QVERIFY2(tapped2DuringTrial >= 1, qPrintable(logs.join(" ; ")));
                QCOMPARE(deadRecovered, 0);
            }
        }
        } catch (const std::exception &e) {
            QFAIL(e.what());
        }
    }
    void combatRoundDistinguishesVictoryInterruptionDeathAndCancellation() {
        QFETCH(QString, scenario);
        Scenes s;
        // Repeated reads represent fresh 50 FPS observations, not thousands
        // of identical synthetic video frames per simulated second.
        s.clock.minimumStep = .02;
        for (int i = 0; i < 3; ++i) {
            QStringList names{"has_target", "world_earth_icon"};
            for (int j = 0; j < 3; ++j)
                if (j != i)
                    names << QString("char_%1_text").arg(j + 1);
            s.frame(QString("combat%1").arg(i), names);
        }
        s.frame("death", {});
        s.words["death"] = {s.word("选择复苏物品", .3, .2, .3), s.word("复苏", .6, .8)};
        s.profile.set("AutoCombatTask", "Switch to Healer before and after Combat", false);
        s.profile.set("Task Recovery", "Recovery Retry Limit", 1);
        s.c.task = "FarmEchoTask";
        int switched = 0, interrupted = 0, recovered = 0;
        QStringList messages;
        s.c.info = [&](QString, QString text) { messages << text; };
        s.action = [&](auto e) {
            if (s.scene == "death" && s.keyUp(e, Input::keyCode("esc"))) {
                s.scene = "world";
                return;
            }
            if (s.scene.startsWith("combat") && e["op"] == "key" && !e["down"].toBool()) {
                const int slot = e["code"].toInt() - Input::keyCode("1");
                if (slot >= 0 && slot < 3) {
                    ++switched;
                    s.scene = scenario == "death" ? "death"
                              : switched >= 2     ? "world"
                                                  : QString("combat%1").arg(slot);
                }
            }
        };
        if (scenario == "cancel")
            s.clock.tick = [&] {
                if (s.clock.time > .2)
                    s.gate.stop();
            };
        s.show("combat0");
        QVERIFY(s.c.inTeam());
        QVERIFY(s.c.find("has_target"));
        CombatSession combat(s.c, s.root, s.directory.path());
        combat.targetEnemyTimeout = .05;
        if (scenario == "resume" || scenario == "retry-exhausted")
            combat.onCombatCheck = [&] {
                if (scenario == "retry-exhausted" || interrupted == 0) {
                    ++interrupted;
                    throw CombatInterrupted("回放中的短暂连招中断");
                }
                return true;
            };
        CombatOptions options;
        options.waitSeconds = .2;
        options.maximumSeconds = 40;
        options.recover = [&] { ++recovered; };
        if (scenario == "retry-exhausted") {
            QVERIFY_THROWS_EXCEPTION(NavigationFailure, combat.combatOnce(options));
            QCOMPARE(interrupted, 2);
        } else if (scenario == "death") {
            QVERIFY_THROWS_EXCEPTION(CharacterRevived, combat.combatOnce(options));
            QCOMPARE(recovered, 1);
            QCOMPARE(s.scene, QString("world"));
        } else if (scenario == "cancel") {
            QVERIFY_THROWS_EXCEPTION(Cancelled, combat.combatOnce(options));
            QCOMPARE(recovered, 0);
        } else {
            QVERIFY(combat.combatOnce(options));
            QCOMPARE(s.scene, QString("world"));
            QCOMPARE(switched, 2);
            QCOMPARE(interrupted, scenario == "resume" ? 1 : 0);
            if (scenario == "resume")
                QVERIFY(messages.contains("继续当前战斗 1/1"));
        }
        QVERIFY(!s.c.state->inCombat);
        QVERIFY(!combat.skipCombatCheck);
        QVERIFY(!combat.inLiberation);
        QVERIFY(s.input.idle());
    }
    void staminaClaimDismissesGainOverlayAndFinishes() {
        Scenes s;
        s.clock.minimumStep = .02;
        s.c.task = "DailyTask";
        try {
            s.frame("claim", {"claim_stamina_sign", "cancel_button_hcenter_vcenter"});
            s.frame("reserve", {"gem_add_stamina"});
            s.frame("gain", {});
            s.frame("after", {"claim_stamina_sign", "cancel_button_hcenter_vcenter"});
            s.words["claim"] = {s.word("100", .74, .03, .05), s.word("20/240", .84, .03, .08)};
            s.words["reserve"] = {s.word("兑换结晶波片", .20, .17, .16), s.word("确认", .64, .70, .06)};
            s.words["gain"] = {s.word("点击空白处继续", .44, .78, .12)};
            s.words["after"] = {s.word("40", .74, .03, .05), s.word("80/240", .84, .03, .08)};
            const auto singleBtn = s.templates.box("cancel_button_hcenter_vcenter", s.size);
            bool gainDismissed = false;
            s.action = [&](const QJsonObject &event) {
                if (!s.leftUp(event)) return;
                if (s.scene == "claim" && (s.pointer - singleBtn.center()).manhattanLength() < 16) {
                    s.scene = "reserve";
                } else if (s.scene == "reserve" && s.pointer.x() > 1000 && s.pointer.y() > 700) {
                    s.scene = "gain";
                } else if (s.scene == "gain" && s.pointer.y() > 750) {
                    gainDismissed = true;
                    s.scene = "after";
                } else if (s.scene == "after" && (s.pointer - singleBtn.center()).manhattanLength() < 16) {
                    s.words["after"] = {s.word("40", .74, .03, .05), s.word("20/240", .84, .03, .08)};
                    s.frame("after", {});
                }
            };
            s.show("claim");
            const auto result = claimStamina(s.c, 60, 60, false);
            QVERIFY(gainDismissed);
            QCOMPARE(result.used, 60);
        } catch (const std::exception &e) {
            QFAIL(qPrintable(QString("%1 [scene=%2]").arg(errorText(e), s.scene)));
        }
    }
    void combatRetryMiddleClickStopsAfterConfirmedLock() {
        Scenes s;
        s.clock.minimumStep = .02;
        s.c.task = "FarmEchoTask";
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        try {
            s.frame("combat", {"char_2_text", "char_3_text", "world_earth_icon"});
            cv::rectangle(s.frames["combat"], {500, 220, 160, 6}, cv::Scalar(65, 70, 200), cv::FILLED);
            int middleClicks = 0;
            s.action = [&](const QJsonObject &event) {
                if (event["op"] == "button" && event["name"] == "middle" && !event["down"].toBool()) {
                    ++middleClicks;
                    if (middleClicks == 1) {
                        s.frame("combat", {"char_2_text", "char_3_text", "world_earth_icon", "has_target"});
                        cv::rectangle(s.frames["combat"], {500, 220, 160, 6}, cv::Scalar(65, 70, 200), cv::FILLED);
                    }
                }
            };
            s.show("combat");
            CombatSession combat(s.c, s.root, s.directory.path());
            combat.targetEnemyTimeout = 0.;
            QVERIFY(combat.active());
            QCOMPARE(middleClicks, 0);
            for (int i = 0; i < 8; ++i) {
                s.execution.wait(.25);
                combat.click("left", 0.05);
                s.c.refresh();
                QVERIFY(combat.active());
            }
            QCOMPARE(middleClicks, 1);
        } catch (const std::exception &e) {
            QFAIL(qPrintable(errorText(e)));
        }
    }
    void streamedTreasureAndInteractTolerateCompressedFrames() {
        Scenes s;
        s.c.streamedCapture = true;
        s.c.desktopRecognitionMode = "remote";
        s.frame("treasure", {"treasure_icon"});
        const auto box = s.templates.box("treasure_icon", s.size);
        cv::Mat roi = s.frames["treasure"](cv::Rect(box.x(), box.y(), box.width(), box.height()));
        cv::GaussianBlur(roi, roi, {11, 11}, 2.8);
        s.show("treasure");
        QVERIFY(!s.c.find("treasure_icon", {.search = Templates::anchored({58, 108, 1804, 767}, {1920, 1080},
                                                                           {s.c.frame.cols, s.c.frame.rows}, true, true),
                                             .targetHeight = 720})
                     .has_value());
        WorldInteraction world(s.c);
        QVERIFY(world.treasure().has_value());
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    WorkflowTests tests;
    try {
        return QTest::qExec(&tests, argc, argv);
    } catch (const std::exception &e) {
        qCritical().noquote() << errorText(e);
        return 1;
    }
}
#include "test_workflows.moc"
