#include "echo_interactions_replay.hpp"
#include "echo_run_replay.hpp"
#include "echo_single_replay.hpp"
#include "reference_echo_farm.hpp"
#include "workflow_scene_replay.hpp"
#include <QtTest>
#include <type_traits>
using namespace okww;
using namespace okww::runtime;
namespace okww::runtime {
struct EchoFarmContractAccess {
    template <class Farm> static QJsonObject exercise(Farm &farm, int operation, int scene) {
        farm.config_ = {{"Boss", QStringList{"Other", "Sentry Construct", "Lioness of Glory",
                                             "Fallacy of No Return", "Hyvatia", "Lady of the Sea", "Fenrico",
                                             "Nameless Explorer", "Nightmare: Hecate"}
                                     .at(scene % 9)},
                        {"Combat Wait Time", scene % 3 == 0 ? 0. : 1.5},
                        {"Boss Level", scene % 5 == 0 ? "invalid"
                                       : scene & 1    ? "80"
                                                      : "50"},
                        {"Teleport to Boss", scene & 1 ? "No" : "Weekly Challenge"}};
        farm.realm_ = scene & 2;
        farm.treatAsWorld_ = scene & 4;
        farm.treasure_ = scene & 8;
        farm.started_ = scene % 3 * 30.;
        QJsonObject out;
        try {
            switch (operation) {
            case 0:
                farm.parameters();
                farm.checkRealm(60);
                out["teleport"] = farm.teleportEnabled();
                break;
            case 1:
                farm.bossLevel();
                break;
            case 2:
                farm.changeNight();
                break;
            case 3:
                out["result"] = farm.seekCombat(.08, scene & 1, scene & 2);
                break;
            case 4:
                farm.treasureHunt();
                break;
            case 5:
                farm.enterFromF();
                break;
            case 6:
                farm.scrollInteract();
                break;
            case 7:
                if constexpr (std::is_same_v<Farm, EchoFarm>)
                    awaitWeeklyMaterialReward(farm.c_);
                else
                    reference_echo_farm::reference_awaitWeeklyMaterialReward(farm.c_);
                break;
            case 8:
                farm.aimBoss_ = scene & 8 ? "sentinel" : "";
                farm.recognizeBoss();
                break;
            case 9:
                farm.realm_ = true;
                farm.config_["Teleport to Boss"] = "No";
                farm.heal();
                break;
            case 10:
                farm.config_["Teleport to Boss"] = "invalid";
                farm.walkResult_ = "combat";
                farm.teleport();
                break;
            }
            out["error"] = "";
        } catch (const Cancelled &) {
            out["error"] = "cancelled";
        } catch (const std::exception &e) {
            out["error"] = errorText(e);
        }
        out["config"] = farm.config_;
        out["realm"] = farm.realm_;
        out["world"] = farm.treatAsWorld_;
        out["treasure"] = farm.treasure_;
        out["wait"] = farm.wait_;
        out["bypass"] = farm.bypassWait_;
        out["timeout"] = farm.combat_.targetEnemyTimeout;
        out["night"] = farm.lastNight_;
        out["aim"] = farm.aimBoss_;
        out["walk"] = farm.walkResult_;
        return out;
    }
};
} // namespace okww::runtime
namespace {
EchoDetector &detector() {
    static EchoDetector d(QString(OKWW_SOURCE_ROOT) + "/assets/echo_model/echo.onnx");
    return d;
}
template <class Farm> QJsonObject trace(int operation, int scene, const QString &captureMode = {}) {
    Scenes s({640, 360});
    s.profile.set("Monthly Card Config", "Check Monthly Card", false);
    s.clock.minimumStep = .02;
    s.frame("interact", {"pick_up_f_hcenter_vcenter"});
    s.frame("level", {});
    if (!captureMode.isEmpty()) {
        s.frame("selected", {});
        s.frames["selected"](cv::Rect(128, 95, 32, 25)).setTo(cv::Scalar(225, 225, 225));
        s.frame("formation", {"team_start_challenge"});
        s.c.browserCapture = captureMode == "cloud";
        s.c.streamedCapture = captureMode == "remote" || captureMode == "desktop";
        s.c.localDesktopGame = captureMode == "desktop";
    }
    s.show((operation == 5 || operation == 6) && (scene & 1) ? "interact" : "blank");
    s.c.task = "FarmEchoTask2";
    if (operation == 10)
        s.show("world");
    s.c.gameLanguage = operation == 8 && (scene & 1) ? "en_US" : "zh_CN";
    QJsonArray reads;
    s.textOverride = [&](QRect area, QVector<TextLine>) {
        reads.append(QJsonArray{area.x(), area.y(), area.width(), area.height()});
        if (operation == 7)
            return scene & 1 ? QVector<TextLine>{s.word("获得物品", .2, .2), s.word("离开", .5, .85)}
                             : QVector<TextLine>{};
        if (operation == 8)
            return QVector<TextLine>{
                s.word(QStringList{"伪作的神王", "加尔古耶", "荣耀狮像", "夜之女皇", "other"}.at(scene % 5),
                       .4, .03)};
        if (!captureMode.isEmpty()) {
            if (s.scene == "selected" && area.y() > s.size.height() * .85)
                return QVector<TextLine>{s.word("单人挑战", .80, .91)};
            if (s.scene == "selected" && area.x() > s.size.width() * .6)
                return QVector<TextLine>{s.word("战歌重奏 · 天悬烽火", .73, .16)};
            if (s.scene == "formation") return QVector<TextLine>{s.word("队伍 1", .07, .06)};
            if (s.scene == "level" || s.scene == "selected")
                return QVector<TextLine>{s.word("推荐等级80", .13, .30), s.word("推荐等级90", .13, .40)};
        }
        return QVector<TextLine>{s.word("80", .1, .3), s.word("50", .1, .4)};
    };
    QJsonArray phaseTimes;
    s.action = [&](QJsonObject event) {
        if (s.keyUp(event, Input::keyCode("f")))
            s.scene = operation == 5 ? "level" : "blank";
        if (!captureMode.isEmpty() && s.leftUp(event)) {
            if (s.scene == "level") s.scene = "selected";
            else if (s.scene == "selected") s.scene = "formation";
            else if (s.scene == "formation") s.scene = "world";
            phaseTimes.append(s.clock.time);
        } else if (operation == 5 && s.leftUp(event) && s.pointer.x() > .9 * s.size.width() &&
            s.pointer.y() > .9 * s.size.height())
            s.scene = "world";
    };
    CombatSession combat(s.c, s.root, s.directory.path());
    Farm farm(s.c, combat, detector());
    auto out = EchoFarmContractAccess::exercise(farm, operation, scene);
    QJsonArray events;
    for (auto event : s.events)
        events.append(event);
    out["events"] = events;
    out["reads"] = reads;
    out["time"] = s.clock.time;
    out["idle"] = s.input.idle();
    if (!captureMode.isEmpty()) out["phase_times"] = phaseTimes;
    return out;
}
} // namespace
class EchoContracts : public QObject {
    Q_OBJECT
  private slots:
    void checksForAnExitDialogAfterFinishingInsideTheDungeon() {
        echo_run_test::Probe inside(36), outside(8);
        const QJsonObject settings{{"Repeat Farm Count", 1}, {"Farm Mode", "Single Boss"}};
        QCOMPARE(inside.candidate(false, settings), 1);
        QCOMPARE(inside.exitDialogChecks, 1);
        QCOMPARE(outside.candidate(false, settings), 1);
        QCOMPARE(outside.exitDialogChecks, 0);
    }
    void run_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 2048; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void run() {
        QFETCH(int, scene);
        const auto expected = echo_run_test::trace(scene, false), actual = echo_run_test::trace(scene, true);
        QVERIFY2(actual == expected,
                 qPrintable(
                     QString::fromUtf8(QJsonDocument(QJsonObject{{"actual", actual}, {"expected", expected}})
                                           .toJson(QJsonDocument::Compact))));
    }
    void single_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 2048; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void remoteRestartReturnsThroughConfiguredGuide() {
        echo_single_test::Probe p(8400);
        p.config_["Advanced Skill Material Mode"] = false;
        p.config_["Repeat Farm Count"] = 2;
        p.remote = true;
        p.failNextRestart = true;
        QCOMPARE(p.candidate(), 2);
        QCOMPARE(p.totalCompleted_, 2);
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("teleport")), 2);
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("restart-domain")), 1);
    }
    void weeklyRoundRetriesBeforeCounting() {
        echo_single_test::Probe p(8232);
        p.config_["Teleport to Boss"] = "Weekly Challenge";
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.weeklyOutcomes = {0, 2, -1, 1};
        QCOMPARE(p.candidate(), 1);
        QCOMPARE(p.totalCompleted_, 1);
        QCOMPARE(p.attempts, 3);
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("restart-domain")), 1);
        QVERIFY(p.events.contains(QJsonArray{"weekly-recovery", 2, 1, 0}));
        QVERIFY(p.events.contains(QJsonArray{"weekly-recovery", -1, 2, 0}));
    }
    void repeatedWeeklyFailureLeavesRoundUncounted() {
        echo_single_test::Probe p(8232);
        p.config_["Teleport to Boss"] = "Weekly Challenge";
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.remote = true;
        p.weeklyOutcomes = {-1, -1, -1};
        QVERIFY_EXCEPTION_THROWN(p.candidate(), std::runtime_error);
        QCOMPARE(p.totalCompleted_, 0);
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("restart-domain")), 2);
    }
    void repeatedTargetLossContinuesTheSameWeeklyRound_data() {
        QTest::addColumn<bool>("remote");
        QTest::newRow("capture-card") << false;
        QTest::newRow("remote") << true;
    }
    void repeatedTargetLossContinuesTheSameWeeklyRound() {
        QFETCH(bool, remote);
        echo_single_test::Probe p(8232);
        p.config_["Teleport to Boss"] = "Weekly Challenge";
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.remote = remote;
        p.weeklyOutcomes = {2, 2, 2, 1};
        QCOMPARE(p.candidate(), 1);
        QCOMPARE(p.totalCompleted_, 1);
        QCOMPARE(p.attempts, 4);
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("restart-domain")), 0);
    }
    void bossChallengeWaitsForVictoryBeforeCounting() {
        echo_single_test::Probe p(8232);
        p.config_["Teleport to Boss"] = "Boss Challenge";
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.confirmDomainOutcome = true;
        p.weeklyOutcomes = {2, 0, 1};
        QCOMPARE(p.candidate(), 1);
        QCOMPARE(p.attempts, 2);
        QCOMPARE(p.totalCompleted_, 1);
        QVERIFY(p.events.contains(QJsonArray{"weekly-recovery", 2, 1, 0}));
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("restart-domain")), 0);
    }
    void bossChallengeWithoutVictoryLeavesTheRoundUncounted() {
        echo_single_test::Probe p(8232);
        p.config_["Teleport to Boss"] = "Boss Challenge";
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.confirmDomainOutcome = true;
        p.weeklyOutcomes = QList<int>(60, 0);
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, p.candidate());
        QCOMPARE(p.totalCompleted_, 0);
    }
    void completedRoundCombatProbe_data() {
        QTest::addColumn<bool>("domain");
        QTest::addColumn<int>("rounds");
        QTest::newRow("final-instance-round") << true << 1;
        QTest::newRow("consecutive-instance-rounds") << true << 2;
        QTest::newRow("final-open-world-round") << false << 1;
    }
    void completedRoundCombatProbe() {
        QFETCH(bool, domain);
        QFETCH(int, rounds);
        echo_single_test::Probe p(domain ? 8202 : 9);
        p.config_["Advanced Skill Material Mode"] = false;
        p.config_["Repeat Farm Count"] = rounds;
        p.justEntered_ = true;
        p.confirmDomainOutcome = domain;
        p.weeklyOutcomes = QList<int>(rounds, 1);

        p.candidate();
        QCOMPARE(p.totalCompleted_, rounds);
        QVERIFY(!p.bypassWait_);
        const auto &events = p.events;
        const QJsonValue combatProbe("active");
        const auto finalCount = std::find(events.begin(), events.end(), QJsonValue(QJsonArray{
            "info", "本副本轮数", QString("%1/%1").arg(rounds)}));
        QVERIFY(finalCount != events.end());
        QCOMPARE(std::find(finalCount, events.end(), combatProbe) != events.end(), !domain);
        if (rounds > 1) {
            const auto firstCount = std::find(events.begin(), finalCount, QJsonValue(QJsonArray{
                "info", "本副本轮数", QString("1/%1").arg(rounds)}));
            QVERIFY(firstCount != finalCount);
            const auto nextRound = std::find(firstCount, finalCount,
                                             QJsonValue(QJsonArray{"realm-check", 60.}));
            QVERIFY(nextRound != finalCount);
            QCOMPARE(std::find(firstCount, nextRound, combatProbe) != nextRound, !domain);
        }
    }
    void instanceRepeatDisregardsStaleCombat_data() {
        QTest::addColumn<bool>("remote");
        QTest::newRow("capture-card") << false;
        QTest::newRow("remote") << true;
    }
    void instanceRepeatDisregardsStaleCombat() {
        QFETCH(bool, remote);
        echo_single_test::Probe p(8202);
        p.remote = remote;
        p.config_["Advanced Skill Material Mode"] = false;
        p.config_["Repeat Farm Count"] = 6;
        p.justEntered_ = true;
        p.confirmDomainOutcome = true;
        p.staleCombatAfterVictory = true;

        QCOMPARE(p.candidate(), 6);
        QCOMPARE(p.totalCompleted_, 6);
        QCOMPARE(p.attempts, 6);
        const auto &events = p.events;
        auto start = events.cbegin();
        for (int round = 1; round < 6; ++round) {
            const auto counted = std::find(start, events.cend(), QJsonValue(QJsonArray{
                "info", "本副本轮数", QString("%1/6").arg(round)}));
            QVERIFY(counted != events.cend());
            const auto restart = std::find(counted, events.cend(), QJsonValue("restart-domain"));
            QVERIFY(restart != events.cend());
            QVERIFY(std::none_of(counted, restart, [](const QJsonValue &event) {
                return event == QJsonValue("active") ||
                    (event.isArray() && event.toArray().at(0) == QJsonValue("combat"));
            }));
            start = std::next(restart);
        }
        QCOMPARE(std::count(events.cbegin(), events.cend(), QJsonValue("restart-domain")), 5);
    }
    void echoPickupCombatProbe_data() {
        QTest::addColumn<bool>("domain");
        QTest::addColumn<QString>("method");
        QTest::newRow("instance-walk") << true << QString("Walk");
        QTest::newRow("instance-yolo") << true << QString("Yolo");
        QTest::newRow("open-world-walk") << false << QString("Walk");
        QTest::newRow("open-world-yolo") << false << QString("Yolo");
    }
    void echoPickupCombatProbe() {
        QFETCH(bool, domain);
        QFETCH(QString, method);
        echo_single_test::Probe p(domain ? 8202 : 9);
        p.config_["Advanced Skill Material Mode"] = false;
        p.config_["Echo Pickup Method"] = method;
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.confirmDomainOutcome = domain;
        p.weeklyOutcomes = {1};

        QCOMPARE(p.candidate(), 1);
        const QJsonArray expected = method == "Walk"
            ? QJsonArray{"walk", "w", 3, false, 1, "吸收|Absorb", !domain}
            : QJsonArray{"echo", false, domain, domain ? 12 : 4, domain ? .25 : .65, !domain};
        QVERIFY(p.events.contains(QJsonValue(expected)));
    }
    void previousRewardScreenRestartsUncountedRound() {
        echo_single_test::Probe p(8232);
        p.config_["Teleport to Boss"] = "No";
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.previousRewardReturns = 1;
        QCOMPARE(p.candidate(), 1);
        QCOMPARE(p.totalCompleted_, 1);
        QCOMPARE(p.attempts, 1);
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("restart-domain")), 1);
        QVERIFY(p.events.contains(QJsonValue("previous-reward")));
    }
    void repeatedPreviousRewardLeavesRoundUncounted() {
        echo_single_test::Probe p(8232);
        p.config_["Teleport to Boss"] = "No";
        p.config_["Repeat Farm Count"] = 1;
        p.justEntered_ = true;
        p.previousRewardReturns = 2;
        QVERIFY_THROWS_EXCEPTION(RestartNavigationFailure, p.candidate());
        QCOMPARE(p.totalCompleted_, 0);
        QCOMPARE(p.attempts, 0);
        QCOMPARE(std::count(p.events.begin(), p.events.end(), QJsonValue("restart-domain")), 1);
    }
    void single() {
        QFETCH(int, scene);
        const auto expected = echo_single_test::trace(scene, false),
                   actual = echo_single_test::trace(scene, true);
        QVERIFY2(actual == expected,
                 qPrintable(
                     QString::fromUtf8(QJsonDocument(QJsonObject{{"actual", actual}, {"expected", expected}})
                                           .toJson(QJsonDocument::Compact))));
    }
    void interactions_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 2048; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void interactions() {
        QFETCH(int, scene);
        const auto expected = echo_interactions_test::trace(scene, false),
                   actual = echo_interactions_test::trace(scene, true);
        QVERIFY2(actual == expected,
                 qPrintable(
                     QString::fromUtf8(QJsonDocument(QJsonObject{{"actual", actual}, {"expected", expected}})
                                           .toJson(QJsonDocument::Compact))));
    }
    void rotation_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 4096; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void rotation() {
        QFETCH(int, scene);
        cv::RNG random(37926 + scene);
        QJsonObject config{
            {"Cycle Scope",
             QStringList{"All Challenges", "Boss Challenge", "Weekly Challenge", "invalid"}.at(scene % 4)},
            {"Cycle Start Category",
             QStringList{"Boss Challenge", "Weekly Challenge", "invalid"}.at((scene / 4) % 3)}};
        if (scene & 16)
            config["Cycle Start Index"] = scene & 32   ? QJsonValue(random.uniform(-2, 30))
                                          : scene & 64 ? QJsonValue(2.5)
                                                       : QJsonValue(QString("1"));
        const int bosses = random.uniform(-2, 30), weekly = random.uniform(-2, 14);
        const auto run = [&](bool rust) {
            QJsonObject out;
            QJsonArray targets;
            try {
                if (rust) {
                    for (const auto &t : echoRotationTargets(config, bosses, weekly))
                        targets.append(QJsonArray{t.category, t.index});
                } else {
                    for (const auto &t :
                         reference_echo_farm::reference_echoRotationTargets(config, bosses, weekly))
                        targets.append(QJsonArray{t.category, t.index});
                }
                out["targets"] = targets;
            } catch (const std::exception &e) {
                out["error"] = errorText(e);
            }
            return out;
        };
        QCOMPARE(run(true), run(false));
    }
    void reward_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 2048; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void reward() {
        QFETCH(int, scene);
        cv::RNG random(3675 + scene);
        const QStringList values{"获得奖励", "获得物品", "Rewards Obtained:", "Items Obtained", "退出",
                                 "再次挑战", "Leave",    "Challenge Again",   "使用结晶波片",   "波片不足",
                                 "60/240",   "确认",     "领取奖励",          "Other"};
        QVector<TextLine> lines;
        for (int i = 0; i < scene % 6; ++i)
            lines.append({values[random.uniform(0, int(values.size()))], {100, 20 * i, 100, 10}, .9});
        QCOMPARE(weeklyMaterialRewardConfirmed(lines),
                 reference_echo_farm::reference_weeklyMaterialRewardConfirmed(lines));
    }
    void actions_data() {
        QTest::addColumn<int>("operation");
        QTest::addColumn<int>("scene");
        for (int operation = 0; operation < 11; ++operation)
            for (int scene = 0; scene < (operation == 0 ? 128 : 16); ++scene)
                QTest::newRow(qPrintable(QString("%1-%2").arg(operation).arg(scene))) << operation << scene;
    }
    void actions() {
        QFETCH(int, operation);
        QFETCH(int, scene);
        try {
            const auto expected = trace<reference_echo_farm::EchoFarm>(operation, scene),
                       actual = trace<EchoFarm>(operation, scene);
            if (operation == 1 && scene % 5 != 0) {
                QCOMPARE(actual["events"], expected["events"]);
                QCOMPARE(actual["error"].toString(), QString{});
                QVERIFY(actual["time"].toDouble() > expected["time"].toDouble());
                return;
            }
            if (operation == 5 && scene % 5 != 0 && (scene & 1)) {
                QVERIFY(actual["error"].toString().contains("单人挑战"));
                const auto events = actual["events"].toArray();
                QCOMPARE(std::count_if(events.begin(), events.end(), [](const auto &event) {
                    return event.toObject()["op"] == "button" && event.toObject()["down"].toBool();
                }), 1);
                return;
            }
            QVERIFY2(actual == expected,
                     qPrintable(QString::fromUtf8(
                         QJsonDocument(QJsonObject{{"actual", actual}, {"expected", expected}})
                             .toJson(QJsonDocument::Compact))));
        } catch (const std::exception &e) {
            QFAIL(qPrintable(errorText(e)));
        }
    }
    void weeklyDifficultyWaitsForConfirmedPages() {
        for (const auto &mode : QStringList{"card", "desktop", "remote", "cloud"}) {
            const auto result = trace<EchoFarm>(5, 41, mode);
            const auto times = result["phase_times"].toArray();
            QCOMPARE(times.size(), 3);
            QVERIFY(times[1].toDouble() - times[0].toDouble() >= .65);
            QVERIFY(times[2].toDouble() - times[1].toDouble() >= .75);
        }
    }
};
QTEST_GUILESS_MAIN(EchoContracts)
#include "test_echo_contract.moc"
