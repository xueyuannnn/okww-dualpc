#include "profile_context_replay.hpp"
#include "runtime/endgame_plan.hpp"
#include "runtime/task_queue.hpp"
#include <QtTest>
#include <thread>
using namespace okww;
using namespace okww::runtime;
class ProfileContracts final : public QObject {
    Q_OBJECT
  private slots:
    void globalBattleAndRaidPrecedence() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto catalog=QFINDTESTDATA("../resources/catalog.json");
        QVERIFY(!catalog.isEmpty());
        const QString home="AutoCombatTask",global="Global Battle Mode",local="Battle Start Mode";
        const QStringList raids{"TowerTask","WastesTask","MatrixTask"};
        Profile p(dir.path(),catalog);
        auto entry=[&](const QString &key){
            for(auto v:p.catalog().value("tasks").toArray())
                if(v.toObject().value("id")==key)return v.toObject();
            return QJsonObject{};
        };
        QCOMPARE(p.value(home,global).toString(),QString("recognition"));
        for(const auto &id:raids){
            QCOMPARE(p.value(id,local).toString(),QString("inherit"));
            QCOMPARE(p.raidConfig(id).value(local).toString(),QString("recognition"));
        }
        // Keep the two protocol snapshots and non-raid tasks independent.
        const auto beforeDaily=p.group("DailyTask2");
        p.set(home,global,"forced_f");
        QJsonObject frozen=raid::matrixSnapshot(entry("MatrixTask"),true);
        QCOMPARE(frozen.value(local).toString(),QString("forced_f"));
        QCOMPARE(raid::matrixSnapshot(entry("MatrixTask"),false).value(local).toString(),QString("forced_f"));
        for(const auto &id:raids){
            QCOMPARE(raid::values(entry(id)).value(local).toString(),QString("forced_f"));
            QCOMPARE(p.raidConfig(id).value(local).toString(),QString("forced_f"));
            QVERIFY(!QFile::exists(dir.filePath(id+".json")));
        }
        p.set("TowerTask",local,"recognition");
        p.set("WastesTask",local,"off");
        p.set(home,global,"off");
        QVERIFY(!p.value(home,"_enabled").toBool());
        QCOMPARE(p.raidConfig("TowerTask").value(local).toString(),QString("recognition"));
        QCOMPARE(p.raidConfig("WastesTask").value(local).toString(),QString("off"));
        QCOMPARE(p.raidConfig("MatrixTask").value(local).toString(),QString("off"));
        p.set(home,global,"recognition");
        QVERIFY(p.value(home,"_enabled").toBool());
        QCOMPARE(raid::values(entry("WastesTask")).value(local).toString(),QString("off"));
        p.set("MatrixTask","Retry Count",2);
        QCOMPARE(p.value("MatrixTask",local).toString(),QString("inherit"));
        p.set("TowerTask",local,"inherit");
        p.set(home,global,"forced_f");
        Profile reload(dir.path(),catalog);
        QCOMPARE(reload.raidConfig("TowerTask").value(local).toString(),QString("forced_f"));
        QCOMPARE(reload.value("TowerTask",local).toString(),QString("inherit"));
        QCOMPARE(reload.value("WastesTask",local).toString(),QString("off"));
        QCOMPARE(reload.group("DailyTask2"),beforeDaily);
        TaskQueue q;
        const auto item=q.add("MatrixTask","saved",frozen);
        QVERIFY(!item.isEmpty());
        p.set(home,global,"off");
        QVERIFY(q.begin());
        const auto dispatched=q.dispatch();QVERIFY(dispatched);
        {
            Profile::ThreadOverride scope(p,"MatrixTask",dispatched->config);
            QCOMPARE(p.raidConfig("MatrixTask").value(local).toString(),QString("forced_f"));
            QCOMPARE(p.value(home,global).toString(),QString("off"));
        }
        QCOMPARE(p.raidConfig("MatrixTask").value(local).toString(),QString("off"));
        QCOMPARE(raid::values(entry("MatrixTask")).value(local).toString(),QString("off"));
        p.set(home,"_enabled",true);
        QCOMPARE(p.value(home,global).toString(),QString("recognition"));
        p.set(home,"_enabled",false);p.reset(home);
        QCOMPARE(p.value(home,global).toString(),QString("off"));
        QVERIFY(!p.value(home,"_enabled").toBool());
        QVERIFY_EXCEPTION_THROWN(p.set(home,global,"inherit"),std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(p.set("MatrixTask",local,"broken"),std::runtime_error);
        TaskQueue invalid;frozen[local]="inherit";invalid.add("MatrixTask","bad",frozen);
        QVERIFY(!invalid.begin());
        QVERIFY(!raid::preflight("MatrixTask",raid::Directory{},frozen).isEmpty());
        QCOMPARE(raid::resolvedBattle(frozen,QJsonValue{}).value(local).toString(),QString("off"));
    }
    void migrateBattleWithoutWritingOldFiles() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto catalog=QFINDTESTDATA("../resources/catalog.json");QVERIFY(!catalog.isEmpty());
        writeJson(dir.filePath("AutoCombatTask.json"),{{"_enabled",false}});
        writeJson(dir.filePath("TowerTask.json"),{{"Start with F",true},{"Auto Combat",false}});
        writeJson(dir.filePath("WastesTask.json"),{{"Battle Start Mode","forced_f"}});
        Profile p(dir.path(),catalog);
        QCOMPARE(p.value("AutoCombatTask","Global Battle Mode").toString(),QString("off"));
        QCOMPARE(p.raidConfig("TowerTask").value("Battle Start Mode").toString(),QString("legacy"));
        QVERIFY(p.raidConfig("TowerTask").value("Start with F").toBool());
        QVERIFY(!p.raidConfig("TowerTask").value("Auto Combat").toBool());
        QCOMPARE(p.raidConfig("WastesTask").value("Battle Start Mode").toString(),QString("forced_f"));
        QCOMPARE(p.raidConfig("MatrixTask").value("Battle Start Mode").toString(),QString("off"));
        QVERIFY(!readJson(dir.filePath("AutoCombatTask.json")).contains("Global Battle Mode"));
        QVERIFY(!readJson(dir.filePath("TowerTask.json")).contains("Battle Start Mode"));
        QVERIFY(!QFile::exists(dir.filePath("MatrixTask.json")));
    }
    void towerPhysicalProfileRoundTrip(){
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto catalog=QFINDTESTDATA("../resources/catalog.json");QVERIFY(!catalog.isEmpty());
        const QString mode="TowerTask";const auto path=dir.filePath(mode+".json");
        Profile fresh(dir.path(),catalog);
        auto plan=raid::Plan::read(mode,fresh.value(mode,raid::planKey).toString());
        QVERIFY(plan.error.isEmpty());QVERIFY(plan.floorTeams);
        QCOMPARE(plan.sidePolicy.scope(0),QString("4"));QCOMPARE(plan.sidePolicy.scope(2),QString("4"));
        QCOMPARE(plan.sidePolicy.scope(1),QString("1、2、3、4"));QVERIFY(!QFile::exists(path));
        const raid::Directory roster(fresh.catalog()["characters"].toArray());
        QVERIFY(roster.ids.size()>=36);
        auto team=[&](int i){QStringList names;for(auto &id:roster.ids.mid(3*i,3))names<<roster.display.value(id);return names.join(',');};
        for(int t=0;t<3;++t)for(int f=0;f<4;++f){
            QVERIFY(plan.setTowerCrew(fresh.group(mode),t,f,team(4*t+f)));
            fresh.set(mode,raid::planKey,plan.encode());
        }
        Profile reload(dir.path(),catalog);
        const auto saved=reload.raidConfig(mode);
        QVERIFY2(raid::preflight(mode,roster,saved).isEmpty(),qPrintable(raid::preflight(mode,roster,saved)));
        const auto reread=raid::Plan::read(mode,saved.value(raid::planKey).toString());
        QCOMPARE(reread.encode(),plan.encode());
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)QCOMPARE(reread.towerCrew(saved,t,f),team(4*t+f));
        reload.reset(mode);
        QCOMPARE(reload.value(mode,raid::planKey).toString(),raid::Plan::freshTower().encode());
        {
            Profile::ThreadOverride frozen(reload,mode,saved);
            const auto cfg=reload.raidConfig(mode);
            QCOMPARE(raid::Plan::read(mode,cfg.value(raid::planKey).toString()).towerCrew(cfg,1,3),team(7));
            QVERIFY(raid::preflight(mode,roster,cfg).isEmpty());
        }
        QCOMPARE(reload.value(mode,raid::planKey).toString(),raid::Plan::freshTower().encode());
        // A file predating Raid Plan is read without rewriting its contents.
        const QJsonObject old{{"Echo Tower Team",team(0)},{"Resonance Tower Team",team(1)},
                              {"Resonance Tower Upper Team",team(2)},{"Overdrive Tower Team",team(3)}};
        writeJson(path,old);Profile legacy(dir.path(),catalog);
        const auto cfg=legacy.group(mode);
        auto migrated=raid::Plan::read(mode,cfg.value(raid::planKey).toString());
        QVERIFY(!migrated.floorTeams);QCOMPARE(migrated.sidePolicy.scope(0),QString("1、2、3、4"));
        QCOMPARE(migrated.towerCrew(cfg,1,1),team(2));QCOMPARE(readJson(path),old);
        QVERIFY(migrated.setTowerCrew(cfg,1,1,team(4)));
        legacy.set(mode,raid::planKey,migrated.encode());
        Profile next(dir.path(),catalog);
        const auto after=next.group(mode);
        const auto imported=raid::Plan::read(mode,after.value(raid::planKey).toString());
        QCOMPARE(imported.towerCrew(after,1,1),team(4));QCOMPARE(imported.towerCrew(after,1,0),team(2));
        QCOMPARE(imported.towerCrew(after,1,2),team(1));QCOMPARE(after.value("Resonance Tower Upper Team"),old.value("Resonance Tower Upper Team"));
    }
    void taskSnapshotIsThreadScopedAndDoesNotWriteProfile() {
        profile_test::Fixture fixture(1);
        Profile profile(fixture.directory.filePath("snapshot"),fixture.catalog);
        const auto original=profile.value("task","key1");
        {
            Profile::ThreadOverride scope(profile,"task",{{"key1",3}});
            QCOMPARE(profile.value("task","key1").toInt(),3);
            QCOMPARE(profile.group("task")["key1"].toInt(),3);
            QJsonValue otherThread;
            std::thread worker([&] { otherThread=profile.value("task","key1"); }); worker.join();
            QCOMPARE(otherThread,original);
            { Profile::ThreadOverride nested(profile,"task",{{"key1",4}}); QCOMPARE(profile.value("task","key1").toInt(),4); }
            QCOMPARE(profile.value("task","key1").toInt(),3);
            scope.clear(); QCOMPARE(profile.value("task","key1"),original);
        }
        QCOMPARE(profile.value("task","key1"),original);
        Profile reread(fixture.directory.filePath("snapshot"),fixture.catalog);
        QCOMPARE(reread.value("task","key1"),original);
    }
    void configuration_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 2048; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void configuration() {
        QFETCH(int, scene);
        profile_test::Fixture fixture(scene);
        const auto expected = profile_test::replay<profile_reference::OriginalProfile>(fixture, "old", scene);
        const auto actual = profile_test::replay<Profile>(fixture, "new", scene);
        QCOMPARE(actual, expected);
    }
};
QTEST_GUILESS_MAIN(ProfileContracts)
#include "test_profile_contract.moc"
