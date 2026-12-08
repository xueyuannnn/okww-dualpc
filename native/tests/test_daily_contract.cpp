#include "daily_actions_replay.hpp"
#include "daily_stage_replay.hpp"
#include "reference_daily.hpp"
#include <QtTest>
using namespace okww;
using namespace okww::runtime;
namespace {
QString firstDifference(const QJsonValue &a, const QJsonValue &b, QString path = {}) {
    if (a == b)
        return {};
    if (a.isObject() && b.isObject()) {
        const auto x = a.toObject(), y = b.toObject();
        auto keys = x.keys();
        for (const auto &key : y.keys())
            if (!keys.contains(key))
                keys.append(key);
        for (const auto &key : keys) {
            auto diff = firstDifference(x.value(key), y.value(key), path + "/" + key);
            if (!diff.isEmpty())
                return diff;
        }
    }
    if (a.isArray() && b.isArray()) {
        const auto x = a.toArray(), y = b.toArray();
        if (x.size() == y.size())
            for (int i = 0; i < x.size(); ++i) {
                auto diff = firstDifference(x[i], y[i], path + "/" + QString::number(i));
                if (!diff.isEmpty())
                    return diff;
            }
    }
    return path + ": " + QString::fromUtf8(QJsonDocument(QJsonArray{a, b}).toJson(QJsonDocument::Compact));
}
template <class Progress> QJsonObject progress(const Progress &p) {
    return {{"stamina", p.stamina ? QJsonValue(*p.stamina) : QJsonValue()},
            {"points", p.points},
            {"echo", p.echoNeeded ? QJsonValue(*p.echoNeeded) : QJsonValue()},
            {"ready", p.ready()}};
}
struct ClockProbe : Clock {
    double now() const override { return 0; }
    void sleep(double) override {}
};
QJsonObject observation(int scene, bool rust) {
    const auto root = QString(OKWW_SOURCE_ROOT);
    QTemporaryDir dir;
    Templates templates(root + "/assets/coco_annotations.json");
    Profile profile(dir.path(), root + "/native/resources/catalog.json");
    ClockProbe clock;
    ExecutionGate gate;
    Execution execution(gate, gate.start(), clock);
    Input input(Config::defaults(), {640, 360}, true, [](QJsonObject) { return QJsonObject{}; }, execution);
    cv::Mat image(360, 640, CV_8UC3);
    QJsonArray reads;
    const auto word = [&](QString value, double x, double y, double w = .05) {
        return TextLine{value, gameBox(image, x, y, x + w, y + .03), .9};
    };
    TaskContext context(
        execution, input, templates, profile, [&] { return image; },
        [&](const cv::Mat &, QRect area, double threshold) {
            reads.append(QJsonObject{{"area", QJsonArray{area.x(), area.y(), area.width(), area.height()}},
                                     {"threshold", threshold}});
            if (scene % 31 == 0)
                throw std::runtime_error("reader unavailable");
            if (area.y() < 40)
                return QVector<TextLine>{word(scene & 1 ? "活跃度" : "游历值", .15, .12),
                                         word("周度游历", .4, .12)};
            if (area.y() > 270) {
                QVector<TextLine> lines{word(scene & 2 ? "活跃度" : "游历值", .195, .91, .12),
                                        word(scene & 4 ? "100" : "0", .2, .85), word("100", .8, .85)};
                if (scene & 8)
                    lines.append(word("80", .24, .85));
                return lines;
            }
            return QVector<TextLine>{word("获得1个声骸0/1", .2, .4, .2),
                                     word(scene & 16 ? "180/180" : "0/180", .2, .5, .2)};
        });
    context.frame = image;
    QJsonObject detail{{"old", true}}, out;
    try {
        if (rust)
            out["progress"] = progress(observeDailyProgress(context, scene & 32 ? nullptr : &detail));
        else
            out["progress"] = progress(
                reference_daily::reference_observeDailyProgress(context, scene & 32 ? nullptr : &detail));
        out["error"] = "";
    } catch (const std::exception &error) {
        out["error"] = errorText(error);
    }
    out["detail"] = detail;
    out["reads"] = reads;
    return out;
}
} // namespace
class DailyContracts : public QObject {
    Q_OBJECT
  private slots:
    void dailyRewardClicksOnlyHighestEarnedTier() {
        struct Scenario { int activity, claimed; double expected; };
        const Scenario scenarios[]{{19, 0, 0.}, {20, 0, .392}, {60, 0, .659},
                                   {65, 0, .659}, {65, 60, 0.}, {120, 0, .926}};
        for (const auto scene : scenarios) {
            QVector<double> rewardClicks;
            int claimed = scene.claimed;
            for (int run = 0; run < 2; ++run) {
                rust::workflowRun(rust::WorkflowMethod::DailyClaim, {},
                    [&](rust::WorkflowOp op, const double *a, double *out) {
                        using Op = rust::WorkflowOp;
                        switch (op) {
                        case Op::OpenDailyProgress: case Op::ReadDailyPage: case Op::Now:
                        case Op::Checkpoint: case Op::Refresh: case Op::HasInfo: case Op::DailyRewardText:
                            break;
                        case Op::LoadDailyProgress: out[0] = scene.activity; break;
                        case Op::DailyClaimedPoints: out[0] = claimed; break;
                        case Op::StoreDailyClaimedPoints: claimed = int(a[0]); break;
                        case Op::ClickRelative:
                            if (a[1] == .889) rewardClicks.append(a[0]);
                            break;
                        default: fail("Unexpected daily reward operation");
                        }
                    });
            }
            QCOMPARE(rewardClicks.size(), scene.expected == 0. ? 0 : 1);
            if (scene.expected != 0.) QVERIFY(std::abs(rewardClicks.constFirst() - scene.expected) < .0001);
        }
    }
    void streamedPageEvidence_data() {
        QTest::addColumn<QString>("heading");
        QTest::addColumn<QString>("label");
        QTest::addColumn<int>("milestones");
        QTest::addColumn<bool>("shiftSlots");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("spaced-label") << "活 跃 度" << "活 跃 度" << 0 << false << true;
        QTest::newRow("blurred-label-three-anchors") << "活跃度" << "活联馆" << 3 << false << true;
        QTest::newRow("blurred-label-five-anchors") << "活跃度" << "" << 5 << false << true;
        QTest::newRow("missing-heading") << "游历值" << "" << 5 << false << false;
        QTest::newRow("two-anchors-insufficient") << "活跃度" << "活联馆" << 2 << false << false;
        QTest::newRow("numbers-in-wrong-slots") << "活跃度" << "" << 5 << true << false;
    }
    void streamedPageEvidence() {
        QFETCH(QString, heading);
        QFETCH(QString, label);
        QFETCH(int, milestones);
        QFETCH(bool, shiftSlots);
        QFETCH(bool, accepted);
        Scenes s({640, 360});
        s.c.streamedCapture = true;
        s.words["blank"] = {s.word(heading, .15, .12), s.word(label, .19, .90, .12),
                            s.word("20", .2, .85, .035)};
        for (int i = 0; i < milestones; ++i)
            s.words["blank"].append(s.word(QString::number(((i + int(shiftSlots)) % 5 + 1) * 20),
                                                .35 + i * .133, .90, .025));
        s.scaledText = [](const cv::Mat &, QRect) { return QVector<TextLine>{}; };
        s.c.refresh();
        QJsonObject detail;
        const auto result = observeDailyProgress(s.c, &detail);
        QCOMPARE(detail["page_confirmed"].toBool(), accepted);
        QCOMPARE(result.points, accepted ? 20 : -1);
        QVERIFY(s.events.empty());
    }
    void streamedCounterCropRejectsAmbiguousNumbers_data() {
        QTest::addColumn<QStringList>("numbers");
        QTest::addColumn<int>("expected");
        QTest::newRow("single-zero") << QStringList{"0"} << 0;
        QTest::newRow("single-value") << QStringList{"60"} << 60;
        QTest::newRow("full-width-digits") << QStringList{"６０"} << 60;
        QTest::newRow("conflicting-values") << QStringList{"20", "60"} << -1;
        QTest::newRow("outside-activity-range") << QStringList{"240"} << -1;
    }
    void obscuredDailyTab_data() {
        QTest::addColumn<QString>("scenario");
        QTest::addColumn<bool>("accepted");
        for (const auto &name : {"remote", "native", "only-one-row", "misaligned", "wrong-column",
                                  "only-two-tiers", "weekly-counter", "other-page", "absent-counter"})
            QTest::newRow(name) << QString::fromLatin1(name) << (QString(name)=="remote" || QString(name)=="native");
    }
    void obscuredDailyTab() {
        QFETCH(QString, scenario);
        QFETCH(bool, accepted);
        Scenes s({640,360});
        s.c.streamedCapture = scenario!="native";
        auto &words = s.words["blank"];
        words = {s.word("周度游历",.30,.12),s.word("180",.20,.84,.03)};
        if (scenario!="absent-counter") words.append(s.word("活跃度",.19,.90,.08));
        if (scenario=="weekly-counter") words.append(s.word("游历值",.23,.90,.08));
        s.scaledText = [](const cv::Mat &, QRect) { return QVector<TextLine>{}; };
        for (int i=0;i<(scenario=="only-two-tiers" ? 2 : 5);++i)
            words.append(s.word(QString::number((i+1)*20),.35+i*.133,.90,.03));
        if (scenario!="other-page")
            for (int i=0;i<(scenario=="only-one-row" ? 1 : 2);++i) {
                const double row=.24+i*.13;
                words.append(s.word(i==0 ? "+40" : "+20",.16,row,.035));
                words.append(s.word(i==0 ? "前往" : "进行中",scenario=="wrong-column" ? .40 : .85,
                                    row+(scenario=="misaligned" ? .065 : 0.),.08));
            }
        s.c.refresh();
        QJsonObject detail;
        const auto result=observeDailyProgress(s.c,&detail);
        QCOMPARE(detail["page_confirmed"].toBool(),accepted);
        QCOMPARE(result.points,accepted ? 180 : -1);
        if (accepted) {
            const auto evidence=detail["recognition_recovery"].toObject();
            QCOMPARE(evidence["reward_anchors"].toInt(),5);
            QCOMPARE(evidence["objective_reward_rows"].toInt(),2);
        }
        QVERIFY(s.events.empty());
    }
    void streamedCounterCropRejectsAmbiguousNumbers() {
        QFETCH(QStringList, numbers);
        QFETCH(int, expected);
        Scenes s({640, 360});
        s.c.streamedCapture = true;
        s.words["blank"] = {s.word("活跃度", .15, .12), s.word("活跃度", .19, .90, .12)};
        int croppedReads = 0;
        s.scaledText = [&](const cv::Mat &, QRect) {
            ++croppedReads;
            QVector<TextLine> lines;
            for (int i = 0; i < numbers.size(); ++i)
                lines.append({numbers[i], {8 + i * 38, 8, 30, 20}, .95});
            return lines;
        };
        s.c.refresh();
        QJsonObject detail;
        QCOMPARE(observeDailyProgress(s.c, &detail).points, expected);
        QCOMPARE(croppedReads, 1);
        QVERIFY(detail["recognition_recovery"].toObject().contains("counter"));
        QVERIFY(s.events.empty());
    }
    void streamedSplitLabel() {
        Scenes s({640, 360});
        s.c.streamedCapture = true;
        s.words["blank"] = {s.word("活", .15, .12, .025), s.word("跃度", .18, .12, .05),
                            s.word("活跃度", .19, .90, .12), s.word("20", .2, .85, .035)};
        s.c.refresh();
        QCOMPARE(observeDailyProgress(s.c).points, 20);
    }
    void remoteOcrJitterCannotAcknowledgeAnUnreceivedClaim() {
        const auto original = daily_actions_test::trace<reference_daily::Daily>(0, 81, true);
        const auto current = daily_actions_test::trace<Daily>(0, 81, true);
        QCOMPARE(original["objective_claims"].toInt(), 12);
        QVERIFY(original["error"].toString().contains("领取次数异常"));
        QCOMPARE(current["objective_claims"].toInt(), 1);
        QVERIFY(current["error"].toString().contains("领取后页面未更新"));
    }
    void delayedRemoteAcknowledgementContinuesWithoutReclicking() {
        const auto current = daily_actions_test::trace<Daily>(0, 81, true, 1.6);
        QCOMPARE(current["objective_claims"].toInt(), 1);
        QCOMPARE(current["error"].toString(), QString{});
        QCOMPARE(current["points"].toInt(), 80);
    }
    void oneFrameMissingButtonCannotAcknowledgeAClaim() {
        const auto current = daily_actions_test::trace<Daily>(0, 81, false, 0, 1);
        QCOMPARE(current["objective_claims"].toInt(), 1);
        QVERIFY(current["error"].toString().contains("领取后页面未更新"));
    }
    void delayedClaimAtActivityCapNeedsStableButtonConfirmation() {
        const auto current = daily_actions_test::trace<Daily>(0, 83, false, 1.6);
        QCOMPARE(current["objective_claims"].toInt(), 1);
        QCOMPARE(current["points"].toInt(), 100);
        QCOMPARE(current["error"].toString(), QString{});
    }
    void regressedCounterCannotAcknowledgeAClaim() {
        const auto current = daily_actions_test::trace<Daily>(0, 81, false, 0, 2);
        QCOMPARE(current["objective_claims"].toInt(), 1);
        QVERIFY(current["error"].toString().contains("领取后页面未更新"));
    }
    void earnedObjectiveBelowFold_data() {
        QTest::addColumn<QString>("recording");
        QTest::addColumn<int>("start");
        QTest::addColumn<bool>("pending");
        QTest::addColumn<bool>("stuck");
        QTest::addColumn<bool>("collect");
        QTest::newRow("top-hidden") << QString{} << 0 << true << false << true;
        QTest::newRow("middle-start") << QString{} << 70 << true << false << true;
        QTest::newRow("all-already-claimed") << QString{} << 0 << false << false << true;
        QTest::newRow("unmoving-list") << QString{} << 0 << true << true << true;
        QTest::newRow("read-only") << QString{} << 0 << true << false << false;
        QTest::newRow("no-scrollbar") << QString{} << -1 << true << false << true;
        QTest::newRow("recorded-dxgi-rail") << QString("dec01-beta102-dxgi-daily-goal-before") << 0 << true << false << true;
        QTest::newRow("recorded-nv12-rail") << QString("dec01-beta105-card-daily-180-after") << 0 << true << false << true;
    }
    void earnedObjectiveBelowFold() {
        QFETCH(QString, recording);
        QFETCH(int, start);
        QFETCH(bool, pending);
        QFETCH(bool, stuck);
        QFETCH(bool, collect);
        Scenes s;
        const auto captureRoot = qEnvironmentVariable("OKWW_DAILY_LIST_REPLAY");
        if (!recording.isEmpty() && captureRoot.isEmpty())
            QSKIP("Provide OKWW_DAILY_LIST_REPLAY to include real capture and DXGI rail backgrounds");
        cv::Mat background = s.frames["blank"].clone();
        if (!recording.isEmpty()) {
            background = readImage(captureRoot + "/" + recording + "/capture-frame.png");
            QVERIFY(!background.empty());
        }
        // Retain the real thumb and background, shifting the thumb like the UI
        // would after a drag. The OCR labels and earned objective are scripted.
        const cv::Rect original{1868,205,8,225};
        cv::Mat thumb = background(original).clone();
        if (recording.isEmpty())
            cv::rectangle(thumb, {1,0,6,225}, cv::Scalar(231,235,217), cv::FILLED);
        for (int x=0;x<original.width;++x)
            background.col(original.x-1).copyTo(background.col(original.x+x));
        int offset=std::max(0,start), points=180, drags=0, claims=0, wrong=0, grip=0;
        bool dragging=false;
        auto update = [&] {
            s.frames["blank"] = background.clone();
            if (start>=0) thumb.copyTo(s.frames["blank"](cv::Rect{original.x,original.y+offset,original.width,original.height}));
            s.words["blank"] = {s.word("活跃度",.15,.12),s.word("活跃度",.19,.90),s.word(QString::number(points),.2,.85,.035),
                                  s.word("前往",.85,.41,.08),s.word("领取",.4,.45,.06)};
            for (int i=0;i<5;++i) s.words["blank"].append(s.word(QString::number((i+1)*20),.35+i*.133,.90,.03));
            if (pending && !claims && offset>=385) s.words["blank"].append(s.word("领取",.85,.67,.08));
        };
        update();
        s.action=[&](const QJsonObject &event) {
            if (event["op"]!="button" || event["name"]!="left") return;
            if (event["down"].toBool()) {
                dragging=std::abs(s.pointer.x()-1872)<6 && s.pointer.y()>=205+offset && s.pointer.y()<430+offset;
                grip=s.pointer.y()-offset;
            } else if (dragging) {
                ++drags;
                if (!stuck) offset=std::clamp(s.pointer.y()-grip,0,430);
                dragging=false;
                update();
            } else if (pending && !claims && offset>=385 && s.pointer.y()>.65*s.size.height() &&
                       s.pointer.y()<.72*s.size.height() && s.pointer.x()>.8*s.size.width()) {
                ++claims;
                points+=20;
                update();
            } else ++wrong;
        };
        s.c.task="DailyTask";
        CombatSession combat(s.c,s.root,s.directory.path());
        Daily daily(s.c,combat,daily_actions_test::detector(),s.root,s.directory.path());
        const auto open=[&]{return DailyContractAccess::exercise(daily,0,collect ? 1 : 0);};
        const auto first=open();
        QVERIFY2(first["error"].toString().isEmpty(),qPrintable(first["error"].toString()));
        const bool swept=start>=0 && collect && !stuck;
        QCOMPARE(claims,int(swept && pending));
        QCOMPARE(first["points"].toInt(),180+20*claims);
        QVERIFY(std::abs(offset-std::max(0,start))<=4);
        if (collect && start>=0) QVERIFY(drags>=1 && drags<=8);
        else QCOMPARE(drags,0);
        const auto firstDrags=drags;
        const auto again=open();
        QVERIFY(again["error"].toString().isEmpty());
        // A stationary rail cannot certify a complete sweep. A confirmed sweep
        // is reused when the same task reopens the page without any gameplay.
        QCOMPARE(drags,stuck && collect && start>=0 ? firstDrags+1 : firstDrags);
        QCOMPARE(wrong,0);
        QVERIFY(s.input.idle());
    }
    void missingStaminaRecoversOnlyNavigationAndNeverRepeatsMaterialActions() {
        for(int scenario=0;scenario<3;++scenario) {
            int reads=0,opens=0,retries=0,cubes=0,farms=0;
            QJsonArray modes;
            const auto run=[&] {
                rust::workflowRun(rust::WorkflowMethod::DailyCompleteStamina,{},
                    [&](rust::WorkflowOp op,const double *a,double *out) {
                        switch(op) {
                        case rust::WorkflowOp::DailyNoProgress:out[0]=0;break;
                        case rust::WorkflowOp::DailyUseCubes:
                        case rust::WorkflowOp::HasDailyCubeBudget:
                        case rust::WorkflowOp::HasInfo:out[0]=1;break;
                        case rust::WorkflowOp::CreateDailyCubeBudget:
                        case rust::WorkflowOp::DailyCubeUsageInfo:
                        case rust::WorkflowOp::OpenDailyProgress:
                        case rust::WorkflowOp::ReadDailyDomainQuota:
                        case rust::WorkflowOp::CreateDailyStaminaFarm:break;
                        case rust::WorkflowOp::ReadDailyDomainKind:
                        case rust::WorkflowOp::DailyDomainSpent:out[0]=0;break;
                        case rust::WorkflowOp::ReadDailyDomainCost:out[0]=60;break;
                        case rust::WorkflowOp::LoadDailyProgress:out[0]=0;out[1]=0;out[2]=0;break;
                        case rust::WorkflowOp::DailyDomainQuotaNumber:
                        case rust::WorkflowOp::DailyPreferDouble:out[0]=1;break;
                        case rust::WorkflowOp::DailyDomainQuota:out[0]=20;break;
                        case rust::WorkflowOp::DailyOpenBossBook:++opens;modes.append(bool(a[0]));break;
                        case rust::WorkflowOp::ReadDailyStamina:
                            ++reads;
                            if(scenario==2 && reads==2)throw Cancelled();
                            out[0]=out[2]=(scenario==0 && reads>=3)?240:-1;
                            out[1]=out[0]>=0?0:-1;break;
                        case rust::WorkflowOp::DailyStaminaRetryInfo:++retries;break;
                        case rust::WorkflowOp::UseDailyCubeBudget:++cubes;out[0]=1;break;
                        case rust::WorkflowOp::FarmDailyStamina:++farms;QCOMPARE(int(a[0]),120);throw Cancelled();
                        case rust::WorkflowOp::DailyActionFailure:throw NavigationFailure("counter unavailable");
                        default:fail("Unexpected pre-spend recovery operation");
                        }
                    });
            };
            if(scenario==1)QVERIFY_THROWS_EXCEPTION(NavigationFailure,run());
            else QVERIFY_THROWS_EXCEPTION(Cancelled,run());
            QCOMPARE(cubes,0);QCOMPARE(farms,scenario==0?1:0);
            QCOMPARE(reads,scenario==2?2:3);QCOMPARE(opens,reads);QCOMPARE(retries,scenario==2?1:2);
            QCOMPARE(modes.first(),QJsonValue(true));
            for(int i=1;i<modes.size();++i)QCOMPARE(modes[i],QJsonValue(false));
        }
    }
    void cubeRetryIsLimitedToPreConfirmation() {
        for (int scenario = 0; scenario < 4; ++scenario) {
            int attempts = 0, opens = 0, spent = 0;
            const auto run = [&] {
                rust::workflowRun(rust::WorkflowMethod::DailyCompleteStamina, {},
                    [&](rust::WorkflowOp op, const double *args, double *out) {
                        switch (op) {
                        case rust::WorkflowOp::DailyNoProgress:
                        case rust::WorkflowOp::HasInfo:
                        case rust::WorkflowOp::HasNotify: out[0] = 0; break;
                        case rust::WorkflowOp::DailyUseCubes:
                        case rust::WorkflowOp::DailyCubeRemaining:
                        case rust::WorkflowOp::DailyDomainQuotaNumber: out[0] = 1; break;
                        case rust::WorkflowOp::HasDailyCubeBudget: out[0] = scenario != 3; break;
                        case rust::WorkflowOp::CreateDailyCubeBudget:
                            if (scenario == 3) fail("上次魔方消耗尚未核实");
                            break;
                        case rust::WorkflowOp::ReadDailyDomainKind:
                        case rust::WorkflowOp::DailyDomainQuota:
                        case rust::WorkflowOp::DailyDomainSpent:
                        case rust::WorkflowOp::DailyPreferDouble: out[0] = 0; break;
                        case rust::WorkflowOp::OpenDailyProgress:
                        case rust::WorkflowOp::ReadDailyDomainQuota:
                        case rust::WorkflowOp::DailyEnsureMainDefault:
                        case rust::WorkflowOp::Sleep:
                        case rust::WorkflowOp::CreateDailyStaminaFarm: break;
                        case rust::WorkflowOp::DailyOpenBossBook: ++opens; break;
                        case rust::WorkflowOp::ReadDailyDomainCost: out[0] = 60; break;
                        case rust::WorkflowOp::LoadDailyProgress:
                            out[0] = 50; out[1] = 120; out[2] = 0; break;
                        case rust::WorkflowOp::ReadDailyStamina:
                            out[0] = 25;
                            out[1] = (scenario == 3 || (scenario == 0 && attempts == 2)) ? 78 : 13;
                            out[2] = out[0] + out[1];
                            break;
                        case rust::WorkflowOp::UseDailyCubeBudget:
                            ++attempts;
                            if (scenario == 2) fail("魔方操作后体力变化未确认");
                            out[0] = scenario == 0 && attempts == 2;
                            break;
                        case rust::WorkflowOp::FarmDailyStamina:
                            spent = int(args[0]); throw Cancelled();
                        case rust::WorkflowOp::DailyActionFailure:
                            QCOMPARE(int(args[0]), 12);
                            fail("魔方识别失败");
                        default: fail(QString("Unexpected cube recovery operation %1").arg(int(op)));
                        }
                    });
            };
            if (scenario == 0 || scenario == 3) QVERIFY_THROWS_EXCEPTION(Cancelled, run());
            else QVERIFY_THROWS_EXCEPTION(std::runtime_error, run());
            QCOMPARE(attempts, scenario == 3 ? 0 : scenario == 2 ? 1 : 2);
            QCOMPARE(opens, scenario >= 2 ? 1 : 2);
            QCOMPARE(spent, scenario == 0 || scenario == 3 ? 60 : 0);
        }
    }
    void basicDailySelectsLastTacetAfterScrolling_data() {
        QTest::addColumn<bool>("streamed");
        QTest::addColumn<int>("available");
        QTest::addColumn<QString>("recordedCounters");
        QTest::newRow("dxgi") << true << 60 << QString{};
        QTest::newRow("capture-card") << false << 60 << QString{};
        QTest::newRow("insufficient-dxgi") << true << 59 << QString{};
        QTest::newRow("insufficient-capture-card") << false << 59 << QString{};
        QTest::newRow("recorded-dxgi-60-plus-6") << true << 66 << QString("dec02-beta119-uu-sixty-verified");
        QTest::newRow("recorded-dxgi-1-plus-6") << true << 7 << QString("dec02-beta119-uu-tacet21-post-claim-stamina");
        QTest::newRow("recorded-card-57-plus-6") << false << 63 << QString("dec02-beta119-tacet-stamina-preflight");
        QTest::newRow("recorded-card-4-plus-6") << false << 10 << QString("dec02-beta119-after-4c-stamina");
    }
    void basicDailySelectsLastTacetAfterScrolling() {
        QFETCH(bool, streamed);
        QFETCH(int, available);
        QFETCH(QString, recordedCounters);
        const auto folder = qEnvironmentVariable("OKWW_TACET_LAST_REPLAY");
        if (folder.isEmpty()) QSKIP("Set OKWW_TACET_LAST_REPLAY to the real Tacet list captures");
        const auto remote = qEnvironmentVariable("OKWW_TACET_LAST_REMOTE_REPLAY");
        const auto upper = readImage(folder + "/tacet-list-top.png");
        const auto lower = readImage(streamed && !remote.isEmpty() ? remote : folder + "/tacet-scroll-4.png");
        QVERIFY(!upper.empty() && !lower.empty());

        Scenes s;
        s.frames["resources"] = upper.clone();
        s.frames["bottom"] = lower.clone();
        if (!recordedCounters.isEmpty()) {
            const auto directory = qEnvironmentVariable("OKWW_DAILY_TACET_STAMINA_REPLAY");
            if (directory.isEmpty()) QSKIP("Set OKWW_DAILY_TACET_STAMINA_REPLAY to the recorded stamina captures");
            const auto counters = readImage(directory + '/' + recordedCounters + "/capture-frame.png");
            QVERIFY(!counters.empty());
            QCOMPARE(counters.size(), upper.size());
            QCOMPARE(lower.size(), upper.size());
            // Keep the recorded counter pixels and the recorded list independent.
            // The latter contains the required scroll positions from the same layout.
            const auto topRail = cv::Rect(0, 0, counters.cols, qRound(counters.rows * .10));
            counters(topRail).copyTo(s.frames["resources"](topRail));
            counters(topRail).copyTo(s.frames["bottom"](topRail));
        }
        s.frame("daily", {"gray_book_quest", "gray_book_boss"});
        s.words["daily"] = {s.word("活跃度", .15, .12), s.word("活跃度", .195, .91),
                            s.word("60", .2, .85, .035), s.word("120/180", .2, .4)};
        Ocr ocr(s.root + "/assets/ocr/ppocrv6-small");
        s.textOverride = [&](QRect area, QVector<TextLine> lines) {
            if (s.scene == "resources" || s.scene == "bottom") {
                lines = ocr.read(s.frames[s.scene], area, .68);
                if (recordedCounters.isEmpty() && area.top() < 30 && area.bottom() < 140 && area.width() > 500) {
                    lines = {s.word(QString("%1/240").arg(available), .68, .043, .055, .036)};
                }
            }
            return lines;
        };
        s.profile.set("DailyTask", "Which to Farm", "Tacet Suppression");
        s.profile.set("DailyTask", "Which Tacet Suppression to Farm", 21);
        s.profile.set("DailyTask", "Reward Claim Mode", "Single");
        s.profile.set("DailyTask", "Use Stamina Cubes for Daily", false);
        s.profile.set("DailyTask", "Farm Nightmare Nest for Daily Echo", false);
        s.c.task = "DailyTask";
        s.c.streamedCapture = streamed;
        s.c.state->loggedIn = true;
        const auto boss = s.templates.box("gray_book_boss", s.size).center();
        const auto expectedButton = QPoint(1745, qRound(s.size.height() * .813));
        int downward = 0;
        QPoint selected;
        s.action = [&](const QJsonObject &event) {
            if (s.keyUp(event, Input::keyCode("esc"))) {
                s.scene = "world";
            } else if ((s.scene == "resources" || s.scene == "bottom") &&
                       event["op"] == "wheel" && event["steps"].toInt() < 0) {
                ++downward;
                if (s.scene == "resources") s.scene = "bottom";
            } else if (s.leftUp(event)) {
                if (s.scene == "daily" && (s.pointer - boss).manhattanLength() < 15)
                    s.scene = "resources";
                else if ((s.scene == "resources" || s.scene == "bottom") &&
                         s.pointer.x() > s.size.width() * .77) {
                    selected = s.pointer;
                    throw Cancelled();
                }
            }
        };
        QString target;
        int current = -1, reserve = -1;
        s.c.info = [&](QString key, QString value) {
            if (key == "目标副本") target = value;
            if (key == "当前体力") current = value.toInt();
            if (key == "备用体力") reserve = value.toInt();
        };
        s.show("daily");
        CombatSession combat(s.c, s.root, s.directory.path());
        Daily daily(s.c, combat, daily_actions_test::detector(), s.root, s.directory.path());
        if (available >= 60) {
            QVERIFY_THROWS_EXCEPTION(Cancelled, DailyContractAccess::completeBasicTacet(daily));
            QVERIFY(downward > 0);
            QVERIFY2(target.contains("第 21 项") && target.contains("无光之森无音区"), qPrintable(target));
            QVERIFY((selected - expectedButton).manhattanLength() < 40);
        } else {
            DailyContractAccess::completeBasicTacet(daily);
            QCOMPARE(downward, 0);
            QVERIFY(selected.isNull());
            QVERIFY(target.isEmpty());
        }
        if (!recordedCounters.isEmpty()) {
            QCOMPARE(current, available - 6);
            QCOMPARE(reserve, 6);
        }
    }
    void staminaRechecksThePageBeforeSpendingAgain_data() {
        QTest::addColumn<QString>("scenario");
        for (const auto &name : {"claim-refresh", "claim-with-unchanged-points", "delayed-page",
                                 "complete-on-claim", "unchanged", "unreadable", "cancel",
                                 "configured-double", "configured-odd", "configured-one"})
            QTest::newRow(name) << QString(name);
    }
    void staminaRechecksThePageBeforeSpendingAgain() {
        QFETCH(QString, scenario);
        DailyProgress observed;
        int spent = 0, postReads = 0, claimed = -1, waits = 0;
        if (scenario == "claim-with-unchanged-points") claimed = 20;
        bool noProgress = false;
        QJsonArray batches;
        const auto run = [&] {
            rust::workflowRun(rust::WorkflowMethod::DailyCompleteStamina, {},
                [&](rust::WorkflowOp op, const double *a, double *out) {
                    switch (op) {
                    case rust::WorkflowOp::DailyNoProgress: out[0] = noProgress; break;
                    case rust::WorkflowOp::DailyUseCubes:
                    case rust::WorkflowOp::HasInfo:
                    case rust::WorkflowOp::HasNotify:
                    case rust::WorkflowOp::HasDailyCubeBudget: out[0] = 0; break;
                    case rust::WorkflowOp::ReadDailyDomainKind:
                    case rust::WorkflowOp::ReadDailyDomainQuota:
                    case rust::WorkflowOp::DailyEnsureMainDefault:
                    case rust::WorkflowOp::DailyOpenBossBook:
                    case rust::WorkflowOp::CreateDailyStaminaFarm: break;
                    case rust::WorkflowOp::ReadDailyDomainCost: out[0] = 60; break;
                    case rust::WorkflowOp::DailyDomainQuotaNumber:
                        out[0] = scenario.startsWith("configured-"); break;
                    case rust::WorkflowOp::DailyDomainQuota:
                        out[0] = scenario == "configured-odd" ? 3 : scenario == "configured-one" ? 1 : 20; break;
                    case rust::WorkflowOp::DailyDomainSpent: out[0] = spent; break;
                    case rust::WorkflowOp::ReadDailyStamina:
                        out[0] = out[2] = 240 - spent; out[1] = 0; break;
                    case rust::WorkflowOp::DailyPreferDouble: out[0] = 1; break;
                    case rust::WorkflowOp::OpenDailyProgress:
                        if (!spent) observed = {0, scenario == "claim-with-unchanged-points" ? 20 : 0, false};
                        else if (spent >= 180) observed = {180, 100, false};
                        else {
                            ++postReads;
                            observed = {std::nullopt, 20, false};
                            if (scenario == "unchanged") observed.stamina = 0;
                            if ((scenario == "claim-refresh" && claimed >= 60) ||
                                (scenario == "delayed-page" && postReads >= 3))
                                observed = {120, 60, false};
                            if (scenario.startsWith("configured-")) observed = {spent, 60, false};
                        }
                        break;
                    case rust::WorkflowOp::LoadDailyProgress:
                        out[0] = observed.points; out[1] = observed.stamina.value_or(-1); out[2] = 0;
                        break;
                    case rust::WorkflowOp::FarmDailyStamina:
                        batches.append(int(a[0])); spent += int(a[0]); break;
                    case rust::WorkflowOp::DailyClaimedPoints: out[0] = claimed; break;
                    case rust::WorkflowOp::ClaimDailyProgress:
                        if ((scenario == "claim-refresh" || scenario == "claim-with-unchanged-points")
                            && spent == 120)
                            observed = {120, 60, false};
                        if (scenario == "complete-on-claim") observed = {120, 100, false};
                        claimed = observed.points;
                        break;
                    case rust::WorkflowOp::Sleep:
                        ++waits;
                        if (scenario == "cancel") throw Cancelled();
                        break;
                    case rust::WorkflowOp::SetDailyNoProgress: noProgress = true; break;
                    default: fail("Unexpected daily recovery operation: " + QString::number(int(op)));
                    }
                });
        };
        if (scenario == "cancel") QVERIFY_THROWS_EXCEPTION(Cancelled, run());
        else run();
        const bool recovered = scenario == "claim-refresh" || scenario == "claim-with-unchanged-points"
                               || scenario == "delayed-page" || scenario == "configured-odd";
        const auto expected = scenario == "configured-double" ? QJsonArray({120,120}) :
            scenario == "configured-one" ? QJsonArray({60}) : recovered ? QJsonArray({120,60}) : QJsonArray({120});
        QCOMPARE(batches, expected);
        QCOMPARE(noProgress, scenario == "unchanged" || scenario == "unreadable");
        if (scenario == "claim-with-unchanged-points") QCOMPARE(postReads, 4);
        if (scenario == "delayed-page" || scenario == "unchanged" || scenario == "unreadable")
            QVERIFY(waits > 0 && waits <= 4);
    }
    void remainingConfiguredQuotaUsesCurrentAndReserveWithoutCubes() {
        int remaining = -1, farmed = 0;
        std::function<void(rust::WorkflowOp,const double *,double *)> host;
        host = [&](rust::WorkflowOp op,const double *a,double *out) {
            switch(op) {
            case rust::WorkflowOp::ReadDailyDomainQuota:
            case rust::WorkflowOp::DailyOpenBossBook:
            case rust::WorkflowOp::CreateDailyQuotaFarm: break;
            case rust::WorkflowOp::DailyDomainQuotaNumber: out[0]=1; break;
            case rust::WorkflowOp::DailyDomainQuota: out[0]=20; break;
            case rust::WorkflowOp::DailyDomainSpent: out[0]=240; break;
            case rust::WorkflowOp::DailyKindCost: out[0]=60; break;
            case rust::WorkflowOp::ReadDailyStamina: out[0]=60; out[1]=120; out[2]=180; break;
            case rust::WorkflowOp::DailyDomainCountLimit:
                out[0]=domainCountLimit(int(a[0]),int(a[1]),int(a[2])); break;
            case rust::WorkflowOp::StoreDailyRemainingQuota: remaining=int(a[0]); break;
            case rust::WorkflowOp::DailyRemainingQuota: out[0]=remaining; break;
            case rust::WorkflowOp::RunDailyQuotaStage:
                rust::workflowRun(rust::WorkflowMethod::DailyQuotaOperation,{},host); break;
            case rust::WorkflowOp::FarmDailyQuota: farmed=remaining; break;
            default: fail("Configured farming must not close the guidebook or consume cubes");
            }
        };
        const std::array args{0.};
        rust::workflowRun(rust::WorkflowMethod::DailyFarmCount,args,host);
        QCOMPARE(farmed,180);
        QCOMPARE(farmed/60+4,7); // Four daily claims plus three affordable claims, below the cap of 20.
    }
    void echoObjectiveCounterAssociation_data() {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QRect>("titleBox");
        QTest::addColumn<QString>("counter");
        QTest::addColumn<QRect>("counterBox");
        QTest::addColumn<bool>("needed");

        const QString echoTitle = "获得任意1个声骸";
        const QRect cardTitle(447, 654, 205, 30);
        const QRect cardCounter(448, 699, 44, 28);
        const QRect dxgiTitle(447, 652, 209, 36);
        const QRect dxgiCounter(445, 699, 54, 31);
        QTest::newRow("live-nv12-completed")
            << echoTitle << cardTitle << QString("1/1") << cardCounter << false;
        QTest::newRow("live-dxgi-completed")
            << echoTitle << dxgiTitle << QString("1/1") << dxgiCounter << false;
        QTest::newRow("aligned-counter-incomplete")
            << echoTitle << dxgiTitle << QString("0/1") << dxgiCounter << true;
        QTest::newRow("right-shifted-counter-ignored")
            << echoTitle << dxgiTitle << QString("1/1") << dxgiCounter.translated(180, 0) << true;
        QTest::newRow("adjacent-rows-do-not-complete-missing-counter")
            << echoTitle << cardTitle << QString() << QRect() << true;
        QTest::newRow("legacy-inline-counter-wins-over-subtitle")
            << QString("Obtain Echo 1/1") << dxgiTitle << QString("0/1") << dxgiCounter << false;
        QTest::newRow("legacy-same-line-separate-counter")
            << QString("Absorb an Echo") << dxgiTitle << QString("1/1")
            << QRect(680, 654, 54, 31) << false;
    }
    void echoObjectiveCounterAssociation() {
        QFETCH(QString, title);
        QFETCH(QRect, titleBox);
        QFETCH(QString, counter);
        QFETCH(QRect, counterBox);
        QFETCH(bool, needed);

        QVector<TextLine> objectives{
            {"击败1次海啸级敌人", {445, 510, 233, 35}, .99},
            {"1/1", {448, 560, 43, 26}, .99},
            {title, titleBox, .99},
            {"领取", {1664, 673, 56, 33}, .99},
            {"累计触发3次变奏技能", {447, 795, 260, 35}, .99},
            {"3/3", {448, 838, 47, 28}, .99},
        };
        if (!counter.isEmpty())
            objectives.append({counter, counterBox, .99});
        const auto result = dailyProgress(objectives, {});
        QVERIFY(result.echoNeeded.has_value());
        QCOMPARE(*result.echoNeeded, needed);
    }
    void progress_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 4096; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void progress() {
        QFETCH(int, scene);
        const QStringList words{"获得1个声骸", "Obtain Echo 0/1", "1/1",      "0/1",
                                "已完成",      "Claimed",         "0/180",    "180/180",
                                "181/180",     "99999999999/180", "120／180", "not an objective"};
        const QStringList values{"0", "100", "80", "080", "100/100", "999", "1000", "x", ""};
        cv::RNG random(4567 + scene);
        QVector<TextLine> objectives, points;
        for (int i = 0; i < scene % 7; ++i)
            objectives.append({words[random.uniform(0, int(words.size()))],
                               {100, random.uniform(0, 5) * 20, 100, random.uniform(5, 25)},
                               .9});
        for (int i = 0; i < (scene / 7) % 5; ++i)
            points.append({values[random.uniform(0, int(values.size()))], {100, 300, 30, 12}, .9});
        QCOMPARE(::progress(dailyProgress(objectives, points)),
                 ::progress(reference_daily::reference_dailyProgress(objectives, points)));
        QJsonObject config{
            {"Run Tacet or Forgery First", scene & 1 ? "Forgery First" : "Tacet First"},
            {"Which to Farm",
             QStringList{"Tacet Suppression", "Forgery Challenge", "Simulation Challenge", "other"}.at(
                 (scene / 2) % 4)}};
        QCOMPARE(int(dailyDomain(config)), int(reference_daily::reference_dailyDomain(config)));
    }
    void observe_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 128; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void observe() {
        QFETCH(int, scene);
        QCOMPARE(observation(scene, true), observation(scene, false));
    }
    void stage_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 2048; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void stage() {
        QFETCH(int, scene);
        const auto expected = daily_stage_test::trace(scene, false),
                   actual = daily_stage_test::trace(scene, true);
        QVERIFY2(actual == expected,
                 qPrintable(
                     QString::fromUtf8(QJsonDocument(QJsonObject{{"expected", expected}, {"actual", actual}})
                                           .toJson(QJsonDocument::Compact))));
    }
    void actions_data() {
        QTest::addColumn<int>("operation");
        QTest::addColumn<int>("scene");
        for (int operation = 0; operation < 8; ++operation)
            for (int scene = 0; scene < (operation == 0 ? 128 : operation == 4 ? 64 : 16); ++scene)
                QTest::newRow(qPrintable(QString("%1-%2").arg(operation).arg(scene))) << operation << scene;
    }
    void actions() {
        QFETCH(int, operation);
        QFETCH(int, scene);
        try {
            auto expected = daily_actions_test::trace<reference_daily::Daily>(operation, scene);
            auto actual = daily_actions_test::trace<Daily>(operation, scene);
            if ((operation == 0 && scene % 13 == 0) || operation == 7) {
                // Opening the guide now checks whether it restored the materials page.
                // Assert the added read, then keep the input and remaining OCR traces exact.
                const QJsonArray materialHeading{"book", 10, 10, 118, 24};
                QJsonArray reads;
                int probes = 0;
                for (const auto &read : actual["reads"].toArray()) {
                    if (read.toArray() == materialHeading)
                        ++probes;
                    else
                        reads.append(read);
                }
                QCOMPARE(probes, operation == 0 ? 2 : 1);
                actual["reads"] = reads;
            }
            if (operation == 0 && (scene & 1) && (scene & 16) && !(scene & 64) && !(scene & 32) &&
                scene % 6 == 5 && scene % 13 != 0) {
                // At 100 points, a successful claim cannot raise activity.
                // Confirm the button disappearance on a second delayed read.
                QCOMPARE(actual["objective_claims"].toInt(), 1);
                QCOMPARE(actual["points"].toInt(), 100);
                QCOMPARE(actual["reads"].toArray().size(), expected["reads"].toArray().size() + 6);
                QVERIFY(std::abs(actual["time"].toDouble() - expected["time"].toDouble() - .25) < 1e-6);
                actual.remove("reads"); expected.remove("reads");
                actual.remove("time"); expected.remove("time");
                QVERIFY2(actual == expected, qPrintable(firstDifference(actual, expected)));
                return;
            }
            if (operation == 0 && (scene & 1) && (scene & 16) && (scene & 64) && !(scene & 32) && scene % 13 != 0) {
                // Missing input now waits for confirmation without replaying
                // the button. The old oracle uses a fixed 700 ms second read.
                QCOMPARE(actual["objective_claims"].toInt(), 1);
                QVERIFY(actual["error"].toString().contains("领取后页面未更新"));
                QVERIFY(actual["observation"].toObject().contains("claim_confirmation"));
                QCOMPARE(actual["spent"], expected["spent"]);
                return;
            }
            QVERIFY2(actual == expected, qPrintable(firstDifference(actual, expected)));
        } catch (const std::exception &e) {
            QFAIL(qPrintable(errorText(e)));
        }
    }
    void staminaBatch_data() {
        QTest::addColumn<int>("scene");
        for (int scene = 0; scene < 2048; ++scene)
            QTest::newRow(qPrintable(QString::number(scene))) << scene;
    }
    void staminaBatch() {
        QFETCH(int, scene);
        cv::RNG random(12879 + scene);
        const int progress = random.uniform(-20, 210), cost = random.uniform(-5, 85),
                  available = random.uniform(-20, 700);
        const bool prefer = scene & 1;
        const auto run = [&](bool rust) {
            QJsonObject result;
            try {
                result["value"] =
                    rust ? dailyStaminaBatch(progress, cost, available, prefer)
                         : reference_daily::reference_dailyStaminaBatch(progress, cost, available, prefer);
            } catch (const std::exception &e) {
                result["error"] = errorText(e);
            }
            return result;
        };
        QCOMPARE(run(true), run(false));
    }
};
QTEST_GUILESS_MAIN(DailyContracts)
#include "test_daily_contract.moc"
