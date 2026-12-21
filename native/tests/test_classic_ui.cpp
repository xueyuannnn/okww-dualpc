#include <QSlider>
#include <QTreeWidget>
#include <QTabBar>
#include "runtime/scheduler.hpp"
#include "runtime/scripts.hpp"
#include "runtime/team_store.hpp"
#include "runtime/template_store.hpp"
#include "runtime/axis_recorder.hpp"
#include "window.hpp"
#include "axis_video.hpp"
#include <QtTest>
#include <QtTest/qtestwheel.h>
#include "runtime/endgame_plan.hpp"
#include <QDesktopServices>
#include <QClipboard>
#include <QUrlQuery>
#include "visible_pointer.hpp"
#include "role_archive.hpp"
using namespace okww;
namespace okww {
struct WindowStartupTestAccess {
    static void start(Window &window) { window.startTask(); }
    static bool pending(const Window &window) { return window.pendingStart_.has_value(); }
    static void previewState(Window &window,bool automatic) {
        window.devicesRunning_=true;window.automation_=automatic;window.updateStartControl();
    }
    static bool ready(const Window &window) { return window.engineReady_; }
    static bool fieldsSaved(const Window &window) { return window.pendingFieldWrites_ == 0; }
    static void holdEngine(Window &window) { window.engineReady_ = false; window.engineLoadError_.clear(); }
    static bool waitingForEngine(const Window &window) {
        return window.pendingStart_ && window.pendingStart_->waitingForEngine;
    }
    static void timeout(Window &window) {
        QMetaObject::invokeMethod(&window.startupTimer_, "timeout", Qt::DirectConnection);
    }
    static void restore(Window &window) {
        window.handleEngineMessage({{"event", "ready"}, {"data", window.catalog_}});
    }
    static void stageRecovery(Window &window, int attempts = 0) {
        window.recoveryRequest_ = Window::StartRequest{"DailyTask2", false, 0., window.config_};
        window.recoveryRunClock_.start();
        window.taskRecoveryAttempts_ = attempts;
    }
    static bool scheduleRecovery(Window &window, bool pending = false) {
        return window.scheduleTaskRecovery({{"phase", "task"}, {"selected_task", "DailyTask2"},
                                             {"stamina_confirmation_pending", pending}});
    }
    static int recoveryDelay(const Window &window) { return window.taskRecoveryTimer_.remainingTime(); }
    static void cancelRecovery(Window &window) { window.cancelTaskRecovery(); }
    static void setPreviewFrame(Window &window, FramePtr frame) { window.previewFrame_ = std::move(frame); }
    static void recognitionSample(Window &window, QJsonObject data) {
        window.handleEngineMessage({{"event", "recognition_sample"}, {"task", "DailyTask2"}, {"data", data}});
        window.refreshPreviewRecognition();
    }
    static void expireRecognition(Window &window, const QString &key) {
        window.previewRecognitionValues_[key].second = nowNs() - 16'000'000'000LL;
        window.refreshPreviewRecognition();
    }
    static int recognitionInterval(const Window &window) { return window.recognitionTimer_.interval(); }
    static const runtime::TaskQueue &queue(const Window &window) { return window.taskQueue_; }
    static void sampleWorkshop(Window &window) {
        QJsonArray entries;
        for(int i=0;i<4;++i)entries.append(QJsonObject{{"id",QString("fixture-%1").arg(i)},
            {"team","verina,sanhua,encore"},{"team_display","维里奈 / 散华 / 安可"},
            {"name_display",QString("样本方案 %1").arg(i)},{"description_display",QString("离线简介 %1").arg(i)},
            {"author","验收夹具"},{"version","1.0"},{"compatible",true},{"downloaded",true}});
        window.workshopCatalog_={{"entries",entries}};
        emit window.workshopCatalogUpdated(window.workshopCatalog_);
    }
    // Only stage the local model. Never dispatch a real task or open a device.
    static bool activeQueueFixture(Window &w) {
        auto &q=w.taskQueue_;
        if (!qApp->property("offlineReview").toBool() || w.automation_ || w.pendingStart_ ||
            !w.currentTask_.isEmpty() || w.devicesRunning_ || !q.begin()) return false;
        auto next=q.dispatch();
        if(!next||!q.started(next->id))return false;
        w.refreshQueue_();
        return true;
    }
    static bool settleQueueFixture(Window &w) {
        auto &q=w.taskQueue_;
        const auto id=q.activeId();
        if(id.isEmpty()||w.queueSkipPending_!=id||!q.pausePending()||
           !q.finished(id,runtime::TaskQueue::Status::Skipped))return false;
        q.engineIdle();w.queueSkipPending_.clear();
        w.refreshQueue_();
        return !q.running()&&!w.devicesRunning_&&!w.pendingStart_&&!w.automation_;
    }
    static void appendLog(Window &window, const QString &message) { window.log(message); }
    static void setTaskField(Window &window,const QString &task,const QString &key,QJsonValue value,
                             std::function<void()> done) {
        window.send({{"op","task_config"},{"task",task},{"key",key},{"value",value}},
                    [done](auto) { done(); });
    }
};
}
class MailRecorder final : public QObject {
    Q_OBJECT
  public:
    QUrl opened;
    int count = 0;
  public slots:
    void record(const QUrl &url) { opened = url; ++count; }
};
class ClassicUiTests final : public QObject {
    Q_OBJECT
    const QString root = OKWW_SOURCE_ROOT;
    std::unique_ptr<Window> create(QTemporaryDir &data,
                                   std::function<void(Backend &, const Config &)> connector = {}) {
        auto config = Config::defaults();
        config.set("kmbox.host", "127.0.0.1");
        config.set("kmbox.port", 12345);
        config.set("kmbox.uuid", "12345678");
        config.set("kmbox.dry_run", true);
        config.set("kmbox.position_settle", 0.11);
        config.save(data.path() + "/dualpc.json");
        auto window = std::make_unique<Window>(root, data.path(), QString{}, std::move(connector));
        window->show();
        return window;
    }
    static classic::ExpandCard *card(Window &window, const QString &id) {
        return dynamic_cast<classic::ExpandCard *>(window.findChild<QFrame *>("task-" + id));
    }
    static void navigate(Window &window, const QString &id) {
        for (auto nav : window.findChildren<QListWidget *>())
            for (int i = 0; i < nav->count(); ++i)
                if (nav->item(i)->data(Qt::UserRole) == id) {
                    nav->setCurrentRow(i);
                    return;
                }
        QFAIL("原版导航入口缺失");
    }
    runtime::Profile profile(const QTemporaryDir &data) {
        return runtime::Profile(data.path() + "/configs-dualpc", root + "/native/resources/catalog.json");
    }
    std::unique_ptr<Window> pointerWindow(QTemporaryDir &data){return pointerWindow(data.path());}
    std::unique_ptr<Window> pointerWindow(const QString &data){
        if(!QFile::exists(data+"/dualpc.json"))writeJson(data+"/dualpc.json",Config::defaults().json);
        return std::make_unique<Window>(root,data,QString{},
            [](Backend &,const Config &){fail("离线点击测试禁止连接设备");},
            [](const Config &){return QJsonArray{};});
    }
    #include "tower_floor_journey.hpp"
    #include "atlas_journey.hpp"
    #include "raid_journey.hpp"
    #include "formation_journey.hpp"
    #include "daily_journey.hpp"
    #include "workspace_journey.hpp"
    #include "workspace_boundaries.hpp"
  private slots:
    void raidModeMemory(){exerciseRaidModes();}
    void middleFloorJourney(){exerciseTowerFloorJourney();}
    void raidSmoothRoster(){exerciseRaidScroller();}
    void raidPlanRoundTrip(){exerciseRaidPlans();}
    void atlasPointerJourney(){exerciseAtlas();}
    void saveAndRelaunchAllFormations(){exerciseFormationJourney();}
    void homeAndDeviceControls(){exerciseHomeAndDevice();}
    void axisAndWorkshopControls(){exerciseAxisAndTeams();}
    void settingsAndLogControls(){exerciseSettings();}
    void endgamePointerControls(){exerciseEndgameControls();}
    void detailGuideControls(){exerciseGuideDetails();}
    void activeQueueControls(){exerciseQueueControls();}
    void queueAndDockPointerRoundTrip(){exerciseQueue();}
    void dailyStrategyPointerRoundTrip(){exerciseDailyStrategy();}
    void guidePresetRoundTrip(){exerciseGuidePresets();}
    void guideAndMergePointerRoundTrip(){exerciseGuides();}
    void directFormationNavigation_data(){
        QTest::addColumn<int>("mode");
        QTest::newRow("tower")<<0;QTest::newRow("wastes")<<1;QTest::newRow("matrix")<<2;
    }
    void directFormationNavigation(){
        using P=NativeClickScope;
        QFETCH(int,mode); P isolated;QTemporaryDir data;
        auto seed=profile(data);QStringList all;
        for(auto value:seed.catalog()["characters"].toArray())all<<value.toObject()["name"].toString();
        QVERIFY(all.size()>=18);
        const auto team=[&](int n){return all.mid(n*3,3).join(',');};
        const QStringList keys{"Echo Tower Team","Resonance Tower Team","Overdrive Tower Team"};
        for(int i=0;i<3;++i){
            seed.set("TowerTask",keys[i],team(i));
            seed.set("TowerTask",QString(keys[i]).replace(" Team"," Upper Team"),team(3+i));
        }
        seed.set("WastesTask","Upper Half Team",team(0));seed.set("WastesTask","Lower Half Team",team(1));
        seed.set("MatrixTask","Team List",team(0)+";"+team(1)+";"+team(2));
        auto window=pointerWindow(data);
        P::open(window.get());QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        QVERIFY(P::go(window.get(),"endgame"));
        auto modes=window->findChild<QListWidget*>("endgameModes");
        auto list=window->findChild<QListWidget*>("endgameTeamSlots");
        auto tabs=window->findChild<QTabBar*>("towerTabs");
        auto mini=[&](int n){return window->findChild<QPushButton*>("formationPreview"+QString::number(n));};
        QVERIFY(P::item(modes,mode));
        if(mode==0){
            for(int i:{2,1,0}){QVERIFY(P::tab(tabs,i));QCOMPARE(P::payload(list),team(i));}
            QVERIFY(P::hit(window->findChild<QCheckBox*>("splitTower")));
            QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
            P::flush();
            for(int i:{2,1,0}){
                QVERIFY(P::tab(tabs,i));
                for(int j:{0,1}){
                    QVERIFY(P::hit(mini(j)));QCOMPARE(P::payload(list),team(i+(j==0?3:0)));
                    QVERIFY(mini(j)->isChecked());P::state(window.get(),"tower");
                }
            }
        }else{
            for(int i=mode;i>=0;--i){
                QVERIFY(P::hit(mini(i)));QCOMPARE(P::payload(list),team(i));QVERIFY(mini(i)->isChecked());
                P::state(window.get(),"distinct");
            }
        }
        QVERIFY(P::item(list,2));QVERIFY(P::item(list,1));QVERIFY(P::item(list,0));
        auto key=window->findChild<QToolButton*>("endgameCharacter11");
        QVERIFY(key);auto newName=key->property("characterName").toString();
        QVERIFY(P::hit(key));QCOMPARE(list->item(0)->data(Qt::UserRole).toString(),newName);
        auto expected=P::payload(list);P::state(window.get(),"after edit");
        P::snapshot(window.get(),QString("edit-%1").arg(mode));
        if(mode==0){
            QVERIFY(P::tab(tabs,1));QCOMPARE(P::payload(list),team(1));QVERIFY(P::tab(tabs,0));
        }else{
            QVERIFY(P::hit(mini(1)));P::state(window.get(),"after switch");
            QCOMPARE(P::payload(list),team(1));QVERIFY(P::hit(mini(0)));
        }
        QCOMPARE(P::payload(list),expected);P::state(window.get(),"restored");
    }
    void blankFormationHasAVisibleNextStep_data(){
        QTest::addColumn<int>("mode");
        QTest::newRow("shared")<<0;QTest::newRow("wastes")<<1;QTest::newRow("matrix")<<2;
    }
    void blankFormationHasAVisibleNextStep(){
        using P=NativeClickScope;
        QFETCH(int,mode);P isolated;QTemporaryDir data;
        auto window=pointerWindow(data);
        P::open(window.get());QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        QVERIFY(P::go(window.get(),"endgame"));auto modes=window->findChild<QListWidget*>("endgameModes");
        auto deck=window->findChild<QListWidget*>("endgameTeamSlots");QVERIFY(P::item(modes,mode));
        P::state(window.get(),"initial blank");
        auto a=window->findChild<QToolButton*>("endgameCharacter0");QVERIFY(a&&a->isEnabled());
        auto first=a->text();QVERIFY(P::hit(a));P::state(window.get(),"first clicked");
        auto b=window->findChild<QToolButton*>("endgameCharacter1");QVERIFY(b&&b->isEnabled());
        auto second=b->text();QVERIFY(P::hit(b));P::state(window.get(),"second clicked");
        QCOMPARE(deck->item(0)->data(Qt::UserRole).toString(),first);
        QCOMPARE(deck->item(1)->data(Qt::UserRole).toString(),second);QCOMPARE(deck->currentRow(),2);
        QVERIFY(P::item(modes,(mode+1)%3));QVERIFY(P::item(modes,mode));
        QCOMPARE(deck->item(0)->data(Qt::UserRole).toString(),first);
        QCOMPARE(deck->item(1)->data(Qt::UserRole).toString(),second);
    }
    void sharedDockTracksPolicyAndOrder() {
        QTemporaryDir data; auto window=create(data); window->resize(1600,900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"queue");
        auto list=window->findChild<QListWidget*>("queueItems");
        auto dock=window->findChild<QTableWidget*>("dockQueue");
        auto repeat=window->findChild<QSpinBox*>("queueRepeat");
        auto condition=window->findChild<QComboBox*>("queuePrerequisite");
        auto first=window->findChild<QPushButton*>("queueQuick-TowerTask");
        auto second=window->findChild<QPushButton*>("queueQuick-TacetTask2");
        auto move=window->findChild<QPushButton*>("queueUp");
        QVERIFY(list&&dock&&repeat&&condition&&first&&second&&move);
        first->click();second->click();
        QCOMPARE(list->count(),2);QCOMPARE(list->currentRow(),1);
        repeat->setValue(4);
        condition->setCurrentIndex(1); Q_EMIT condition->activated(1);
        const auto &model=WindowStartupTestAccess::queue(*window);
        QCOMPARE(model.items().at(1).repeats,4);
        QVERIFY(model.items().at(1).prerequisite==runtime::TaskQueue::Prerequisite::PreviousSucceeded);
        QCOMPARE(dock->rowCount(),2);QVERIFY(dock->item(1,4)->text().contains('4'));
        move->click();QCOMPARE(model.items().first().task,QString("TacetTask2"));
        QCOMPARE(model.items().first().repeats,4);
        QCOMPARE(dock->item(0,1)->text(),model.items().first().title);
        navigate(*window,"home");QTRY_VERIFY(dock->isVisible());
        auto toggle=window->findChild<QToolButton*>("dockToggle");QVERIFY(toggle);
        toggle->click();QVERIFY(!dock->isVisible());toggle->click();QVERIFY(dock->isVisible());
        QVERIFY(!model.running());
    }
    void numericF2RowsAreSeparateAndUnknownBossIsGeneric() {
        QTemporaryDir data;
        profile(data).set("FarmEchoTask2","Teleport to Boss","Boss Challenge");
        auto window=create(data);window->resize(1600,900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"daily");
        auto target=window->findChild<QSpinBox*>("f2TargetRow");
        auto commit=window->findChild<QPushButton*>("applyF2Target");
        auto start=window->findChild<QPushButton*>("dailyStart");
        auto enqueue=window->findChild<QPushButton*>("dailyEnqueue");
        auto tab1=window->findChild<QPushButton*>("daily-TacetTask2");
        auto tab2=window->findChild<QPushButton*>("daily-ForgeryTask2");
        auto tab3=window->findChild<QPushButton*>("daily-FarmEchoTask2");
        auto slider=window->findChild<QSlider*>("f2TargetSlider");
        QVERIFY(target&&commit&&enqueue&&start&&tab1&&tab2&&tab3&&slider);
        tab3->click();QVERIFY(target->isVisible());
        target->setValue(7);QVERIFY(!start->isEnabled()&&!enqueue->isEnabled());
        commit->click();QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCOMPARE(profile(data).value("FarmEchoTask2","Which Boss Challenge to Teleport").toInt(),7);
        QCOMPARE(profile(data).value("FarmEchoTask2","Boss").toString(),QString("Other"));
        QVERIFY(enqueue->isEnabled());enqueue->click();
        const auto &q=WindowStartupTestAccess::queue(*window);QCOMPARE(q.items().size(),1);
        QCOMPARE(q.items().first().config["Which Boss Challenge to Teleport"].toInt(),7);
        navigate(*window,"daily");tab1->click();
        QCOMPARE(slider->minimum(),1);QCOMPARE(slider->maximum(),30);
        slider->setValue(3);QCOMPARE(target->value(),3);commit->click();QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCOMPARE(profile(data).value("TacetTask2","Which Tacet Suppression to Farm").toInt(),3);
        tab2->click(); target->setValue(9);commit->click();
        QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCOMPARE(profile(data).value("ForgeryTask2","Which Forgery Challenge to Farm").toInt(),9);
        tab3->click();QCOMPARE(target->value(),7);
        tab1->click();QCOMPARE(target->value(),3);
        tab2->click();QCOMPARE(target->value(),9);
    }
    void dailyCardsRespectEachTasksActualCatalogAndPendingRow() {
        QTemporaryDir data;auto window=create(data);window->resize(1600,900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"daily");
        auto primary=window->findChild<QPushButton*>("dailyPrimary");
        auto alternate=window->findChild<QPushButton*>("dailyAlternate");
        auto target=window->findChild<QSpinBox*>("f2TargetRow");
        auto tacet=window->findChild<QPushButton*>("daily-TacetTask2");
        auto forgery=window->findChild<QPushButton*>("daily-ForgeryTask2");
        auto farm=window->findChild<QPushButton*>("daily-FarmEchoTask2");
        auto merge=window->findChild<QPushButton*>("daily-MergeEchoTask");
        QVERIFY(primary&&alternate&&target&&tacet&&forgery&&farm&&merge);
        tacet->click();QTRY_VERIFY(primary->isVisible()&&primary->isChecked());
        target->setValue(12);QVERIFY(!primary->isEnabled()&&!alternate->isEnabled());
        target->setValue(1);QVERIFY(alternate->isEnabled());
        alternate->click();QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCOMPARE(profile(data).value("TacetTask2","Reward Claim Mode").toString(),QString("Single"));
        forgery->click();QVERIFY(primary->isChecked()&&!alternate->isChecked());
        farm->click();QVERIFY(primary->text().contains("指定副本"));alternate->click();
        QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCOMPARE(profile(data).value("FarmEchoTask2","Farm Mode").toString(),QString("Cycle All Dungeons"));
        primary->click();QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCOMPARE(profile(data).value("FarmEchoTask2","Farm Mode").toString(),QString("Single Boss"));
        tacet->click();QVERIFY(!primary->isChecked()&&alternate->isChecked());
        merge->click();QVERIFY(!primary->isVisible()&&!alternate->isVisible());
        QVERIFY(WindowStartupTestAccess::queue(*window).items().isEmpty());
    }
    void echoReviewProtectsUnknownLockedAndElementalItems() {
        QTemporaryDir data;auto window=create(data);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"daily");
        auto merge=window->findChild<QPushButton*>("daily-MergeEchoTask");
        auto editor=window->findChild<QPlainTextEdit*>("echoReviewInput");
        auto status=window->findChild<QLabel*>("echoReviewResult");
        auto quantity=window->findChild<QSpinBox*>("discardedCount");
        QVERIFY(merge&&editor&&status&&quantity);merge->click();
        editor->setPlainText("生命值\n防御力+12%\n生命值 锁定\n生命值 暴击伤害\n防御力有未知副词条\n气动伤害加成\n治疗");
        QVERIFY(status->text().contains("候选 2 件"));QVERIFY(status->text().contains("复核 5 件"));
        auto rows=window->findChild<QTreeWidget*>("echoReviewList");
        auto filter=window->findChild<QComboBox*>("echoReviewFilter");
        QVERIFY(rows&&filter);QCOMPARE(rows->topLevelItemCount(),7);
        filter->setCurrentIndex(1);QCOMPARE(rows->topLevelItemCount(),5);
        editor->setPlainText("生命值\n\n气动伤害加成\n防御力+12%");
        QCOMPARE(rows->topLevelItemCount(),1);
        QCOMPARE(rows->topLevelItem(0)->text(0),QString("3"));
        filter->setCurrentIndex(2);QCOMPARE(rows->topLevelItemCount(),2);
        QCOMPARE(rows->topLevelItem(1)->text(0),QString("4"));
        quantity->setValue(342); QStringList amounts;
        for(auto label:window->findChildren<QLabel*>("statNumber"))amounts<<label->text();
        QVERIFY(amounts.contains("3 批")&&amounts.contains("60 组")&&amounts.contains("42 件"));
        QVERIFY(WindowStartupTestAccess::queue(*window).items().isEmpty());
    }
    void towerSplitAndCrossTeamLocksRoundTrip() {
        QTemporaryDir data;auto seed=profile(data);
        const auto roster=seed.catalog()["characters"].toArray();
        QStringList names;for(auto c:roster)names<<c.toObject()["name"].toString();
        QVERIFY(names.size()>=12);
        const auto a=names.mid(0,3).join(','),b=names.mid(3,3).join(','),c=names.mid(6,3).join(',');
        seed.set("TowerTask","Echo Tower Team",a);seed.set("TowerTask","Echo Tower Upper Team",b);
        seed.set("WastesTask","Upper Half Team",a);seed.set("WastesTask","Lower Half Team",b);
        seed.set("MatrixTask","Team List",a+";"+b+";"+c);
        auto window=create(data);window->resize(1600,900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"endgame");
        auto groups=window->findChild<QComboBox*>("endgameTeamGroup");
        auto modes=window->findChild<QListWidget*>("endgameModes");
        auto active=window->findChild<QListWidget*>("endgameTeamSlots");
        auto split=window->findChild<QCheckBox*>("splitTower");
        auto part=window->findChild<QComboBox*>("towerPart");
        auto card=window->findChild<QToolButton*>("endgameCharacter0");
        auto matrixRail=window->findChild<QWidget*>("matrixPlanRail");
        auto element=window->findChild<QComboBox*>("rosterElement");
        auto role=window->findChild<QComboBox*>("rosterRole");
        QVERIFY(groups&&modes&&active&&split&&part&&card&&matrixRail&&element&&role);
        QCOMPARE(active->item(0)->text(),names[0]);split->click();
        QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));QVERIFY(part->isVisible());
        QVERIFY(profile(data).value("TowerTask","Split Tower Teams").toBool());
        auto top=window->findChild<QPushButton*>("formationPreview0");
        QVERIFY(top);top->click();QCOMPARE(active->item(0)->text(),names[3]);
        part->setCurrentIndex(0);QCOMPARE(active->item(0)->text(),names[0]);
        split->click();QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QVERIFY(!part->isVisible());QCOMPARE(profile(data).value("TowerTask","Echo Tower Upper Team").toString(),b);
        modes->setCurrentRow(1); groups->setCurrentIndex(1);
        QVERIFY(!card->isEnabled());QCOMPARE(card->property("usedBy").toString(),QString("上半已用"));
        element->setCurrentIndex(2);QCOMPARE(card->property("element").toInt(),1);
        element->setCurrentIndex(0);role->setCurrentIndex(3);
        QVERIFY(card->property("characterTags").toString().contains("辅助"));role->setCurrentIndex(0);
        modes->setCurrentRow(2);groups->setCurrentIndex(1);
        QVERIFY(!card->isEnabled());QVERIFY(card->property("usedBy").toString().contains("第 1 队"));
        auto selected=matrixRail->findChild<QPushButton*>("formationPreview1");
        QVERIFY(selected&&selected->isVisible()&&selected->isChecked());
        QTest::keyClick(selected,Qt::Key_Left,Qt::AltModifier);
        QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCOMPARE(profile(data).value("MatrixTask","Team List").toString(),b+";"+a+";"+c);
        QCOMPARE(groups->currentIndex(),0);
    }
    void logFilteringDoesNotDeleteUnderlyingHistory() {
        QTemporaryDir data;auto window=create(data);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"logs");
        auto filter=window->findChild<QComboBox*>("logSeverity");
        auto view=window->findChild<QPlainTextEdit*>("filteredLog");
        auto raw=window->findChild<QPlainTextEdit*>("logs");
        auto search=window->findChild<QLineEdit*>("logSearch");
        auto matches=window->findChild<QLabel*>("logMatchCount");
        QVERIFY(filter&&view&&raw&&search&&matches);
        WindowStartupTestAccess::appendLog(*window,"[WARN] 第一次重试");
        WindowStartupTestAccess::appendLog(*window,"[INFO] 初始化完成");
        WindowStartupTestAccess::appendLog(*window,"[ERROR] 收尾失败");
        filter->setCurrentIndex(2);QVERIFY(view->isVisible());
        QVERIFY(view->toPlainText().contains("第一次重试"));QVERIFY(!view->toPlainText().contains("初始化完成"));
        filter->setCurrentIndex(4);QVERIFY(!view->toPlainText().contains("重试"));
        search->setText("收尾失败");QTRY_COMPARE(matches->text(),QString("1 处匹配"));
        WindowStartupTestAccess::appendLog(*window,"第二次收尾失败");
        QTRY_COMPARE(matches->text(),QString("2 处匹配"));
        filter->setCurrentIndex(0);QVERIFY(raw->isVisible());
        QVERIFY(raw->toPlainText().contains("初始化完成")&&raw->toPlainText().contains("第一次重试"));
    }
    void localClipSeeksAndRejectsNonVideo() {
        QTemporaryDir data;
        const auto path=data.filePath("capture.avi");
        cv::VideoWriter writer(path.toStdString(),cv::CAP_FFMPEG,cv::VideoWriter::fourcc('M','J','P','G'),10.,cv::Size(96,54));
        QVERIFY(writer.isOpened());
        for(int i=0;i<8;++i)writer.write(cv::Mat(54,96,CV_8UC3,i<4?cv::Scalar(20,40,230):cv::Scalar(225,50,10)));
        writer.release();
        axis::Decoder decoder(path);
        const auto early=decoder.read(.1),late=decoder.read(.5),again=decoder.read(.2);
        QVERIFY(!early.image.isNull()&&!late.image.isNull()&&!again.image.isNull());
        QVERIFY(early.image.pixelColor(50,25).red()>190);
        QVERIFY(late.image.pixelColor(50,25).blue()>190);
        QVERIFY(again.image.pixelColor(50,25).red()>190);
        QVERIFY(!decoder.read(9).message.isEmpty());
        axis::Decoder invalid(data.filePath("config.json"));QVERIFY(!invalid.read(0).message.isEmpty());
    }

    void queueSkipWaitsForCancellationBeforeNextTask() {
        QTemporaryDir data; const auto marker=data.filePath("skip-order.txt");
        auto makeScript=[&](const QString &name,const QString &body) {
            const auto id=runtime::scriptManage(root,data.path(),{{"op","create"},{"name",name}})["selected"].toString();
            const auto source="from ok import BaseTask\nfrom pathlib import Path\nclass "+name+"(BaseTask):\n    def run(self):\n"+body;
            runtime::scriptManage(root,data.path(),{{"op","save"},{"script",id},{"code",source}}); return id;
        };
        const auto a=makeScript("SkipFirst","        Path(r'"+marker+"').write_text('A')\n        self.sleep(5)\n        with Path(r'"+marker+"').open('a') as f: f.write('X')\n");
        const auto b=makeScript("SkipSecond","        with Path(r'"+marker+"').open('a') as f: f.write('B')\n");
        auto config=Config::defaults(); config.set("kmbox.host","127.0.0.1"); config.set("kmbox.port",12345);
        config.set("kmbox.uuid","12345678"); config.set("kmbox.dry_run",true);
        config.set("kmbox.position_settle",0.11); config.save(data.path()+"/dualpc.json");
        auto window=std::make_unique<Window>(root,data.path(),QString{},[](Backend &backend,const Config &cfg) { backend.start(cfg,true); });
        window->resize(1440,900); window->show(); QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"queue"); auto choices=window->findChild<QComboBox *>("queueTaskChoice");
        auto add=window->findChild<QPushButton *>("queueAdd"); auto skip=window->findChild<QPushButton *>("queueSkip");
        QVERIFY(choices && add && skip); QTRY_VERIFY_WITH_TIMEOUT(choices->findData(a)>=0 && choices->findData(b)>=0,30000);
        choices->setCurrentIndex(choices->findData(a)); add->click(); choices->setCurrentIndex(choices->findData(b)); add->click();
        QPushButton *start=nullptr; for(auto button:window->findChildren<QPushButton *>()) if(button->text()=="开始队列") { start=button; break; }
        QVERIFY(start); start->click(); QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker),45000);
        skip->click(); const auto &queue=WindowStartupTestAccess::queue(*window);
        QTRY_VERIFY_WITH_TIMEOUT(queue.items()[1].status==runtime::TaskQueue::Status::Completed,45000);
        QCOMPARE(queue.items()[0].status,runtime::TaskQueue::Status::Skipped);
        QTest::qWait(5500);
        QFile output(marker); QVERIFY(output.open(QIODevice::ReadOnly)); QCOMPARE(output.readAll(),QByteArray("AB"));
    }
    void queuePauseAtBoundaryAndResumeWithoutLosingState() {
        QTemporaryDir data; const auto marker=data.filePath("pause-order.txt");
        auto makeScript=[&](const QString &name,const QString &body) {
            const auto id=runtime::scriptManage(root,data.path(),{{"op","create"},{"name",name}})["selected"].toString();
            const auto source="from ok import BaseTask\nfrom pathlib import Path\nclass "+name+"(BaseTask):\n    def run(self):\n"+body;
            runtime::scriptManage(root,data.path(),{{"op","save"},{"script",id},{"code",source}}); return id;
        };
        const auto a=makeScript("PauseFirst","        Path(r'"+marker+"').write_text('A')\n        self.sleep(1.5)\n        Path(r'"+marker+"').write_text('Aa')\n");
        const auto b=makeScript("PauseSecond","        with Path(r'"+marker+"').open('a') as f: f.write('B')\n");
        auto config=Config::defaults(); config.set("kmbox.host","127.0.0.1"); config.set("kmbox.port",12345);
        config.set("kmbox.uuid","12345678"); config.set("kmbox.dry_run",true);
        config.set("kmbox.position_settle",0.11); config.save(data.path()+"/dualpc.json");
        auto window=std::make_unique<Window>(root,data.path(),QString{},[](Backend &backend,const Config &cfg) { backend.start(cfg,true); });
        window->resize(1440,900); window->show(); QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"queue"); auto choices=window->findChild<QComboBox *>("queueTaskChoice");
        auto add=window->findChild<QPushButton *>("queueAdd"); auto pause=window->findChild<QPushButton *>("queuePause");
        auto resume=window->findChild<QPushButton *>("queueResume"); QVERIFY(choices && add && pause && resume);
        QTRY_VERIFY_WITH_TIMEOUT(choices->findData(a)>=0 && choices->findData(b)>=0,30000);
        choices->setCurrentIndex(choices->findData(a)); add->click(); choices->setCurrentIndex(choices->findData(b)); add->click();
        QPushButton *start=nullptr; for(auto button:window->findChildren<QPushButton *>()) if(button->text()=="开始队列") { start=button; break; }
        QVERIFY(start); start->click(); QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker),45000);
        pause->click(); QTRY_VERIFY_WITH_TIMEOUT(!WindowStartupTestAccess::queue(*window).running(),45000);
        const auto &queue=WindowStartupTestAccess::queue(*window);
        QCOMPARE(queue.items()[0].status,runtime::TaskQueue::Status::Completed);
        QCOMPARE(queue.items()[1].status,runtime::TaskQueue::Status::Waiting);
        QFile paused(marker); QVERIFY(paused.open(QIODevice::ReadOnly)); QCOMPARE(paused.readAll(),QByteArray("Aa")); paused.close();
        resume->click(); QTRY_VERIFY_WITH_TIMEOUT(queue.items()[1].status==runtime::TaskQueue::Status::Completed,45000);
        QFile finished(marker); QVERIFY(finished.open(QIODevice::ReadOnly)); QCOMPARE(finished.readAll(),QByteArray("AaB"));
    }
    void queueRunsTwoScriptsInOrderWithoutHardwareInput() {
        QTemporaryDir data;
        const auto marker=data.filePath("queue-order.txt");
        auto makeScript=[&](const QString &name,const QString &letter) {
            const auto id=runtime::scriptManage(root,data.path(),{{"op","create"},{"name",name}})["selected"].toString();
            const auto source="from ok import BaseTask\nfrom pathlib import Path\nclass "+name+"(BaseTask):\n"
                "    def __init__(self, *args, **kwargs):\n        super().__init__(*args, **kwargs)\n        self.default_config = {'Value': 1}\n"
                "    def run(self):\n        with Path(r'"+marker+"').open('a') as f: f.write('"+letter+"'+str(self.config['Value']))\n";
            runtime::scriptManage(root,data.path(),{{"op","save"},{"script",id},{"code",source}}); return id;
        };
        const auto first=makeScript("QueueFirst","A"), second=makeScript("QueueSecond","B");
        QVERIFY(!first.isEmpty() && !second.isEmpty());
        auto config=Config::defaults();
        config.set("kmbox.host","127.0.0.1"); config.set("kmbox.port",12345);
        config.set("kmbox.uuid","12345678"); config.set("kmbox.dry_run",true);
        config.set("kmbox.position_settle",0.11); config.save(data.path()+"/dualpc.json");
        auto window=std::make_unique<Window>(root,data.path(),QString{},
            [](Backend &backend,const Config &cfg) { backend.start(cfg,true); });
        window->resize(1440,900); window->show();
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"queue");
        auto choices=window->findChild<QComboBox *>("queueTaskChoice");
        auto add=window->findChild<QPushButton *>("queueAdd"); QVERIFY(choices && add);
        QTRY_VERIFY_WITH_TIMEOUT(choices->findData(first)>=0 && choices->findData(second)>=0,30000);
        choices->setCurrentIndex(choices->findData(first)); add->click();
        choices->setCurrentIndex(choices->findData(second)); add->click();
        bool configured=false;
        WindowStartupTestAccess::setTaskField(*window,first,"Value",2,[&] { configured=true; });
        QTRY_VERIFY_WITH_TIMEOUT(configured,10000);
        QPushButton *start=nullptr;
        for(auto button:window->findChildren<QPushButton *>()) if(button->text()=="开始队列") { start=button; break; }
        QVERIFY(start); start->click();
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::queue(*window).items().size()==2 &&
            WindowStartupTestAccess::queue(*window).items()[1].status==runtime::TaskQueue::Status::Completed,90000);
        QFile output(marker); QVERIFY(output.open(QIODevice::ReadOnly)); QCOMPARE(output.readAll(),QByteArray("A1B1"));
        QCOMPARE(readJson(data.filePath("native-scripts.json"))[first].toObject()["values"].toObject()["Value"].toInt(),2);
        const auto &queue=WindowStartupTestAccess::queue(*window);
        QCOMPARE(queue.items()[0].status,runtime::TaskQueue::Status::Completed);
        QVERIFY(!queue.running());
    }
    void wideFormationSelectorAndElementKeysStayInSync() {
        QTemporaryDir data; auto window=create(data); window->resize(1600,900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"endgame");
        auto tabs=window->findChild<QTabBar*>("towerTabs");
        auto groups=window->findChild<QComboBox*>("endgameTeamGroup");
        auto filter=window->findChild<QComboBox*>("rosterElement");
        auto chip=window->findChild<QToolButton*>("rosterAffinity2");
        auto card=window->findChild<QToolButton*>("endgameCharacter0");
        auto modes=window->findChild<QListWidget*>("endgameModes");
        QVERIFY(tabs&&groups&&filter&&chip&&card&&modes);
        QTRY_VERIFY(tabs->isVisible()&&chip->isVisible());
        QCOMPARE(tabs->count(),3);QCOMPARE(tabs->currentIndex(),groups->currentIndex());
        QTest::mouseClick(tabs,Qt::LeftButton,Qt::NoModifier,tabs->tabRect(1).center());
        QCOMPARE(groups->currentIndex(),1);
        groups->setCurrentIndex(0);QCOMPARE(tabs->currentIndex(),0);
        QTest::mouseClick(chip,Qt::LeftButton);
        QCOMPARE(filter->currentIndex(),2);QVERIFY(chip->isChecked());
        QCOMPARE(card->property("element").toInt(),1);
        QTest::mouseClick(chip,Qt::LeftButton);
        QCOMPARE(filter->currentIndex(),0);QVERIFY(!chip->isChecked());
        filter->setCurrentIndex(2);QVERIFY(chip->isChecked());
        window->resize(1180,800);QTRY_VERIFY(filter->isVisible()&&!chip->isVisible());
        QCOMPARE(filter->currentIndex(),2);
        modes->setCurrentRow(1);QVERIFY(!tabs->isVisible());
    }
    void queueEditorSavesOnlyTheSelectedSnapshotAndNeverDispatchesIt() {
        QTemporaryDir data;auto window=create(data);window->resize(1600,900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"queue");
        auto tower=window->findChild<QPushButton*>("queueQuick-TowerTask");
        auto daily=window->findChild<QPushButton*>("queueQuick-TacetTask2");
        auto recognize=window->findChild<QPushButton*>("queueRecognize");
        auto forced=window->findChild<QPushButton*>("queueForcedF");
        auto panel=window->findChild<QWidget*>("queueBattleChoice");
        auto list=window->findChild<QListWidget*>("queueItems");
        auto startDraft=window->findChild<QPushButton*>("queueSavePlan");
        auto name=window->findChild<QLineEdit*>("queuePlanName");
        auto save=window->findChild<QPushButton*>("queuePlanConfirm");
        auto cancel=window->findChild<QPushButton*>("queuePlanCancel");
        auto plans=window->findChild<QListWidget*>("queuePlans");
        QVERIFY(tower&&daily&&recognize&&forced&&panel&&list&&startDraft&&name&&save&&cancel&&plans);
        startDraft->click();QVERIFY(name->isVisible());name->setText("  示例方案  ");QVERIFY(save->isEnabled()); // empty plans are valid
        tower->click();QVERIFY(panel->isVisible());QVERIFY(save->isEnabled());
        const auto &model=WindowStartupTestAccess::queue(*window);
        const auto original=model.items()[0].config;
        forced->click();QVERIFY(forced->isChecked()&&!recognize->isChecked());
        QCOMPARE(model.items()[0].config["Battle Start Mode"].toString(),QString("forced_f"));
        tower->click();QCOMPARE(model.items()[1].config,original);
        QVERIFY(recognize->isChecked());recognize->click();QVERIFY(!recognize->isChecked()&&!forced->isChecked());
        QCOMPARE(model.items()[1].config["Battle Start Mode"].toString(),QString("off"));
        recognize->click();QVERIFY(recognize->isChecked()&&!forced->isChecked());
        QCOMPARE(model.items()[0].config["Battle Start Mode"].toString(),QString("forced_f"));
        daily->click();QVERIFY(!panel->isVisible());
        list->setCurrentRow(0);QVERIFY(panel->isVisible()&&forced->isChecked());
        save->click();QCOMPARE(plans->count(),1);QVERIFY(!name->isVisible());
        auto plan=plans->item(0)->data(Qt::UserRole).toJsonObject();
        QCOMPARE(plan["name"].toString(),QString("示例方案"));
        runtime::TaskQueue copy;QVERIFY(copy.restore(plan["queue"].toObject()));
        QCOMPARE(copy.items()[0].config,model.items()[0].config);QCOMPARE(copy.items()[1].config,model.items()[1].config);
        startDraft->click();name->setText("取消");cancel->click();QCOMPARE(plans->count(),1);
        QVERIFY(!copy.running()&&!model.running());QCOMPARE(model.items().size(),3);
    }
    void queueRowArrowsAndInlineSwitchUpdateTheSameQueue() {
        QTemporaryDir data; writeJson(data.path()+"/native-ui.json",{{"theme","dark"}});
        auto window=create(data); window->resize(1600,900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"queue");
        auto choices=window->findChild<QComboBox*>("queueTaskChoice");
        auto list=window->findChild<QListWidget*>("queueItems");
        auto add=window->findChild<QPushButton*>("queueAdd");
        QVERIFY(choices&&list&&add);QVERIFY(choices->count()>=2);
        choices->setCurrentIndex(0);add->click();choices->setCurrentIndex(1);add->click();
        QTRY_VERIFY(list->isVisible()&&list->count()==2);
        QCoreApplication::processEvents();
        const auto key=list->item(1)->data(Qt::UserRole).toString();
        auto hit=[&](int row,int offset) {
            auto r=list->visualItemRect(list->item(row));
            QPoint pt(r.right()-offset,r.center().y());
            QVERIFY(list->viewport()->rect().contains(pt));
            QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,pt);
        };
        hit(1,123);QTRY_COMPARE(list->item(0)->data(Qt::UserRole).toString(),key);
        QCOMPARE(WindowStartupTestAccess::queue(*window).items().first().id,key);
        hit(0,37);QTRY_COMPARE(list->item(0)->checkState(),Qt::Unchecked);
        QTRY_VERIFY(list->item(0)->text().contains("已停用"));
        hit(0,37);QTRY_COMPARE(list->item(0)->checkState(),Qt::Checked);
        hit(0,86);QTRY_COMPARE(list->item(1)->data(Qt::UserRole).toString(),key);
        QCOMPARE(WindowStartupTestAccess::queue(*window).items().last().id,key);
        QVERIFY(!WindowStartupTestAccess::queue(*window).running());
    }
    void queuePanelAddsAndReordersRealTasks() {
        QTemporaryDir data; auto config=Config::defaults();
        config.set("kmbox.host","127.0.0.1"); config.set("kmbox.port",12345);
        config.set("kmbox.uuid","12345678"); config.set("kmbox.dry_run",true);
        config.set("kmbox.position_settle",0.11); config.save(data.path()+"/dualpc.json");
        auto window=std::make_unique<Window>(root,data.path(),QString{});
        window->resize(1440,900); window->show();
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"queue");
        auto choices=window->findChild<QComboBox *>("queueTaskChoice");
        auto list=window->findChild<QListWidget *>("queueItems");
        auto add=window->findChild<QPushButton *>("queueAdd"); auto up=window->findChild<QPushButton *>("queueUp");
        auto start=window->findChild<QPushButton *>("queueStart");
        auto down=window->findChild<QPushButton *>("queueDown");
        auto remove=window->findChild<QPushButton *>("queueRemove");
        QVERIFY(choices && list && add && up && down && remove && start); QVERIFY(choices->count()>=2);
        QVERIFY(!start->isEnabled()); QVERIFY(!up->isEnabled()); QVERIFY(!remove->isEnabled());
        choices->setCurrentIndex(0); add->click();
        choices->setCurrentIndex(1); add->click();
        QCOMPARE(list->count(),2); const auto second=list->item(1)->data(Qt::UserRole).toString();
        list->setCurrentRow(1); QVERIFY(up->isEnabled()); QVERIFY(!down->isEnabled());
        up->click(); QCOMPARE(list->item(0)->data(Qt::UserRole).toString(),second);
        QVERIFY(!up->isEnabled()); QVERIFY(down->isEnabled()); QVERIFY(start->isEnabled());
        list->item(0)->setCheckState(Qt::Unchecked); QCOMPARE(list->item(0)->checkState(),Qt::Unchecked);
        QTRY_VERIFY(list->item(0)->text().contains("已停用"));
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if(!artifacts.isEmpty()) { QDir().mkpath(artifacts); QVERIFY(window->grab().save(artifacts+"/task-queue.png")); }
    }
    void logPageFindsRealEntriesWithoutRemovingThem() {
        QTemporaryDir data; auto window=create(data);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        WindowStartupTestAccess::appendLog(*window,"诊断标记 Alpha");
        WindowStartupTestAccess::appendLog(*window,"诊断标记 Beta");
        navigate(*window,"logs");
        auto search=window->findChild<QLineEdit *>("logSearch");
        auto count=window->findChild<QLabel *>("logMatchCount");
        auto next=window->findChild<QPushButton *>("logNext");
        auto previous=window->findChild<QPushButton *>("logPrevious");
        auto copy=window->findChild<QPushButton *>("logCopy");
        auto logs=window->findChild<QPlainTextEdit *>("logs");
        QVERIFY(search && count && next && previous && copy && logs && logs->isVisible());
        const auto before=logs->toPlainText();
        search->setText("诊断标记");
        QTRY_COMPARE(count->text(),QString("2 处匹配"));
        QVERIFY(next->isEnabled() && previous->isEnabled());
        next->click(); QCOMPARE(logs->textCursor().selectedText(),QString("诊断标记"));
        previous->click(); QCOMPARE(logs->textCursor().selectedText(),QString("诊断标记"));
        search->setText("不存在的检索词"); QTRY_COMPARE(count->text(),QString("0 处匹配"));
        QVERIFY(!next->isEnabled()); QVERIFY(!logs->textCursor().hasSelection()); QCOMPARE(logs->toPlainText(),before);
        copy->click(); QCOMPARE(QApplication::clipboard()->text(),before);
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if(!artifacts.isEmpty()) QVERIFY(window->grab().save(artifacts+"/logs-search.png"));
    }
    void homeUsesTopNavigation() {
        QTemporaryDir data;
        auto config=Config::defaults();
        config.set("kmbox.host", "127.0.0.1"); config.set("kmbox.port",12345);
        config.set("kmbox.uuid","12345678"); config.set("kmbox.dry_run",true);
        config.set("kmbox.position_settle",0.11); config.save(data.path()+"/dualpc.json");
        auto window=std::make_unique<Window>(root,data.path(),QString{});
        window->resize(1440,900); window->show();
        navigate(*window,"home");
        auto bar=window->findChild<QWidget *>("topNavigation");
        QVERIFY(bar && bar->isVisible());
        bool selected=false;
        for(auto button : bar->findChildren<QToolButton *>())
            if(button->property("topPage").toString()=="home") selected=button->isChecked();
        QVERIFY(selected);
        auto rail=window->findChild<QListWidget *>("navigation");
        auto toggle=window->findChild<QToolButton *>("navigationToggle");
        QVERIFY(rail && toggle);
        QListWidgetItem *home=nullptr, *devices=nullptr;
        for(int row=0;row<rail->count();++row) {
            auto item=rail->item(row);
            if(item->data(Qt::UserRole)=="home") home=item;
            if(item->data(Qt::UserRole)=="dualpc") devices=item;
        }
        QVERIFY(home && devices);
        QVERIFY(home->isHidden());
        QVERIFY(!devices->isHidden() && !devices->icon().isNull());
        toggle->click();
        QVERIFY(!home->isHidden() && rail->currentItem()==home);
        toggle->click();
        QVERIFY(home->isHidden() && !devices->isHidden());
        QVERIFY(window->findChild<QStackedWidget *>("classicPages")->currentWidget()->objectName()=="home");
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if(!artifacts.isEmpty()) { QDir().mkpath(artifacts); QVERIFY(window->grab().save(artifacts+"/home-layout.png")); }
    }
    void endgamePageSavesThreeSelectedCharacters() {
        QTemporaryDir data;
        auto config=Config::defaults();
        config.set("kmbox.host", "127.0.0.1"); config.set("kmbox.port",12345);
        config.set("kmbox.uuid","12345678"); config.set("kmbox.dry_run",true);
        config.set("kmbox.position_settle",0.11); config.save(data.path()+"/dualpc.json");
        auto window=std::make_unique<Window>(root,data.path(),QString{});
        window->resize(1440,900); window->show();
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window), 30000);
        navigate(*window,"endgame");
        auto slotList=window->findChild<QListWidget *>("endgameTeamSlots");
        auto group=window->findChild<QComboBox *>("endgameTeamGroup");
        QVERIFY(slotList && group); QCOMPARE(slotList->count(),3);
        bool hasDelay=false;
        auto fieldHost=window->findChild<QWidget *>("endgameFields");
        QVERIFY(fieldHost);
        for(auto label : fieldHost->findChildren<QLabel *>())
            if(label->text().contains("F 后等待") && label->isVisible()) hasDelay=true;
        QVERIFY(hasDelay);
        QStringList names;
        QString lastSelectedId;
        for(int i=0;i<3;++i) {
            auto button=window->findChild<QToolButton *>(QString("endgameCharacter%1").arg(i));
            QVERIFY(button && button->isVisible()); names.append(button->text()); lastSelectedId=button->property("characterId").toString();
            const auto position=button->pos();
            slotList->setCurrentRow(i); button->click();
            QCOMPARE(button->property("characterId").toString(),lastSelectedId);
            QCOMPARE(button->pos(),position);
        }
        QVERIFY(!window->findChild<QRadioButton *>("endgameForcedMode")->isEnabled());
        auto enqueue=window->findChild<QPushButton *>("endgameEnqueue");
        QVERIFY(enqueue && enqueue->isVisible());
        enqueue->click();
        QVERIFY(WindowStartupTestAccess::queue(*window).items().isEmpty());
        auto sort=window->findChild<QComboBox *>("endgameSort"); QVERIFY(sort);
        sort->setCurrentIndex(2);
        auto firstCard=window->findChild<QToolButton *>("endgameCharacter0");
        auto secondCard=window->findChild<QToolButton *>("endgameCharacter1");
        QVERIFY(firstCard && secondCard);
        QVERIFY(QString::compare(firstCard->property("characterId").toString(),secondCard->property("characterId").toString(),Qt::CaseInsensitive)<=0);
        sort->setCurrentIndex(1); QCOMPARE(firstCard->property("characterId").toString(),lastSelectedId);
        slotList->setCurrentRow(0);
        firstCard->click();
        QVERIFY(firstCard->isChecked());
        QCOMPARE(slotList->item(0)->data(Qt::UserRole).toString(),names[0]);
        QTest::qWait(50);
        const auto from=slotList->visualItemRect(slotList->item(0)).center();
        const auto to=slotList->visualItemRect(slotList->item(2)).center();
        QVERIFY(from!=to);
        QTest::mousePress(slotList->viewport(),Qt::LeftButton,Qt::NoModifier,from);
        QMouseEvent dragMove(QEvent::MouseMove,QPointF(to),QPointF(slotList->viewport()->mapToGlobal(to)),
                             Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(slotList->viewport(),&dragMove);
        QTest::mouseRelease(slotList->viewport(),Qt::LeftButton,Qt::NoModifier,to);
        names.move(0,2);
        QCOMPARE(slotList->item(2)->data(Qt::UserRole).toString(),names[2]);
        auto left=window->findChild<QToolButton *>("endgameSlotLeft"); QVERIFY(!left || !left->isVisible());
        slotList->setCurrentRow(2); QTest::keyClick(slotList,Qt::Key_Left,Qt::AltModifier); names.swapItemsAt(1,2);
        QCOMPARE(slotList->item(1)->data(Qt::UserRole).toString(),names[1]);
        auto savePreset=window->findChild<QPushButton *>("endgameSavePreset"); QVERIFY(savePreset);
        QTimer::singleShot(50,[] {
            if(auto dialog=qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                dialog->setTextValue("测试方案"); dialog->accept();
            }
        });
        savePreset->click();
        const auto presets=readJson(data.filePath("native-ui.json"))["endgame_team_presets"].toArray();
        QCOMPARE(presets.size(),1); QCOMPARE(presets.first().toObject()["name"].toString(),QString("测试方案"));
        auto scroll=window->findChild<QScrollArea *>("endgameScroller");
        auto lastCard=window->findChild<QToolButton *>("endgameCharacter11"); QVERIFY(scroll && lastCard);
        const QRect viewport(scroll->viewport()->mapTo(window.get(),QPoint(0,0)),scroll->viewport()->size());
        const QRect cardRect(lastCard->mapTo(window.get(),QPoint(0,0)),lastCard->size());
        QVERIFY2(viewport.contains(cardRect),"3×4 角色网格在常规窗口内被裁切");
        QPushButton *save=nullptr;
        for (auto button : window->findChildren<QPushButton *>())
            if(button->text()=="保存当前队伍") { save=button; break; }
        QVERIFY(save); save->click();
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("TowerTask","Echo Tower Team").toString(),names.join(','),5000);
        QVERIFY(window->findChild<QRadioButton *>("endgameForcedMode")->isEnabled());
        const auto priorF=profile(data).value("TowerTask","Start with F");
        const auto priorAuto=profile(data).value("TowerTask","Auto Combat");
        group->setCurrentIndex(1);
        auto forced=window->findChild<QRadioButton *>("endgameForcedMode");
        auto automatic=window->findChild<QRadioButton *>("endgameRecognitionMode");
        QVERIFY(forced && automatic);
        QVERIFY(forced->height()>=72 && automatic->height()>=72);
        QTest::mouseClick(forced,Qt::LeftButton,Qt::NoModifier,QPoint(forced->width()-6,forced->height()-6));
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("TowerTask","Battle Start Mode").toString(),QString("forced_f"),5000);
        QVERIFY(forced->isChecked() && !automatic->isChecked());
        QCOMPARE(group->currentIndex(),1);
        QCOMPARE(profile(data).value("TowerTask","Start with F"),priorF);
        QCOMPARE(profile(data).value("TowerTask","Auto Combat"),priorAuto);
        auto legacy=window->findChild<QPushButton *>("endgameRestoreLegacy");
        QVERIFY(legacy && legacy->isVisible()); legacy->click();
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("TowerTask","Battle Start Mode").toString(),QString("legacy"),5000);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        QCOMPARE(group->currentIndex(),1);
        QCOMPARE(profile(data).value("TowerTask","Start with F"),priorF);
        QCOMPARE(profile(data).value("TowerTask","Auto Combat"),priorAuto);
        group->setCurrentIndex(0);
        int checked=0;
        for(int i=0;i<12;++i) {
            auto button=window->findChild<QToolButton *>(QString("endgameCharacter%1").arg(i));
            if(button && button->isVisible() && button->isChecked()) ++checked;
        }
        QCOMPARE(checked,3);
        forced->click();
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("TowerTask","Battle Start Mode").toString(),QString("forced_f"),5000);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if(!artifacts.isEmpty()) { QDir().mkpath(artifacts); QVERIFY(window->grab().save(artifacts+"/endgame-config.png")); }
        enqueue->click();
        const auto &queued=WindowStartupTestAccess::queue(*window).items();
        QCOMPARE(queued.size(),1);
        QCOMPARE(queued[0].task,QString("TowerTask"));
        QCOMPARE(queued[0].config["Echo Tower Team"].toString(),names.join(','));
        QCOMPARE(queued[0].config["Battle Start Mode"].toString(),QString("forced_f"));
        QCOMPARE(queued[0].status,runtime::TaskQueue::Status::Waiting);
        QVERIFY(window->findChild<QListWidget *>("queueItems")->isVisible());
        auto inspect=window->findChild<QPushButton *>("queueInspect");
        QVERIFY(inspect && inspect->isEnabled());
        bool displayedMode=false, displayedTeam=false;
        QTimer::singleShot(50,window.get(),[&] {
            auto dialog=window->findChild<QDialog *>("queueSnapshotDialog");
            if(!dialog) { QTest::keyClick(QApplication::activeModalWidget(),Qt::Key_Escape); return; }
            if(auto table=dialog->findChild<QTableWidget *>("queueSnapshotTable")) {
                for(int row=0;row<table->rowCount();++row) {
                    const auto value=table->item(row,1)->text();
                    displayedMode |= value=="按 F 开启战斗";
                    displayedTeam |= value==names.join(',');
                }
                if(!artifacts.isEmpty()) dialog->grab().save(artifacts+"/queue-snapshot.png");
            }
            dialog->reject();
        });
        inspect->click();
        QVERIFY(displayedMode && displayedTeam);
    }
    void endgameRetainsSelectedTeamAcrossModeUpdates() {
        QTemporaryDir data;
        auto config=Config::defaults(); config.set("kmbox.dry_run",true); config.save(data.path()+"/dualpc.json");
        const auto characters=readJson(root+"/native/resources/catalog.json")["characters"].toArray();
        QVERIFY(characters.size()>=6);
        QStringList names;
        for(int i=0;i<6;++i) names << characters[i].toObject()["name"].toString();
        const auto upper=names.mid(0,3).join(','); const auto lower=names.mid(3,3).join(',');
        auto settings=profile(data);
        settings.set("WastesTask","Upper Half Team",upper); settings.set("WastesTask","Lower Half Team",lower);
        settings.set("MatrixTask","Team List",upper+";"+lower);
        auto window=std::make_unique<Window>(root,data.path(),QString{}); window->resize(1440,900); window->show();
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window),30000);
        navigate(*window,"endgame");
        auto modes=window->findChild<QListWidget *>("endgameModes");
        auto group=window->findChild<QComboBox *>("endgameTeamGroup");
        auto teamSlots=window->findChild<QListWidget *>("endgameTeamSlots");
        auto automatic=window->findChild<QRadioButton *>("endgameRecognitionMode");
        auto upperButton=window->findChild<QToolButton *>("endgameUpperTeam");
        auto lowerButton=window->findChild<QToolButton *>("endgameLowerTeam");
        auto search=window->findChild<QLineEdit *>("endgameCharacterSearch");
        auto empty=window->findChild<QLabel *>("endgameRosterEmpty");
        QVERIFY(modes && group && teamSlots && automatic && search && empty);
        modes->setCurrentRow(1); QCOMPARE(group->count(),2);
        QVERIFY(group->isHidden() && !upperButton && !lowerButton);
        auto preview=[&](int i){return window->findChild<QPushButton *>("formationPreview"+QString::number(i));};
        QVERIFY(preview(0) && preview(0)->isVisible() && preview(0)->isChecked());
        QVERIFY(preview(1) && preview(1)->isVisible());preview(1)->click();
        QVERIFY(preview(1) && preview(1)->isChecked() && preview(0) && !preview(0)->isChecked());
        search->setText("unmatched-character-test");
        QVERIFY(empty->isVisible());
        search->clear();
        QVERIFY(empty->isHidden());
        QCOMPARE(teamSlots->item(0)->data(Qt::UserRole).toString(),names[3]);
        QVERIFY(window->findChild<QPushButton*>("endgameInheritMode")->isChecked());
        window->findChild<QPushButton*>("endgameOffMode")->click();
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("WastesTask","Battle Start Mode").toString(),QString("off"),5000);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        automatic->click();
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("WastesTask","Battle Start Mode").toString(),QString("recognition"),5000);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        QCOMPARE(group->currentIndex(),1);
        QCOMPARE(teamSlots->item(0)->data(Qt::UserRole).toString(),names[3]);
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if(!artifacts.isEmpty()) QVERIFY(window->grab().save(artifacts+"/endgame-wastes.png"));
        modes->setCurrentRow(2); QCOMPARE(group->count(),2); group->setCurrentIndex(1);
        QVERIFY(group->isHidden());
        const auto atlas=window->findChild<QAbstractButton *>("endgameAtlas");
        QVERIFY(atlas && atlas->isVisible());
        auto matrixSelected=window->findChild<QPushButton*>("formationPreview1");
        QVERIFY(matrixSelected&&matrixSelected->isVisible()&&matrixSelected->isChecked());
        QCOMPARE(teamSlots->item(0)->data(Qt::UserRole).toString(),names[3]);
        QVERIFY(window->findChild<QPushButton*>("endgameInheritMode")->isChecked());
        window->findChild<QPushButton*>("endgameOffMode")->click();
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("MatrixTask","Battle Start Mode").toString(),QString("off"),5000);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        automatic->click();
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("MatrixTask","Battle Start Mode").toString(),QString("recognition"),5000);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window),5000);
        QCOMPARE(group->currentIndex(),1);
        QCOMPARE(teamSlots->item(0)->data(Qt::UserRole).toString(),names[3]);
    }
    void axisPageShowsRealEventsAndSeeks() {
        QTemporaryDir data;
        runtime::AxisRunRecorder recorder(data.path());
        recorder.beginRun("test",{"char_yinlin","char_verina","unknown"},10);
        recorder.recordEvent("switch",15,{{"from_name","char_yinlin"},{"to",2}});
        recorder.recordEvent("skill_input",17,{{"character","char_verina"},{"skill","resonance"},{"key","e"}});
        recorder.recordEvent("mouse_input",19,{{"character","char_verina"},{"button","left"}});
        const auto recordPath=recorder.finishRun(20,"test");
        QVERIFY(!recordPath.isEmpty() && QFile::exists(recordPath));
        auto config = Config::defaults();
        config.set("kmbox.host", "127.0.0.1");
        config.set("kmbox.port", 12345);
        config.set("kmbox.uuid", "12345678");
        config.set("kmbox.dry_run", true);
        config.set("kmbox.position_settle", 0.11);
        config.save(data.path() + "/dualpc.json");
        auto window = std::make_unique<Window>(root, data.path(), QString{});
        window->show();
        window->resize(1440, 900);
        navigate(*window, "axis");
        auto runs = window->findChild<QComboBox *>("axisRuns");
        auto seek = window->findChild<QSlider *>("axisSeek");
        auto raw = window->findChild<QPlainTextEdit *>("axisEventJson");
        auto play = window->findChild<QPushButton *>("axisPlay");
        auto info = window->findChild<QLabel *>("axisEventInfo");
        auto previous = window->findChild<QPushButton *>("axisPreviousEvent");
        auto next = window->findChild<QPushButton *>("axisNextEvent");
        auto timeline = window->findChild<QWidget *>("axisTimeline");
        auto replay = window->findChild<QWidget *>("axisReplay");
        auto events = window->findChild<QListWidget *>("axisEventList");
        auto reload = window->findChild<QPushButton *>("axisReload");
        QVERIFY(runs && seek && raw && play && info && previous && next && timeline && replay && events && reload);
        QCOMPARE(runs->count(), 1);
        QCOMPARE(replay->property("axisPortraitCount").toInt(),2);
        seek->setValue(6000);
        QVERIFY(raw->toPlainText().contains("switch"));
        QVERIFY(info->text().contains("角色：维里奈（队伍槽位）"));
        QCOMPARE(events->currentRow(),1);
        QCOMPARE(events->count(),5);
        auto zoom=window->findChild<QPushButton*>("axisZoomIn");
        auto reset=window->findChild<QPushButton*>("axisZoomReset");
        auto lanes=window->findChild<QToolButton*>("axisByMember");
        QVERIFY(zoom&&reset&&lanes);
        const bool before=lanes->isChecked();
        lanes->click();QCOMPARE(lanes->isChecked(),!before);lanes->click();
        zoom->click();QVERIFY(reset->text().contains("2×"));QCOMPARE(seek->value(),6000);
        reset->click();QVERIFY(reset->text().contains("1×"));QCOMPARE(events->currentRow(),1);
        reload->click();
        QCOMPARE(seek->value(),6000);
        events->setCurrentRow(0);
        QCOMPARE(seek->value(),0);
        QVERIFY(raw->toPlainText().contains("combat_start"));
        events->setCurrentRow(2);
        QCOMPARE(seek->value(),7000);
        QVERIFY(info->text().contains("技能按键"));
        QVERIFY(raw->toPlainText().contains("resonance"));
        events->setCurrentRow(1);
        previous->click();
        QVERIFY(raw->toPlainText().contains("combat_start"));
        next->click();
        QVERIFY(raw->toPlainText().contains("switch"));
        QCOMPARE(seek->value(), 5000);
        const QPoint switchPoint(90+(timeline->width()-108)/2,
                                 30+(timeline->height()-45)/8);
        QTest::mouseClick(timeline,Qt::LeftButton,Qt::NoModifier,switchPoint);
        QVERIFY(raw->toPlainText().contains("switch"));
        seek->setValue(6000);
        play->click();
        QTRY_VERIFY_WITH_TIMEOUT(seek->value() > 6000, 1500);
        play->click();
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) {
            QDir().mkpath(artifacts);
            QVERIFY(window->grab().save(artifacts + "/axis-event-replay.png"));
        }
    }
    void previewRecognitionDisplaysValuesAndExpiresOldReadings() {
        QTemporaryDir data;
        auto window = create(data);
        auto *toggle = window->findChild<QCheckBox *>("previewRecognitionToggle");
        auto *preview = window->findChild<Preview *>("embeddedPreview");
        QVERIFY(toggle && preview);
        QVERIFY(!toggle->isChecked());
        toggle->setChecked(true);
        QCOMPARE(WindowStartupTestAccess::recognitionInterval(*window), 500);
        auto *overlay = preview->findChild<QLabel *>("recognitionOverlay");
        QVERIFY(overlay);
        QVERIFY(overlay->text().contains("每日活跃度  未识别"));
        WindowStartupTestAccess::previewState(*window, true);
        WindowStartupTestAccess::recognitionSample(*window, {{"每日活跃度", "120"}, {"当前体力", "0"}});
        QVERIFY(overlay->text().contains("每日活跃度  120"));
        QVERIFY(overlay->text().contains("当前体力  0"));
        WindowStartupTestAccess::expireRecognition(*window, "每日活跃度");
        QVERIFY(overlay->text().contains("每日活跃度  未识别"));
        auto *openFloating = window->findChild<QPushButton *>("floatingPreviewToggle");
        QVERIFY(openFloating);
        openFloating->click();
        Preview *floating = nullptr;
        for (auto *candidate : QApplication::topLevelWidgets()) {
            if (auto *view = candidate->findChild<Preview *>("floatingPreview")) floating = view;
        }
        QVERIFY(floating);
        const auto *floatingOverlay = floating->findChild<QLabel *>("recognitionOverlay");
        QVERIFY(floatingOverlay);
        QCOMPARE(floatingOverlay->text(), overlay->text());
        toggle->setChecked(false);
        QVERIFY(overlay->isHidden());
        QVERIFY(floatingOverlay->isHidden());
        QVERIFY(!readJson(data.path() + "/native-preview.json")["recognition_overlay"].toBool(true));
    }
    void previewSamplesTheOriginalPixelAndIgnoresLetterbox() {
        QTemporaryDir data;
        auto window = create(data);
        auto preview = window->findChild<Preview *>("embeddedPreview");
        auto label = window->findChild<QLabel *>("previewRgbSample");
        QVERIFY(preview && label);
        auto source = std::make_shared<Frame>();
        source->format = PixelFormat::BGR24;
        source->width = 4;
        source->height = 2;
        source->stride = 12;
        source->bytes = QByteArray(24, '\0');
        source->bytes[18] = char(30);
        source->bytes[19] = char(20);
        source->bytes[20] = char(10);
        WindowStartupTestAccess::setPreviewFrame(*window, source);
        QImage scaled(2, 1, QImage::Format_RGB32);
        scaled.fill(Qt::magenta);
        preview->setFixedSize(200, 200);
        preview->setImage(scaled);
        const auto before = label->text();
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QCOMPARE(label->text(), before);
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, QPoint(110, 110));
        QVERIFY(label->text().contains("RGB24 (2, 1) · RGB 10, 20, 30"));
    }
    void failedTaskRecoveryHonorsDelayLimitAndPendingSpend() {
        QTemporaryDir data;
        auto settings = profile(data);
        settings.set("Task Recovery", "Failure Restart Limit", 2);
        settings.set("Task Recovery", "Failure Restart Delay", 3);
        auto window = create(data);
        QTRY_VERIFY(WindowStartupTestAccess::ready(*window));
        WindowStartupTestAccess::stageRecovery(*window);
        QVERIFY(!WindowStartupTestAccess::scheduleRecovery(*window, true));
        QVERIFY(WindowStartupTestAccess::scheduleRecovery(*window));
        QVERIFY(WindowStartupTestAccess::recoveryDelay(*window) > 2700);
        QVERIFY(WindowStartupTestAccess::recoveryDelay(*window) <= 3000);
        WindowStartupTestAccess::cancelRecovery(*window);
        QCOMPARE(WindowStartupTestAccess::recoveryDelay(*window), -1);
        WindowStartupTestAccess::stageRecovery(*window, 2);
        QVERIFY(!WindowStartupTestAccess::scheduleRecovery(*window));
    }
    void cloudStartRequiresTheManualBrowserButtonBeforeConnecting() {
        QTemporaryDir data;int connections=0;
        auto window=create(data,[&](Backend &,const Config &){++connections;});
        auto capture=window->findChild<QComboBox *>("captureSource");
        capture->setCurrentIndex(capture->findData("browser"));
        WindowStartupTestAccess::start(*window);
        auto dialog=window->findChild<QMessageBox *>("cloudBrowserRequired");
        QVERIFY(dialog && dialog->text().contains("打开云游戏浏览器"));
        QVERIFY(dialog->text().contains("进入游戏后再启动"));
        QCOMPARE(connections,0);QVERIFY(!WindowStartupTestAccess::pending(*window));
        QVERIFY(!window->findChild<QDialog *>("runtimeErrorDialog"));
        dialog->accept();
        auto open=window->findChild<QPushButton *>("openBrowserCloud");
        WindowStartupTestAccess::previewState(*window,false);QVERIFY(open->isEnabled());
        WindowStartupTestAccess::previewState(*window,true);QVERIFY(!open->isEnabled());
        WindowStartupTestAccess::previewState(*window,false);
    }
    void legacyWindowCaptureKeepsItsTargetAndFrameLimitInDxgi() {
        try {
        QTemporaryDir data;auto config=Config::defaults();
        config.set("kmbox.dry_run",true);config.set("kmbox.host","127.0.0.1");
        config.set("kmbox.port",12345);config.set("kmbox.uuid","12345678");
        config.set("capture.source","desktop");config.set("capture.local_backend","WIN32");
        config.set("capture.recognition_mode","remote");config.set("capture.local_fps",75);
        const QJsonObject target{{"kind","window"},{"title","saved remote"},{"exe","Moonlight.exe"}};
        config.set("capture.local_target",target);config.save(data.path()+"/dualpc.json");
        Window window(root,data.path(),QString{},[](Backend &,const Config &){});
        QCOMPARE(window.findChild<QComboBox *>("captureSource")->currentData().toString(),QString("DXGI_REMOTE"));
        QCOMPARE(window.findChild<QComboBox *>("dxgiCaptureFps")->currentText(),QString("75"));
        const auto selected=window.findChild<QComboBox *>("localCaptureTarget")->currentData().toMap();
        QCOMPARE(QJsonObject::fromVariantMap(selected),target);
        } catch(const std::exception &error) { QFAIL(error.what()); }
    }

    void cloudOffersOnlyTheDedicatedBrowserAndKeepsThePreviousInputSelection() {
        QTemporaryDir data;
        auto window = create(data);
        navigate(*window, "dualpc");
        const auto capture = window->findChild<QComboBox *>("captureSource");
        const auto protocol = window->findChild<QComboBox *>("boxProtocol");
        const auto browser = window->findChild<QComboBox *>("cloudBrowserChoice");
        QVERIFY(capture && protocol && browser);
        protocol->setCurrentIndex(protocol->findData("sendinput"));
        capture->setCurrentIndex(capture->findData("browser"));
        browser->setCurrentIndex(browser->findData("chrome"));
        QTRY_VERIFY(browser->isVisible());
        QVERIFY(protocol->isHidden());
        QVERIFY(!window->findChild<QComboBox *>("cloudWindowTarget"));
        QVERIFY(!window->findChild<QCheckBox *>("cloudBackground"));
        const auto openBrowser=window->findChild<QPushButton *>("openBrowserCloud");
        QVERIFY(openBrowser && openBrowser->isVisible());
        QCOMPARE(openBrowser->text(),QString("打开云游戏浏览器"));
        const auto path = data.filePath("native-device-settings.json");
        QTRY_VERIFY(QFile::exists(path));
        const Config draft{readJson(path)["config"].toObject()};
        QVERIFY(draft.browserCloud());
        QCOMPARE(draft.s("capture.cloud_browser"), QString("chrome"));
        QCOMPARE(draft.s("kmbox.protocol"), QString("sendinput"));
        capture->setCurrentIndex(capture->findData("DXGI_REMOTE"));
        QVERIFY(protocol->isVisible());
        QVERIFY(!browser->isVisible());
        QVERIFY(!openBrowser->isVisible());
        QCOMPARE(protocol->currentData().toString(), QString("sendinput"));
    }

    void bossDestinationIsSelectableAndPersistsSeparatelyFromBehavior_data() {
        QTest::addColumn<QString>("task");
        QTest::newRow("base") << QString("FarmEchoTask");
        QTest::newRow("advanced") << QString("FarmEchoTask2");
    }
    void bossDestinationIsSelectableAndPersistsSeparatelyFromBehavior() {
        QFETCH(QString, task);
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY(card(*window, task));
        navigate(*window, "tasks");
        auto taskCard = card(*window, task);
        taskCard->setExpanded(true);
        const auto choose = [&](const QString &key, const QString &value) {
            auto combo = taskCard->body()->findChild<QComboBox *>("field-" + key);
            QVERIFY(combo);
            const int index = combo->findData(value);
            QVERIFY(index >= 0);
            combo->setCurrentIndex(index);
            QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index)));
            QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        };
        QVERIFY(!taskCard->body()->findChild<QSpinBox *>("field-Which Weekly Boss to Teleport"));
        choose("Teleport to Boss", "Weekly Challenge");
        QTRY_VERIFY(taskCard->body()->findChild<QSpinBox *>("field-Which Weekly Boss to Teleport"));
        auto weekly = taskCard->body()->findChild<QSpinBox *>("field-Which Weekly Boss to Teleport");
        QCOMPARE(weekly->minimum(), 1);
        QVERIFY(weekly->maximum() > 100);
        weekly->setValue(7);
        QVERIFY(QMetaObject::invokeMethod(weekly, "editingFinished"));
        QTRY_COMPARE(profile(data).value(task, "Which Weekly Boss to Teleport").toInt(), 7);
        QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        choose("Teleport to Boss", "Boss Challenge");
        QTRY_VERIFY(taskCard->body()->findChild<QSpinBox *>("field-Which Boss Challenge to Teleport"));
        auto boss = taskCard->body()->findChild<QSpinBox *>("field-Which Boss Challenge to Teleport");
        QVERIFY(boss->maximum() > 100);
        boss->setValue(12);
        QVERIFY(QMetaObject::invokeMethod(boss, "editingFinished"));
        QTRY_COMPARE(profile(data).value(task, "Which Boss Challenge to Teleport").toInt(), 12);
        QTRY_VERIFY(WindowStartupTestAccess::fieldsSaved(*window));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(profile(data).value(task, "Which Weekly Boss to Teleport").toInt(), 7);
        QCOMPARE(profile(data).value(task, "Boss").toString(), QString("Other"));
        choose("Farm Mode", "Cycle All Dungeons");
        QTRY_VERIFY(taskCard->body()->findChild<QSpinBox *>("field-Rounds per Dungeon"));
        QCOMPARE(profile(data).value(task, "Which Boss Challenge to Teleport").toInt(), 12);
        choose("Farm Mode", "Single Boss");
        QTRY_VERIFY(taskCard->body()->findChild<QSpinBox *>("field-Which Boss Challenge to Teleport"));
        QTRY_COMPARE(taskCard->body()->findChild<QSpinBox *>("field-Which Boss Challenge to Teleport")->value(), 12);
        if (const auto output = qEnvironmentVariable("OKWW_UI_ARTIFACTS"); !output.isEmpty()) {
            QDir().mkpath(output);
            QTest::qWait(100);
            taskCard->adjustSize();
            taskCard->grab().save(output + "/boss-selection-" + task + ".png");
        }
    }
    void badTeamIsReportedWithoutBlockingStartupAndEngineWaitCanBeRetried() {
        QTemporaryDir data;
        const auto bad = data.path() + "/configs-dualpc/custom_teams/broken/team.json";
        writeJson(bad, {{"team", "Chisa, Suisui, Unknown"}});
        int connections = 0;
        Backend *backend = nullptr;
        auto window = create(data, [&](Backend &value, const Config &config) {
            ++connections; backend = &value; value.start(config, true);
        });
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window), 15000);
        auto warning = window->findChild<QLabel *>("teamConfigWarnings");
        QVERIFY(warning); QVERIFY(!warning->isHidden()); QVERIFY(warning->toolTip().contains(bad));
        WindowStartupTestAccess::holdEngine(*window);
        QSignalSpy failed(window.get(), &Window::startupFailed);
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        QPushButton *start = nullptr;
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool()) start = button;
        QVERIFY(start); start->click();
        QTRY_VERIFY(WindowStartupTestAccess::waitingForEngine(*window));
        WindowStartupTestAccess::timeout(*window);
        QCOMPARE(failed.count(), 1);
        QVERIFY(failed[0][0].toString().contains("任务引擎"));
        QVERIFY(!failed[0][0].toString().contains("设备连接准备超时"));
        QVERIFY(backend && backend->snapshot()["capture_connected"].toBool());
        QVERIFY(backend->snapshot()["box"].toObject()["connected"].toBool());
        QCOMPARE(accepted.count(), 0);
        WindowStartupTestAccess::restore(*window);
        auto retry = window->findChild<QPushButton *>("retryFailedTask");
        QVERIFY(retry); retry->click();
        QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 15000);
        QCOMPARE(connections, 1);
        start->click();
        QTRY_VERIFY(!start->property("deviceBusy").toBool());
    }
    void accountProfilesUseGraphicalDailyFieldsWithoutChangingGlobalValues() {
        QTemporaryDir data;
        auto settings=profile(data);
        settings.set("DailyTask","Daily Stamina Cube Limit",4);
        settings.set("MultiAccountDailyTask","Account Profiles",QJsonArray{QJsonObject{
            {"account","user***@example.com"},{"values",QJsonObject{{"Daily Stamina Cube Limit",2}}}}});
        auto window=create(data);
        QTRY_VERIFY(card(*window,"MultiAccountDailyTask"));
        auto taskCard=card(*window,"MultiAccountDailyTask");taskCard->setExpanded(true);
        QPushButton *edit=nullptr;
        for(auto button:taskCard->body()->findChildren<QPushButton *>())
            if(button->text().startsWith("配置账号"))edit=button;
        QVERIFY(edit);edit->click();
        QDialog *dialog=nullptr;
        for(auto candidate:window->findChildren<QDialog *>())
            if(candidate->windowTitle().contains("独立配置"))dialog=candidate;
        QVERIFY(dialog);
        auto retry=dialog->findChild<QSpinBox *>("field-Daily Stamina Cube Limit");
        QVERIFY(retry);QCOMPARE(retry->value(),2);retry->setValue(3);
        QVERIFY(QMetaObject::invokeMethod(retry,"editingFinished"));
        QTRY_COMPARE(profile(data).value("MultiAccountDailyTask","Account Profiles").toArray()[0].toObject()["values"].toObject()["Daily Stamina Cube Limit"].toInt(),3);
        QCOMPARE(profile(data).value("DailyTask","Daily Stamina Cube Limit").toInt(),4);
        if(const auto output=qEnvironmentVariable("OKWW_UI_ARTIFACTS");!output.isEmpty()) {
            QDir().mkpath(output);dialog->grab().save(output+"/account-profiles.png");
        }
        dialog->close();
    }
    void fullWorkflowShowsCountsEstimatesFailuresAndKeepsTheFinishedPlan() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY(card(*window, "DailyTask2"));
        navigate(*window, "tasks");
        const auto post = [&](QJsonObject event) { QVERIFY(QMetaObject::invokeMethod(window.get(), "handleEngineMessage", Q_ARG(QJsonObject,event))); };
        post({{"event","status"},{"data",QJsonObject{{"paused",false},{"current","DailyTask2"}}}});
        QJsonArray flow{
            QJsonObject{{"id","daily"},{"name","每日目标"},{"state","completed"},{"estimate_seconds",100},{"elapsed_seconds",80}},
            QJsonObject{{"id","nest"},{"name","残像聚落"},{"state","skipped"}},
            QJsonObject{{"id","weekly"},{"name","周常乐园"},{"state","failed"},{"estimate_seconds",1200},{"elapsed_seconds",160}},
            QJsonObject{{"id","mail"},{"name","邮件"},{"state","pending"},{"estimate_seconds",15}}};
        post({{"event","task_progress"},{"data",QJsonObject{{"task","DailyTask2"},{"flow",flow},
            {"stage","周常乐园"},{"flow_observed_at",double(QDateTime::currentMSecsSinceEpoch())}}}});
        const auto panels = window->findChildren<QWidget *>("executionProgressPanel");
        for (auto panel : panels) {
            auto list = panel->findChild<QTreeWidget *>("executionFlow");
            QCOMPARE(list->topLevelItemCount(),4);
            QCOMPARE(list->topLevelItem(2)->text(1),QString("未完成"));
            QVERIFY(list->topLevelItem(2)->text(2).contains("20 分钟"));
            QVERIFY(panel->findChild<QLabel *>("executionCount")->text().contains("已完成 1 · 剩余 2 / 共 4 项 · 50%"));
            QCOMPARE(panel->findChild<QProgressBar *>("executionProgress")->value(),500);
        }
        for (int i : {2,3}) { auto step=flow[i].toObject(); step["state"]="completed"; flow[i]=step; }
        post({{"event","task_progress"},{"data",QJsonObject{{"task","DailyTask2"},{"flow",flow}}}});
        post({{"event","task_done"},{"task","DailyTask2"}});
        for (auto panel : panels) {
            QCOMPARE(panel->findChild<QTreeWidget *>("executionFlow")->topLevelItemCount(),4);
            QCOMPARE(panel->findChild<QProgressBar *>("executionProgress")->value(),1000);
        }
        QTest::qWait(120);
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window->grab().save(artifacts+"/full-workflow.png");
    }
    void rejectedConfigurationCommandKeepsTheInputSessionArmed() {
        QTemporaryDir data;
        Backend *backend = nullptr;
        auto window = create(data, [&](Backend &value, const Config &config) {
            backend = &value;
            value.start(config, true);
        });
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        window->findChild<QPushButton *>("previewConnection")->click();
        QTRY_VERIFY(backend && backend->snapshot()["running"].toBool());
        backend->arm(true);
        backend->nativeCommand({{"op", "key"}, {"code", 26}, {"down", true}});
        const QJsonObject rejection{{"id", 98765}, {"ok", false}, {"error", "请先暂停任务，再修改队伍。"}};
        QVERIFY(QMetaObject::invokeMethod(window.get(), "handleEngineMessage", Q_ARG(QJsonObject, rejection)));
        QVERIFY(backend->snapshot()["armed"].toBool());
        QVERIFY(backend->snapshot()["box"].toObject()["keys"].toArray().contains(26));
        QVERIFY(!window->findChild<QDialog *>("runtimeErrorDialog"));
        backend->arm(false);
    }
    void executionProgressIsSharedByTaskAndScriptPagesWithoutMovingCards() {
        QTemporaryDir data;
        auto window=create(data);
        QTRY_VERIFY(card(*window,"DailyTask2"));
        navigate(*window,"tasks");
        QTest::qWait(100);
        const auto position=card(*window,"DailyTask2")->mapTo(window.get(),QPoint{});
        const auto post=[&](QJsonObject event) { QVERIFY(QMetaObject::invokeMethod(window.get(),"handleEngineMessage",Q_ARG(QJsonObject,event))); };
        post({{"event","status"},{"data",QJsonObject{{"paused",false},{"current","DailyTask2"}}}});
        post({{"event","task_progress"},{"data",QJsonObject{{"task","DailyTask2"},{"stage","领取每日奖励"},
              {"current",80},{"total",100},{"unit","活跃度"},{"detail","完成每日目标后继续附加任务"}}}});
        QTest::qWait(100);
        const auto panels=window->findChildren<QWidget *>("executionProgressPanel");
        QCOMPARE(panels.size(),3);
        for (auto panel:panels) {
            QCOMPARE(panel->findChild<QProgressBar *>("executionProgress")->value(),800);
            QVERIFY(panel->findChild<QLabel *>("executionStage")->toolTip().contains("领取每日奖励"));
        }
        QCOMPARE(card(*window,"DailyTask2")->mapTo(window.get(),QPoint{}),position);
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window->grab().save(artifacts+"/daily-progress.png");
        post({{"event","task_done"},{"task","DailyTask2"}});
        post({{"event","status"},{"data",QJsonObject{{"paused",false},{"current",""}}}});
        post({{"event","task_progress"},{"data",QJsonObject{{"task","DailyTask2"},{"stage","过期步骤"}}}});
        for (auto panel:panels) {
            QCOMPARE(panel->findChild<QProgressBar *>("executionProgress")->value(),1000);
            QVERIFY(panel->findChild<QLabel *>("executionStage")->toolTip().contains("已完成"));
        }
        post({{"event","status"},{"data",QJsonObject{{"paused",true},{"current",""}}}});
        post({{"event","task_progress"},{"data",QJsonObject{{"task","AutoCombatTask"},{"stage","暂停后过期"}}}});
        QVERIFY(!panels.first()->findChild<QLabel *>("executionStage")->toolTip().contains("暂停后"));
    }
    void appUpdatesShowOnlyNewerReleasesAndSaveCheckPreferences() {
        QTemporaryDir data;
        auto window=create(data);
        QTRY_VERIFY(card(*window,"AutoCombatTask"));
        navigate(*window,"about");
        auto github=window->findChild<QPushButton *>("projectGithub");
        QVERIFY(github);
        QCOMPARE(github->property("linkUrl").toString(),product::github);
        auto automatic=window->findChild<QCheckBox *>("autoCheckAppUpdates");
        auto preview=window->findChild<QCheckBox *>("includePreviewUpdates");
        QVERIFY(automatic && automatic->isChecked() && preview && preview->isChecked());
        automatic->click(); preview->click();
        const auto preferences=readJson(data.path()+"/native-ui.json");
        QVERIFY(!preferences["check_app_updates"].toBool(true));
        QVERIFY(!preferences["preview_app_updates"].toBool(true));
        auto client=window->findChild<update::Client *>();
        QVERIFY(client);
        update::Release release;
        release.tag="v0.3.0"; release.page=QUrl(product::github+"/releases/tag/v0.3.0");
        release.body="- 修复队伍切换\n<script>untrusted markup</script>\n下载完整包";
        emit client->checked({release});
        auto check=window->findChild<QPushButton *>("checkAppUpdates");
        QCOMPARE(check->text(),"查看新版本"); check->click();
        auto dialog=window->findChild<QDialog *>("appUpdateDialog");
        QVERIFY(dialog && dialog->isVisible());
        auto notes=dialog->findChild<QTextBrowser *>("appReleaseNotes");
        QVERIFY(notes->toPlainText().contains("修复队伍切换"));
        QVERIFY(notes->toPlainText().contains("<script>untrusted markup</script>"));
        QVERIFY(!dialog->findChild<QPushButton *>("installAppUpdate")->isEnabled());
        const auto artifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) { window->grab().save(artifacts+"/about-updates.png"); dialog->grab().save(artifacts+"/update-release-notes.png"); }
        dialog->reject();
    }
    void runtimeErrorsRestoreHiddenWindowAndKeepTasksPausedAfterAcknowledgement() {
        QTemporaryDir data;
        Backend *backend = nullptr;
        int connections = 0;
        auto window = create(data, [&](Backend &value, const Config &config) {
            backend = &value;
            ++connections;
            value.start(config, true);
        });
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        window->findChild<QPushButton *>("previewConnection")->click();
        QTRY_VERIFY(backend && backend->snapshot()["running"].toBool());
        backend->arm(true);
        window->hide();
        const QJsonObject event{{"event", "error"}, {"error", "工坊连招诊断测试"},
                                {"traceback", "offline traceback marker"}};
        QVERIFY(QMetaObject::invokeMethod(window.get(), "handleEngineMessage", Q_ARG(QJsonObject, event)));
        QTRY_VERIFY(window->isVisible());
        auto dialog = window->findChild<QDialog *>("runtimeErrorDialog");
        QVERIFY(dialog && dialog->isVisible());
        auto details = dialog->findChild<QPlainTextEdit *>("runtimeErrorDetails");
        QVERIFY(details && details->isHidden());
        auto open = dialog->findChild<QPushButton *>("openDiagnostic");
        QVERIFY(open && open->isVisible());
        QCOMPARE(open->text(), QString("打开诊断包位置"));
        auto guidance = dialog->findChild<QLabel *>("runtimeErrorGuidance");
        QVERIFY(guidance && guidance->text().contains(product::supportEmail));
        QVERIFY(guidance->text().contains(".zip"));
        dialog->findChild<QPushButton *>("showRuntimeErrorDetails")->click();
        QVERIFY(details->isVisible());
        QVERIFY(details->toPlainText().contains("offline traceback marker"));
        QVERIFY(window->findChild<QLabel *>("applicationStatus")->text().contains("异常已暂停"));
        QVERIFY(!backend->snapshot()["armed"].toBool());
        QVERIFY(backend->snapshot()["capture_connected"].toBool());
        QVERIFY(QMetaObject::invokeMethod(window.get(), "handleEngineMessage", Q_ARG(QJsonObject, event)));
        QCOMPARE(window->findChildren<QDialog *>("runtimeErrorDialog").size(), 1);
        const auto folders = QDir(data.path()+"/logs/diagnostics").entryList(QDir::Dirs|QDir::NoDotAndDotDot);
        QVERIFY(!folders.isEmpty());
        const auto report = readJson(data.path()+"/logs/diagnostics/"+folders.first()+"/report.json");
        QVERIFY(report["devices"].toObject()["capture_connected"].toBool());
        QVERIFY(!report.contains("config"));
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Close)->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!window->findChild<QDialog *>("runtimeErrorDialog"));
        QVERIFY(!backend->snapshot()["armed"].toBool());
        navigate(*window, "dualpc");
        auto retry = window->findChild<QPushButton *>("retryExecution");
        QTRY_VERIFY(retry && retry->isVisible());
        QTRY_VERIFY(retry->isEnabled());
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool()) QCOMPARE(button->text(), QString("终止线程"));
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        retry->click();
        QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(backend->snapshot()["armed"].toBool(), 15000);
        QCOMPARE(connections, 1);
        QVERIFY(!retry->isVisible());
    }
    void legacyPracticeFlagsCannotSuppressInputAfterTheSwitchIsRemoved() {
        QTemporaryDir data;
        auto old = Config::defaults();
        QVERIFY(!old.b("kmbox.dry_run"));
        old.set("kmbox.host", "127.0.0.1");
        old.set("kmbox.port", 12345);
        old.set("kmbox.uuid", "12345678");
        old.set("kmbox.protocol", "makcu_serial");
        old.set("kmbox.serial_port", "COM4");
        old.set("kmbox.baudrate", 115200);
        old.set("kmbox.dry_run", true);
        writeJson(data.path()+"/dualpc.json", old.json);
        writeJson(data.path()+"/native-device-settings.json", {{"config", old.json}, {"manual_capture", true}});
        int connections = 0;
        Config applied;
        Backend *connected = nullptr;
        auto window = std::make_unique<Window>(root, data.path(), QString{},
            [&](Backend &backend, const Config &config) {
                applied = config;
                backend.start(config, true);
                connected = &backend;
                ++connections;
            });
        window->show();
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        QVERIFY(!window->findChild<QCheckBox *>("kmbox.dry_run"));
        auto hint = window->findChild<QLabel *>("boxMoveHint");
        QVERIFY(hint && hint->text().contains("40 px") && !hint->text().contains("演练"));
        QCOMPARE(connections, 0);
        window->findChild<QPushButton *>("previewConnection")->click();
        QTRY_COMPARE(connections, 1);
        QTRY_VERIFY(window->findChild<QPushButton *>("previewConnection")->isEnabled());
        QVERIFY(!applied.b("kmbox.dry_run"));
        QCOMPARE(applied.s("kmbox.protocol"), QString("kmbox_net"));
        QCOMPARE(applied.s("kmbox.uuid"), QString("12345678"));
        QVERIFY(applied.get("kmbox.serial_port").isUndefined());
        QVERIFY(applied.get("kmbox.baudrate").isUndefined());
        QVERIFY(!Config::load(data.path()+"/dualpc.json").b("kmbox.dry_run"));
        QVERIFY(connected->snapshot()["dry_run"].toBool()); // Explicit offline connector remains inert.
        navigate(*window, "dualpc");
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window->grab().save(artifacts+"/dualpc-devices.png");
        window->findChild<QPushButton *>("stopThread")->click();
        QTRY_VERIFY(!connected->snapshot()["running"].toBool());
    }
    void boxMoveTestKeepsTheRunningConnectionAndShowsOfflineFeedback() {
        QTemporaryDir data;
        Backend *connected = nullptr;
        int connections = 0;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            backend.start(config, true);
            connected = &backend;
            ++connections;
        });
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        auto test = window->findChild<QPushButton *>("boxTest");
        QVERIFY(test && !test->isEnabled());
        window->findChild<QPushButton *>("previewConnection")->click();
        QTRY_VERIFY(test->isEnabled());
        QVERIFY(connected);
        connected->arm(true);
        connected->nativeCommand({{"op", "key"}, {"code", 4}, {"down", true}});
        connected->nativeCommand({{"op", "button"}, {"name", "left"}, {"down", true}});
        const auto before = connected->snapshot()["box"].toObject();
        test->click();
        QVERIFY(!test->isEnabled());
        auto feedback = window->findChild<QLabel *>("boxTestStatus");
        QVERIFY(feedback);
        QTRY_VERIFY(feedback->text().contains("离线测试完成"));
        QVERIFY(feedback->text().contains("不向实物发送"));
        QTRY_VERIFY(test->isEnabled());
        const auto after = connected->snapshot();
        QVERIFY(after["running"].toBool());
        QVERIFY(after["armed"].toBool());
        QCOMPARE(after["box"].toObject()["keys"], before["keys"]);
        QCOMPARE(after["box"].toObject()["buttons"], before["buttons"]);
        QCOMPARE(connections, 1);
        window->findChild<QPushButton *>("stopThread")->click();
        QTRY_VERIFY(!connected->snapshot()["running"].toBool());
        QTRY_VERIFY(!test->isEnabled());
    }
    void previewFitsPhysicalPixelsAndSharesTheLargestVisibleFrame() {
        QTemporaryDir data;
        Backend *connected = nullptr;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            backend.start(config, true);
            connected = &backend;
        });
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        navigate(*window, "dualpc");
        auto embedded = dynamic_cast<Preview *>(window->findChild<QWidget *>("embeddedPreview"));
        QVERIFY(embedded);
        window->findChild<QPushButton *>("previewConnection")->click();
        QTRY_VERIFY(connected && connected->snapshot()["running"].toBool());
        QTRY_VERIFY(window->findChild<QPushButton *>("previewConnection")->isEnabled());
        auto toggle = window->findChild<QPushButton *>("previewToggle");
        toggle->click();
        QVERIFY(toggle->isChecked());
        QVERIFY(embedded->isVisible());
        const QSize source(1280, 720); // The mock backend's published frame.
        const auto expected = [&](QSize requested) {
            return source.width() > requested.width() || source.height() > requested.height()
                ? source.scaled(requested, Qt::KeepAspectRatio) : source;
        };
        QTRY_COMPARE(embedded->imageSize(), expected(embedded->pixelSize()));
        QCOMPARE(embedded->pixelSize(), QSize(int(std::ceil(embedded->width() * embedded->devicePixelRatioF())),
                                              int(std::ceil(embedded->height() * embedded->devicePixelRatioF()))));
        window->findChild<QPushButton *>("floatingPreviewToggle")->click();
        // The floating window is independent of the main window's QObject tree.
        Preview *floating = nullptr;
        for (auto top : QApplication::topLevelWidgets())
            if (auto view = dynamic_cast<Preview *>(top->findChild<QWidget *>("floatingPreview")))
                floating = view;
        QVERIFY(floating);
        toggle->click();
        floating->window()->resize(2000, 1200);
        QTRY_COMPARE(floating->imageSize(), source);
        floating->window()->resize(600, 360);
        QTRY_COMPARE(floating->imageSize(), expected(floating->pixelSize()));
        toggle->click();
        QTRY_COMPARE(floating->imageSize(), expected(floating->pixelSize().expandedTo(embedded->pixelSize())));
        QCOMPARE(floating->imageSize(), embedded->imageSize());
        floating->window()->close();
        QTRY_COMPARE(embedded->imageSize(), expected(embedded->pixelSize()));
        window->findChild<QPushButton *>("stopThread")->click();
        QTRY_VERIFY(!connected->snapshot()["running"].toBool());
    }
    void previewControlsSaveOriginalFramesAndKeepTopmostInSync() {
        QTemporaryDir data;
        Backend *connected = nullptr;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            backend.start(config, true);
            connected = &backend;
        });
        auto *embeddedShot = window->findChild<QPushButton *>("pagePreviewScreenshot");
        auto *deviceShot = window->findChild<QPushButton *>("devicePreviewScreenshot");
        auto *openFloating = window->findChild<QPushButton *>("floatingPreviewToggle");
        auto *embeddedTop = window->findChild<QCheckBox *>("previewTopmost");
        QVERIFY(embeddedShot && deviceShot && openFloating && embeddedTop);
        QDir screenshots(data.path() + "/screenshots/manual");
        embeddedShot->click();
        QCOMPARE(screenshots.entryList({"*.png"}, QDir::Files).size(), 0);

        navigate(*window, "dualpc");
        window->findChild<QPushButton *>("previewConnection")->click();
        QTRY_VERIFY(connected && connected->latestFrame());
        QTRY_VERIFY(window->findChild<QPushButton *>("previewConnection")->isEnabled());
        openFloating->click();
        QWidget *floating = nullptr;
        for (auto *widget : QApplication::topLevelWidgets())
            if (widget->findChild<QPushButton *>("floatingPreviewScreenshot")) floating = widget;
        QVERIFY(floating && floating->isVisible());
        auto *floatingShot = floating->findChild<QPushButton *>("floatingPreviewScreenshot");
        auto *floatingTop = floating->findChild<QCheckBox *>("floatingPreviewTopmost");
        QVERIFY(floatingShot && floatingTop);

        floatingTop->setChecked(true);
        QVERIFY(embeddedTop->isChecked());
        QVERIFY(floating->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        QVERIFY(floating->isVisible());
        QVERIFY(readJson(data.path() + "/native-preview.json")["topmost"].toBool());

        for (auto *button : {embeddedShot, deviceShot, floatingShot}) button->click();
        screenshots.refresh();
        const auto files = screenshots.entryList({"*.png"}, QDir::Files);
        QCOMPARE(files.size(), 3);
        for (const auto &file : files)
            QCOMPARE(QImage(screenshots.filePath(file)).size(), QSize(1280, 720));
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) {
            const auto picture = floating->findChild<Preview *>("floatingPreview");
            QVERIFY(picture);
            QTRY_VERIFY(!picture->imageSize().isEmpty());
            QVERIFY(floating->grab().save(artifacts + "/floating-preview-controls.png"));
            navigate(*window, "deviceHub");
            QApplication::processEvents();
            QVERIFY(window->grab().save(artifacts + "/device-preview-controls.png"));
        }

        floating->close();
        embeddedTop->setChecked(false);
        QVERIFY(!floatingTop->isChecked());
        QVERIFY(!floating->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        QVERIFY(!floating->isVisible());
        QVERIFY(!readJson(data.path() + "/native-preview.json")["topmost"].toBool(true));
        openFloating->click();
        QVERIFY(floating->isVisible());
    }
    void previewEnlargementIsSmoothAndKeepsTheCompleteAspectRatio() {
        Preview view;
        view.resize(400, 300);
        QImage source(8, 4, QImage::Format_RGB32);
        for (int y = 0; y < source.height(); ++y)
            for (int x = 0; x < source.width(); ++x)
                source.setPixelColor(x, y, x % 2 ? Qt::white : Qt::black);
        view.setImage(source);
        view.show();
        QTest::qWait(50);
        const auto shown = view.grab().toImage();
        QCOMPARE(shown.pixelColor(shown.width()/2, 5), QColor("#111827"));
        QCOMPARE(shown.pixelColor(shown.width()/2, shown.height()-6), QColor("#111827"));
        int interpolated = 0;
        for (int x = 0; x < shown.width(); ++x) {
            const auto gray = shown.pixelColor(x, shown.height()/2).red();
            interpolated += gray > 10 && gray < 245;
        }
        QVERIFY(interpolated > shown.width()/2);
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) shown.save(artifacts+"/preview-letterbox.png");
        QImage thinLines(view.pixelSize().width()*3, view.pixelSize().width()*3/2, QImage::Format_RGB32);
        thinLines.fill(Qt::black);
        {
            QPainter painter(&thinLines);
            painter.setPen(Qt::white);
            for (int x = 1; x < thinLines.width(); x += 3)
                painter.drawLine(x, 0, x, thinLines.height()-1);
        }
        view.setImage(thinLines);
        const auto reduced = view.grab().toImage();
        for (int x = 0; x < reduced.width(); ++x) {
            const auto gray = reduced.pixelColor(x, reduced.height()/2).red();
            QVERIFY(gray >= 80 && gray <= 90);
        }
        if (!artifacts.isEmpty()) reduced.save(artifacts+"/preview-thin-lines.png");
    }
    void deviceParametersAutoSaveDraftsAndRestoreEveryEditorWithoutConnecting() {
        QTemporaryDir data;
        int connections = 0;
        auto window = create(data, [&](Backend &, const Config &) { ++connections; });
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        const auto applied = readJson(data.path()+"/dualpc.json");
        QVERIFY(!window->findChild<QPushButton *>("saveDevices"));
        window->findChild<QCheckBox *>("manualCapture")->setChecked(true);
        const QJsonObject values{{"capture.device_name", "Saved Capture"}, {"capture.device_index", 3},
            {"capture.width", 2560}, {"capture.height", 1440}, {"capture.fps", 165.},
            {"capture.stale_after", .35}, {"kmbox.host", "192.168."}, {"kmbox.port", 12345}, {"kmbox.uuid", "12"},
            {"kmbox.desktop_width", 2560}, {"kmbox.desktop_height", 1440},
            {"kmbox.home_counts", 16000}, {"kmbox.move_chunk", 256}, {"kmbox.home_wait", .08},
            {"kmbox.move_interval", .003}, {"kmbox.timeout", .45},
            {"kmbox.counts_per_pixel_x", 1.25}, {"kmbox.counts_per_pixel_y", 1.5}};
        for (auto it = values.begin(); it != values.end(); ++it) {
            auto widget = window->findChild<QWidget *>(it.key());
            QVERIFY2(widget, qPrintable(it.key()));
            if (auto input = qobject_cast<QLineEdit *>(widget)) input->setText(it.value().toString());
            else if (auto input = qobject_cast<QSpinBox *>(widget)) input->setValue(it.value().toInt());
            else if (auto input = qobject_cast<QDoubleSpinBox *>(widget)) input->setValue(it.value().toDouble());
        }
        QVERIFY(!window->findChild<QCheckBox *>("kmbox.dry_run"));
        auto protocol = window->findChild<QComboBox *>("boxProtocol");
        protocol->setCurrentIndex(protocol->findData("kmbox_net"));
        auto inference = window->findChild<QComboBox *>("inferenceResolution");
        inference->setCurrentIndex(inference->findData(QSize(1280, 720)));
        window->findChild<QCheckBox *>("captureCrop")->setChecked(true);
        const std::array<int, 4> crop{50, 20, 1280, 720};
        for (int n = 0; n < 4; ++n)
            window->findChild<QSpinBox *>(QString("captureCrop-%1").arg(n))->setValue(crop[n]);
        QPointer<QLineEdit> host = window->findChild<QLineEdit *>("kmbox.host");
        host->setFocus();
        const auto draft = [&] {
            return QFile::exists(data.path()+"/native-device-settings.json")
                ? readJson(data.path()+"/native-device-settings.json") : QJsonObject{};
        };
        QTRY_VERIFY(draft()["manual_capture"].toBool());
        const Config saved{draft()["config"].toObject()};
        QCOMPARE(saved.s("capture.recognition_mode"),QString("local"));
        QCOMPARE(saved.s("capture.fourcc"), QString("NV12"));
        for (auto it = values.begin(); it != values.end(); ++it) QCOMPARE(saved.get(it.key()), it.value());
        QCOMPARE(saved.get("capture.crop").toArray(), QJsonArray({50, 20, 1280, 720}));
        QCOMPARE(saved.n("capture.output_width"), 1280);
        QVERIFY(saved.get("kmbox.serial_port").isUndefined());
        QVERIFY(!saved.b("kmbox.dry_run"));
        QVERIFY(host && host->hasFocus());
        QVERIFY(window->findChild<QLabel *>("deviceSaveStatus")->text().contains("草稿已自动保存"));
        QCOMPARE(readJson(data.path()+"/dualpc.json"), applied);
        QCOMPARE(connections, 0);
        // Exit flushes an edit made before the debounce timer fires.
        window->findChild<QSpinBox *>("kmbox.port")->setValue(12500);
        QSignalSpy exited(window.get(), &Window::exitAccepted);
        window->findChild<QAction *>("trayExit")->trigger();
        QTRY_COMPARE(exited.count(), 1);
        QCOMPARE(draft()["config"].toObject()["kmbox"].toObject()["port"].toInt(), 12500);
        window.reset();
        auto restored = std::make_unique<Window>(root, data.path(), QString{},
            [&](Backend &, const Config &) { ++connections; });
        restored->show();
        QTRY_VERIFY(card(*restored, "AutoCombatTask"));
        QVERIFY(restored->findChild<QCheckBox *>("manualCapture")->isChecked());
        QVERIFY(!restored->findChild<QComboBox *>("desktopRecognitionMode"));
        QVERIFY(restored->findChild<QCheckBox *>("captureCrop")->isChecked());
        for (auto it = values.begin(); it != values.end(); ++it) {
            auto widget = restored->findChild<QWidget *>(it.key());
            QJsonValue actual;
            if (auto input = qobject_cast<QLineEdit *>(widget)) actual = input->text();
            else if (auto input = qobject_cast<QSpinBox *>(widget)) actual = input->value();
            else if (auto input = qobject_cast<QDoubleSpinBox *>(widget)) actual = input->value();
            QCOMPARE(actual, it.key() == "kmbox.port" ? QJsonValue(12500) : it.value());
        }
        QCOMPARE(restored->findChild<QComboBox *>("inferenceResolution")->currentData().toSize(), QSize(1280, 720));
        QVERIFY(!restored->findChild<QComboBox *>("boxSerialPort"));
        QSignalSpy failed(restored.get(), &Window::startupFailed);
        for (auto button : restored->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool()) button->click();
        QCOMPARE(failed.count(), 1);
        QCOMPARE(connections, 0);
        QCOMPARE(readJson(data.path()+"/dualpc.json"), applied);
        // Turning optional modes off must retain the user's values for next time.
        restored->findChild<QCheckBox *>("manualCapture")->setChecked(false);
        restored->findChild<QCheckBox *>("captureCrop")->setChecked(false);
        QSignalSpy closed(restored.get(), &Window::exitAccepted);
        restored->findChild<QAction *>("trayExit")->trigger();
        QTRY_COMPARE(closed.count(), 1);
        restored.reset();
        auto inactive = std::make_unique<Window>(root, data.path(), QString{},
            [&](Backend &, const Config &) { ++connections; });
        QVERIFY(!inactive->findChild<QCheckBox *>("manualCapture")->isChecked());
        QVERIFY(!inactive->findChild<QCheckBox *>("captureCrop")->isChecked());
        QCOMPARE(inactive->findChild<QSpinBox *>("capture.width")->value(), 2560);
        QCOMPARE(inactive->findChild<QSpinBox *>("capture.height")->value(), 1440);
        QCOMPARE(inactive->findChild<QDoubleSpinBox *>("capture.fps")->value(), 165.);
        for (int n = 0; n < 4; ++n)
            QCOMPARE(inactive->findChild<QSpinBox *>(QString("captureCrop-%1").arg(n))->value(), crop[n]);
        QCOMPARE(connections, 0);
    }
    void deviceAutoSaveKeepsTheRunningConnectionUntilExplicitApply() {
        QTemporaryDir data;
        Backend *connected = nullptr;
        int connections = 0;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            backend.start(config, true);
            connected = &backend;
            ++connections;
        });
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        const auto original = Config::load(data.path()+"/dualpc.json");
        auto apply = window->findChild<QPushButton *>("previewConnection");
        apply->click();
        QTRY_COMPARE(connections, 1);
        QTRY_VERIFY(apply->isEnabled());
        QVERIFY(connected->configurationMatches(original));
        window->findChild<QDoubleSpinBox *>("kmbox.timeout")->setValue(.8);
        QTRY_VERIFY(QFile::exists(data.path()+"/native-device-settings.json") &&
            readJson(data.path()+"/native-device-settings.json")["config"].toObject()["kmbox"].toObject()["timeout"].toDouble() == .8);
        QCOMPARE(connections, 1);
        QCOMPARE(Config::load(data.path()+"/dualpc.json").d("kmbox.timeout"), original.d("kmbox.timeout"));
        QVERIFY(connected->configurationMatches(original));
        apply->click();
        QTRY_COMPARE(connections, 2);
        QTRY_VERIFY(apply->isEnabled());
        const auto updated = Config::load(data.path()+"/dualpc.json");
        QCOMPARE(updated.d("kmbox.timeout"), .8);
        QVERIFY(connected->configurationMatches(updated));
        window->findChild<QPushButton *>("stopThread")->click();
        QTRY_VERIFY(!connected->snapshot()["running"].toBool());
    }
    void deviceAutoSaveReportsWriteFailuresWithoutChangingAppliedConfiguration() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        const auto applied = readJson(data.path()+"/dualpc.json");
        QVERIFY(QDir().mkdir(data.path()+"/native-device-settings.json"));
        window->findChild<QDoubleSpinBox *>("kmbox.timeout")->setValue(.7);
        QTRY_VERIFY(window->findChild<QLabel *>("deviceSaveStatus")->text().contains("自动保存失败"));
        QCOMPARE(readJson(data.path()+"/dualpc.json"), applied);
    }
    void aboutPageShowsContactEmailAndCopiesItWithoutSendingMail() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY(card(*window, "AutoCombatTask"));
        navigate(*window, "about");
        auto email = window->findChild<QLabel *>("authorEmail");
        QVERIFY(email && email->text() == "lidada0202@gmail.com");
        auto contact = window->findChild<QPushButton *>("contactAuthor");
        QVERIFY(contact);
        const QUrl url(contact->property("linkUrl").toString());
        QCOMPARE(url.scheme(), QString("mailto"));
        QCOMPARE(url.path(), email->text());
        auto copy = window->findChild<QPushButton *>("copyAuthorEmail");
        QVERIFY(copy);
        copy->click();
        QCOMPARE(QApplication::clipboard()->text(), email->text());
        QTest::qWait(100); // Let the newly shown scroll page finish its width-dependent layout.
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window->grab().save(artifacts+"/about-contact.png");
    }
    void triggerFieldsAutoSaveWhileFocusedRejectPartialJsonAndFlushOnExit() {
        QTemporaryDir data;
        const auto created = runtime::scriptManage(root, data.path(), {{"op", "create"}, {"name", "AutoSave"}});
        const auto id = created["selected"].toString();
        const QString code = "from ok import TriggerTask\nclass AutoSave(TriggerTask):\n"
            "    def __init__(self, *args, **kwargs):\n        super().__init__(*args, **kwargs)\n"
            "        self.default_config = {'Count': 2, 'Rate': 0.5, 'Title': 'old', 'Payload': {'x': 1}}\n"
            "        self.config_type = {'Count': {'minimum': 1, 'maximum': 100}}\n"
            "    def run(self):\n        return False\n";
        runtime::scriptManage(root, data.path(), {{"op", "save"}, {"script", id}, {"code", code}});
        const auto saved = [&] {
            return QFile::exists(data.path()+"/native-scripts.json")
                ? readJson(data.path()+"/native-scripts.json")[id].toObject()["values"].toObject() : QJsonObject{};
        };
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, id), 10000);
        navigate(*window, "triggers");
        auto trigger = card(*window, id);
        trigger->setExpanded(true);
        QPointer<QSpinBox> count = trigger->findChild<QSpinBox *>("field-Count");
        QVERIFY(count);
        count->setFocus();
        auto focused = qApp->focusWidget();
        count->setValue(7);
        QTRY_COMPARE(saved()["Count"].toInt(), 7);
        QVERIFY(count);
        QCOMPARE(qApp->focusWidget(), focused);
        count->setValue(2);
        QTRY_COMPARE(saved()["Count"].toInt(), 2);
        auto rate = trigger->findChild<QDoubleSpinBox *>("field-Rate");
        rate->setFocus();
        rate->setValue(.75);
        QTRY_COMPARE(saved()["Rate"].toDouble(), .75);
        QPointer<QLineEdit> title = trigger->findChild<QLineEdit *>("field-Title");
        title->setFocus();
        title->selectAll();
        QTest::keyClicks(title, "latest-title");
        QTRY_COMPARE(saved()["Title"].toString(), QString("latest-title"));
        QVERIFY(title && title->hasFocus());
        auto json = trigger->findChild<QWidget *>("field-Payload")->findChild<QPlainTextEdit *>();
        json->setFocus();
        json->setPlainText("{");
        QTest::qWait(450);
        QVERIFY(!saved().contains("Payload"));
        QVERIFY(trigger->findChild<QLabel *>("configSaveStatus")->text().contains("输入不完整"));
        json->setPlainText("{\"x\": 2}");
        QTRY_COMPARE(saved()["Payload"].toObject()["x"].toInt(), 2);
        QVERIFY(trigger->expanded());
        for (auto button : trigger->body()->findChildren<QPushButton *>()) QVERIFY(button->text() != "保存");
        QSignalSpy exited(window.get(), &Window::exitAccepted);
        count->setFocus();
        count->setValue(9);
        window->findChild<QAction *>("trayExit")->trigger();
        QTRY_COMPARE(exited.count(), 1);
        QCOMPARE(saved()["Count"].toInt(), 9);
        window.reset();
        auto reopened = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*reopened, id), 10000);
        auto restored = card(*reopened, id);
        QCOMPARE(restored->findChild<QSpinBox *>("field-Count")->value(), 9);
        QCOMPARE(restored->findChild<QLineEdit *>("field-Title")->text(), QString("latest-title"));
        QCOMPARE(saved()["Payload"].toObject()["x"].toInt(), 2);
    }
    void taskStatusShowsRecognizedPartyAndModeAndPreservesTheLastResultWhenPaused() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY(card(*window, "DailyTask2"));
        navigate(*window, "tasks");
        QTRY_VERIFY(card(*window, "DailyTask2")->height() >= 76);
        auto send = [&](const QJsonObject &message) {
            QVERIFY(QMetaObject::invokeMethod(window.get(), "handleEngineMessage", Qt::DirectConnection,
                                             Q_ARG(QJsonObject, message)));
        };
        send({{"event", "status"}, {"data", QJsonObject{{"paused", false}, {"current", "DailyTask2"}}}});
        QJsonObject info{{"members", QJsonArray{
            QJsonObject{{"class", "Baizhi"}, {"current", true}}, QJsonObject{{"class", "Mortefi"}},
            QJsonObject{{"class", "Verina"}}}}, {"mode", "python"}, {"code_state", "ready"},
            {"bridge", QJsonObject{{"startup_ms", 550}, {"ping_ms", .4}, {"frame_requests", 20}, {"frame_copies", 12}}}};
        send({{"event", "combat_info"}, {"data", info}});
        QLabel *summary = nullptr;
        for (auto label : window->findChildren<QLabel *>("taskPartySummary"))
            if (label->isVisible()) summary = label;
        QVERIFY(summary);
        const auto text = summary->property("fullTeamText").toString();
        QVERIFY(text.contains("白芷（当前）") && text.contains("莫特斐") && text.contains("维里奈"));
        QVERIFY(text.contains("Python 工坊"));
        QVERIFY(summary->toolTip().contains("不包含采集卡"));
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window->grab().save(artifacts + "/tasks-team.png");
        send({{"event", "status"}, {"data", QJsonObject{{"paused", true}}}});
        QVERIFY(summary->property("fullTeamText").toString().startsWith("上次识别"));
        info["mode"] = "builtin";
        send({{"event", "combat_info"}, {"data", info}});
        QVERIFY(summary->property("fullTeamText").toString().contains("内置 Rust"));
    }
    void oneDetectionLoadsAllParametersAndSwitchesCardsWithoutRescanning() {
        QTemporaryDir data;
        auto config = Config::defaults();
        config.set("capture.device_path", "card-b");
        config.set("capture.device_name", "Capture B");
        config.set("capture.device_index", 1);
        config.set("capture.width", 1920);
        config.set("capture.height", 1080);
        config.set("capture.fourcc", "NV12");
        config.set("capture.fps", 240);
        config.set("kmbox.dry_run", true);
        config.save(data.path() + "/dualpc.json");
        std::atomic<int> scans{0};
        const QJsonArray detected{
            QJsonObject{{"name", "Capture A"}, {"path", "card-a"}, {"index", 0},
                {"modes", QJsonArray{Mode{1280, 720, 60, "YUY2"}.json(), Mode{1920, 1080, 30, "MJPG"}.json(),
                    Mode{1280, 720, 60, "NV12"}.json(), Mode{1920, 1080, 60, "NV12"}.json(),
                    Mode{1920, 1080, 144, "RGB3"}.json()}}},
            QJsonObject{{"name", "Capture B"}, {"path", "card-b"}, {"index", 1},
                {"modes", QJsonArray{Mode{1920, 1080, 120, "NV12"}.json(), Mode{1920, 1080, 240, "NV12"}.json(),
                                     Mode{3840, 2160, 60, "NV12"}.json()}}},
            QJsonObject{{"name", "Offline"}, {"path", "card-c"}, {"index", 2},
                {"modes", QJsonArray{}}, {"error", "设备占用"}},
            QJsonObject{{"name", "Other formats only"}, {"path", "card-d"}, {"index", 3},
                {"modes", QJsonArray{Mode{1920, 1080, 30, "MJPG"}.json()}}}};
        Window window(root, data.path(), {}, {}, [&](const Config &) { ++scans; return detected; });
        window.show();
        auto refresh = window.findChild<QPushButton *>("refreshDevices");
        QCOMPARE(refresh->text(), QString("检测设备与参数"));
        refresh->click();
        auto device = window.findChild<QComboBox *>("captureDevice");
        auto resolution = window.findChild<QComboBox *>("captureResolution");
        auto format = window.findChild<QComboBox *>("captureFormat");
        auto fps = window.findChild<QComboBox *>("captureFps");
        QTRY_COMPARE(device->count(), 4);
        QCOMPARE(scans.load(), 1);
        QCOMPARE(device->currentText(), QString("Capture B"));
        QCOMPARE(fps->currentData().toDouble(), 240.);
        QCOMPARE(resolution->currentData().toList(), (QVariantList{1920, 1080}));
        QCOMPARE(format->count(), 2);
        QCOMPARE(format->currentText(), QString("NV12"));
        QVERIFY(format->isEnabled());
        QVERIFY(!window.findChild<QLineEdit *>("capture.fourcc"));
        device->setCurrentIndex(0);
        QCOMPARE(format->currentText(), QString("NV12"));
        QCOMPARE(fps->currentData().toDouble(), 60.);
        QCOMPARE(fps->findData(30.), -1);
        format->setCurrentIndex(format->findData("RGB3"));
        QCOMPARE(resolution->count(), 1);
        QCOMPARE(fps->currentData().toDouble(), 144.);
        const auto draft = data.path() + "/native-device-settings.json";
        QTRY_VERIFY(QFile::exists(draft) &&
            Config{readJson(draft)["config"].toObject()}.s("capture.fourcc") == "RGB3");
        QCOMPARE(scans.load(), 1);
        format->setCurrentIndex(format->findData("NV12"));
        resolution->setCurrentIndex(resolution->findData(QVariantList{1280, 720}));
        QCOMPARE(format->currentText(), QString("NV12"));
        QCOMPARE(fps->currentData().toDouble(), 60.);
        device->setCurrentIndex(3);
        QCOMPARE(resolution->count(), 0);
        QCOMPARE(fps->count(), 0);
        QCOMPARE(format->count(), 2);
        QVERIFY(window.findChild<QLabel *>("captureScanStatus")->text().contains("NV12"));
        device->setCurrentIndex(1);
        QVERIFY(fps->findData(240.) >= 0);
        fps->setCurrentIndex(fps->findData(240.));
        QTRY_VERIFY(QFile::exists(data.path()+"/native-device-settings.json") &&
            readJson(data.path()+"/native-device-settings.json")["config"].toObject()["capture"].toObject()["fps"].toDouble() == 240.);
        const Config selected{readJson(data.path()+"/native-device-settings.json")["config"].toObject()};
        QCOMPARE(selected.s("capture.device_path"), QString("card-b"));
        QCOMPARE(selected.s("capture.fourcc"), QString("NV12"));
        QCOMPARE(selected.n("capture.width"), 1920);
        QCOMPARE(selected.n("capture.height"), 1080);
        QCOMPARE(scans.load(), 1);
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window.grab().save(artifacts + "/capture-detection.png");
        device->setCurrentIndex(2);
        QCOMPARE(resolution->count(), 0);
        QCOMPARE(format->count(), 2);
        QCOMPARE(fps->count(), 0);
        QVERIFY(window.findChild<QLabel *>("captureScanStatus")->text().contains("设备占用"));
        window.findChild<QCheckBox *>("manualCapture")->setChecked(true);
        QVERIFY(format->isEnabled());
        QTRY_VERIFY(QFile::exists(data.path()+"/native-device-settings.json") &&
                    readJson(data.path()+"/native-device-settings.json")["manual_capture"].toBool());
        const Config saved{readJson(data.path()+"/native-device-settings.json")["config"].toObject()};
        QCOMPARE(saved.n("capture.width"), 1920);
        QCOMPARE(saved.d("capture.fps"), 240.);
        QVERIFY(saved.s("capture.device_path").isEmpty());
    }
    void unsupportedWorkshopOffersAddressedMailDraftAndCopiesFeedback() {
        QTemporaryDir data;
        QDir().mkpath(data.path() + "/workshop-library");
        const QJsonArray entries{
            QJsonObject{{"id", "known"}, {"team", "Baizhi, Mortefi, Verina"}, {"name", "已支持方案"},
                        {"author", "OriginalAuthor"}, {"version", "1.0"}, {"description", "测试"}},
            QJsonObject{{"id", "future"}, {"team", "Baizhi, FutureCharacter, Verina"}, {"name", "测试 & 方案"},
                        {"author", "WorkshopAuthor"}, {"version", "2.0"}, {"description", "新角色方案"}}};
        writeJson(data.path() + "/workshop-library/index.json", {{"entries", entries}});
        writeJson(data.path() + "/workshop-library/settings.json", {{"auto_update", false}, {"interval_hours", 24}});
        auto window = create(data);
        navigate(*window, "characters");
        MailRecorder recorder;
        QDesktopServices::setUrlHandler("mailto", &recorder, "record");
        const auto cleanup = qScopeGuard([] { QDesktopServices::unsetUrlHandler("mailto"); });
        bool verified = false;
        QTimer timer;
        timer.setInterval(20);
        connect(&timer, &QTimer::timeout, window.get(), [&] {
            auto dialog = window->findChild<QDialog *>("workshopDialog");
            if (!dialog) return;
            auto table = dialog->findChild<QTableWidget *>("workshopTable");
            if (table->rowCount() != 2) return;
            auto notice = dialog->findChild<QWidget *>("workshopCompatibility");
            table->selectRow(0);
            const bool hiddenForKnown = !notice->isVisible();
            table->selectRow(1);
            dialog->layout()->activate();
            auto preview = dialog->findChild<QScrollArea *>("workshopPreviewScroll");
            preview->widget()->layout()->activate();
            auto importButton = dialog->findChild<QPushButton *>("workshopImport");
            auto feedback = dialog->findChild<QPushButton *>("workshopFeedback");
            auto feedbackHint = dialog->findChild<QLabel *>("workshopCompatibilityHint");
            const bool shownForUnknown = notice->isVisible() && feedback->isVisible() && !importButton->isEnabled() &&
                feedbackHint->height() >= feedbackHint->heightForWidth(feedbackHint->width());
            const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
            if (!artifacts.isEmpty()) dialog->grab().save(artifacts + "/workshop-feedback.png");
            feedback->click();
            const QUrlQuery query(recorder.opened);
            const auto body = query.queryItemValue("body", QUrl::FullyDecoded);
            dialog->findChild<QPushButton *>("workshopCopyFeedback")->click();
            const auto copied = QApplication::clipboard()->text();
            verified = hiddenForKnown && shownForUnknown && recorder.count == 1 &&
                recorder.opened.scheme() == "mailto" && recorder.opened.path() == "lidada0202@gmail.com" &&
                query.queryItems().size() == 2 && body.contains("FutureCharacter") &&
                body.contains("测试 & 方案") && body.contains("WorkshopAuthor") && body.contains("2.0") &&
                copied.contains("lidada0202@gmail.com") && copied.contains(body);
            table->selectRow(0);
            verified &= !notice->isVisible();
            dialog->accept();
        });
        timer.start();
        QTimer::singleShot(5000, window.get(), [&] {
            if (auto dialog = window->findChild<QDialog *>("workshopDialog")) dialog->reject();
        });
        window->findChild<QPushButton *>("openWorkshop")->click();
        QVERIFY(verified);
    }
    void trayExitAcceptsHiddenAndMinimizedWindows() {
        for (const bool hidden : {true, false}) {
            QTemporaryDir data;
            auto window = create(data);
            QTRY_VERIFY(card(*window, "DailyTask2"));
            QSignalSpy exited(window.get(), &Window::exitAccepted);
            if (hidden) window->hide();
            else window->showMinimized();
            auto exit = window->findChild<QAction *>("trayExit");
            QVERIFY(exit);
            exit->trigger();
            QCOMPARE(exited.count(), 1);
            QVERIFY(!window->isVisible());
        }
    }
    void trayExitWaitsForPendingDevicesAndDoesNotStartTheTask() {
        QTemporaryDir data;
        std::atomic<bool> finish{false};
        std::atomic<int> connections{0};
        Backend *connectedBackend = nullptr;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            connectedBackend = &backend;
            ++connections;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (!finish && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            backend.start(config, true);
        });
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        QSignalSpy exited(window.get(), &Window::exitAccepted);
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool()) button->click();
        QTRY_COMPARE(connections.load(), 1);
        window->hide();
        window->findChild<QAction *>("trayExit")->trigger();
        QCOMPARE(exited.count(), 0);
        finish = true;
        QTRY_COMPARE_WITH_TIMEOUT(exited.count(), 1, 5000);
        QCOMPARE(accepted.count(), 0);
        QVERIFY(connectedBackend && !connectedBackend->snapshot()["running"].toBool());
    }
    void hiddenTrayExitCanBeCancelledAndThenSaveTheScript() {
        QTemporaryDir data;
        const auto result = runtime::scriptManage(root, data.path(), {{"op", "create"}, {"name", "TrayExitScript"}});
        auto window = create(data);
        QTRY_VERIFY(card(*window, result["selected"].toString()));
        navigate(*window, "scripts");
        auto editor = window->findChild<QPlainTextEdit *>("scriptEditor");
        QTRY_VERIFY(editor->toPlainText().contains("class TrayExitScript"));
        editor->appendPlainText("# retained when quitting from tray");
        editor->document()->setModified(true);
        window->hide();
        QSignalSpy exited(window.get(), &Window::exitAccepted);
        auto exit = window->findChild<QAction *>("trayExit");
        const auto answer = [](QMessageBox::StandardButton choice) {
            QTimer::singleShot(0, [choice] {
                if (auto message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                    message->button(choice)->click();
            });
        };
        answer(QMessageBox::Cancel);
        exit->trigger();
        QCOMPARE(exited.count(), 0);
        QVERIFY(editor->document()->isModified());
        answer(QMessageBox::Save);
        exit->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(exited.count(), 1, 5000);
        QVERIFY(!editor->document()->isModified());
        QFile saved(data.path() + "/ok_tasks/TrayExitScript.py");
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().contains("# retained when quitting from tray"));
    }
    void workshopPortraitAliasesResolveToTheirActualCharacterImages() {
        for (const auto &pair : QList<QPair<QString, QString>>{{"Buling", "Douling"}, {"Lynae", "Linnai"},
                 {"Sigrika", "Xigelika"}, {"Yangyang: Xuanling", "YangYangSp"}, {"Shorekeeper", "ShoreKeeper"}}) {
            const auto original = classic::characterPortrait(root, pair.first);
            QVERIFY2(!original.isNull(), qPrintable(pair.first));
            QCOMPARE(original.cacheKey(), classic::characterPortrait(root, pair.second).cacheKey());
        }
        for (const auto &name : QStringList{"Suoming", "Aalto", "Lingyang", "Lumi", "Yangyang"})
            QVERIFY2(!classic::characterPortrait(root, name).isNull(), qPrintable(name));
        QVERIFY(classic::characterPortrait(root, "UnknownCharacter").isNull());
    }
    void chineseActionControlsInsertTheOriginalExecutableCall() {
        QTemporaryDir data;
        const auto result = runtime::scriptManage(root, data.path(), {{"op", "create"}, {"name", "ChineseActions"}});
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, result["selected"].toString()), 10000);
        navigate(*window, "scripts");
        auto snippets = window->findChild<QListWidget *>("scriptSnippets");
        QTRY_VERIFY_WITH_TIMEOUT(snippets->count() >= 81, 10000);
        QListWidgetItem *chosen = nullptr;
        for (int i = 0; i < snippets->count(); ++i) {
            QVERIFY(snippets->item(i)->text().contains(QRegularExpression("[\\x{4e00}-\\x{9fff}]")));
            if (snippets->item(i)->data(Qt::UserRole).toJsonObject()["name"] == "click_relative")
                chosen = snippets->item(i);
        }
        QVERIFY(chosen);
        bool shown = false;
        QTimer::singleShot(80, window.get(), [&] {
            auto dialog = window->findChild<QDialog *>("scriptActionDialog");
            if (!dialog)
                return;
            shown = dialog->windowTitle() == "按画面比例点击";
            auto x = dialog->findChild<QDoubleSpinBox *>("parameterNumber-x");
            auto y = dialog->findChild<QDoubleSpinBox *>("parameterNumber-y");
            auto moveBack = dialog->findChild<QComboBox *>("parameterChoice-move_back");
            auto key = dialog->findChild<QComboBox *>("parameterChoice-key");
            if (!x || !y || !moveBack || !key) { dialog->reject(); return; }
            x->setValue(.25);
            y->setValue(.75);
            moveBack->setCurrentIndex(moveBack->findData("True"));
            key->setCurrentIndex(key->findData("'right'"));
            const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
            if (!artifacts.isEmpty())
                dialog->grab().save(artifacts + "/script-action.png");
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        QTimer::singleShot(6000, window.get(), [&] {
            if (auto dialog = window->findChild<QDialog *>("scriptActionDialog")) dialog->reject();
        });
        QMetaObject::invokeMethod(snippets, "itemDoubleClicked", Qt::DirectConnection, Q_ARG(QListWidgetItem *, chosen));
        QVERIFY(shown);
        auto editor = window->findChild<QPlainTextEdit *>("scriptEditor");
        QTRY_VERIFY_WITH_TIMEOUT(editor->toPlainText().contains("self.click_relative(0.25, 0.75"), 10000);
        QVERIFY(editor->toPlainText().contains("move_back=True"));
        QVERIFY(editor->toPlainText().contains("key='right'"));
    }
    void sharedDialogButtonsAndPageThemesAreChineseAndKeepNavigation() {
        for (const auto &theme : {QString("light"), QString("dark")}) {
            QTemporaryDir data;
            writeJson(data.path() + "/native-ui.json", {{"theme", theme}});
            auto window = create(data);
            QTRY_VERIFY(card(*window, "DailyTask2"));
            QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel | QDialogButtonBox::Close);
            QCOMPARE(buttons.button(QDialogButtonBox::Save)->text().remove('&'), QString("保存"));
            QCOMPARE(buttons.button(QDialogButtonBox::Cancel)->text().remove('&'), QString("取消"));
            QCOMPARE(buttons.button(QDialogButtonBox::Close)->text().remove('&'), QString("关闭"));
            QCOMPARE(qApp->palette().color(QPalette::Highlight), QColor(theme == "light" ? "#3269e8" : "#8b6cf0"));
            const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
            for (const auto &id : {"dualpc", "capture", "tasks", "triggers", "characters", "scripts", "templates", "schedule"}) {
                navigate(*window, id);
                QTest::qWait(30);
                QVERIFY(window->findChild<QListWidget *>("navigation")->currentRow() >= 0);
                if (!artifacts.isEmpty())
                    window->grab().save(artifacts + '/' + theme + '-' + id + ".png");
            }
            window->resize(1000, 680);
            navigate(*window, "dualpc");
            QTest::qWait(30);
            QVERIFY(window->width() <= 1020);
            if (!artifacts.isEmpty())
                window->grab().save(artifacts + '/' + theme + "-compact.png");
        }
    }
    void workshopCachedImportCompletesThroughTheConfirmationDialog_data() {
        QTest::addColumn<bool>("missingManifest");
        QTest::newRow("complete-cache")<<false;
        QTest::newRow("recover-missing-manifest")<<true;
    }
    void workshopCachedImportCompletesThroughTheConfirmationDialog() {
        QFETCH(bool,missingManifest);
        QTemporaryDir data;
        const auto archive=QByteArray::fromBase64(
            "UEsDBBQAAAAIAIKWdV0rXkJOYwAAAIcAAAAJAAAAdGVhbS5qc29uq1bKS8xNVbJSUPJPS8vJzEtVyMwtyC8qUdJRUEpJLU4uyiwoyczPw1SgUJJaDFaVWFqSkV8EUhACFSlLLSqG6jHUMwCJlKQm5oK4TomZVRmZOgq+QANS04CMsNSizLxEpVoAUEsDBBQAAAAIAIKWdV2qGkIHPwAAAFAAAAAJAAAAQmFpemhpLnB5SyvKz1UoLkrWS85ILNJzSsysyshUyMwtyC8qUYDyEosV/Isy0zPzEnO4knMSi4uhEhowUU0rLgUgKABKcQEAUEsDBBQAAAAIAIKWdV1/G95CPgAAAFMAAAAKAAAATW9ydGVmaS5weUsrys9VKC5K1kvOSCzS880vKklNy1TIzC0AshRg3MRiBf+izPTMvMQcruScxOJimIwGTFjTiksBCAqAclwAUEsDBBQAAAAIAIKWdV2jFt7IPQAAAFAAAAAJAAAAVmVyaW5hLnB5SyvKz1UoLkrWS85ILNILSy3KzEtUyMwtyC8qUYDyEosV/Isy04HMHK7knMTiYqiEBkxU04pLAQgKgFJcAFBLAQIUABQAAAAIAIKWdV0rXkJOYwAAAIcAAAAJAAAAAAAAAAAAAACAAQAAAAB0ZWFtLmpzb25QSwECFAAUAAAACACClnVdqhpCBz8AAABQAAAACQAAAAAAAAAAAAAAgAGKAAAAQmFpemhpLnB5UEsBAhQAFAAAAAgAgpZ1XX8b3kI+AAAAUwAAAAoAAAAAAAAAAAAAAIAB8AAAAE1vcnRlZmkucHlQSwECFAAUAAAACACClnVdoxbeyD0AAABQAAAACQAAAAAAAAAAAAAAgAFWAQAAVmVyaW5hLnB5UEsFBgAAAAAEAAQA3QAAALoBAAAAAA==");
        const auto sha=QString::fromLatin1(QCryptographicHash::hash(archive,QCryptographicHash::Sha256).toHex());
        const auto cache=data.path()+"/workshop-library";
        QVERIFY(QDir().mkpath(cache+"/archives"));
        QFile file(cache+"/archives/"+sha+".zip");QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(archive),qint64(archive.size()));file.close();
        writeJson(cache+"/settings.json",{{"auto_update",false}});
        QJsonObject entry{
            {"id","offline-import"},{"sha256",sha},{"name","Offline import"},
            {"description","Offline import test"},{"team","Baizhi, Mortefi, Verina"},
            {"author","Test"},{"version","1.0"}};
        if(!missingManifest)entry["manifest"]=QJsonObject{
            {"name","Offline import"},{"description","Offline import test"},
            {"team","Baizhi, Mortefi, Verina"},{"author","Test"},{"version","1.0"}};
        writeJson(cache+"/index.json",{{"entries",QJsonArray{entry}}});
        auto window=create(data);QTRY_VERIFY(card(*window,"DailyTask2"));navigate(*window,"characters");
        bool clicked=false,confirmed=false,imported=false;QString lastStatus,modalStatus;
        QTimer timer;timer.setInterval(20);
        connect(&timer,&QTimer::timeout,window.get(),[&] {
            for(auto widget:QApplication::topLevelWidgets()) {
                auto question=qobject_cast<QMessageBox *>(widget);
                if(!question || !question->isVisible())continue;
                modalStatus=question->windowTitle()+": "+question->text();
                if(question->text().contains("导入并启用此工坊代码")) {
                    confirmed=true;question->button(QMessageBox::Yes)->click();
                } else {
                    question->reject();
                }
                return;
            }
            auto dialog=window->findChild<QDialog *>("workshopDialog");if(!dialog)return;
            lastStatus=dialog->findChild<QLabel *>("workshopStatus")->text();
            auto table=dialog->findChild<QTableWidget *>("workshopTable");
            auto button=dialog->findChild<QPushButton *>("workshopImport");
            if(!clicked && table->rowCount()==1 && button->isEnabled()) {clicked=true;button->click();return;}
            if(lastStatus.contains("队伍已导入")) {imported=true;timer.stop();dialog->accept();}
        });
        timer.start();
        QTimer::singleShot(15000,window.get(),[&] {
            if(auto modal=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))modal->reject();
            if(auto dialog=window->findChild<QDialog *>("workshopDialog"))dialog->reject();
        });
        window->findChild<QPushButton *>("openWorkshop")->click();
        QVERIFY(clicked);QVERIFY2(confirmed,qPrintable(modalStatus+"\n"+lastStatus));QVERIFY2(imported,qPrintable(modalStatus+"\n"+lastStatus));
        const auto config=data.path()+"/configs-dualpc/custom_teams/Baizhi__Mortefi__Verina/team.json";
        QVERIFY(QFile::exists(config));QCOMPARE(readJson(config)["code_mode"].toString(),QString("import"));
    }
    void workshopFirstUseGuidesRefreshAndShowsLiveCountsAndFailureCause() {
        QTemporaryDir data;
        QDir().mkpath(data.path() + "/workshop-library");
        writeJson(data.path() + "/workshop-library/settings.json", {{"auto_update", false}});
        auto window = create(data);
        QTRY_VERIFY(card(*window, "DailyTask2"));
        bool checked = false;
        QTimer timer;
        connect(&timer, &QTimer::timeout, window.get(), [&] {
            auto dialog = window->findChild<QDialog *>("workshopDialog");
            if (!dialog) return;
            auto source = dialog->findChild<QLineEdit *>("workshopSource");
            if (source->text().isEmpty()) return;
            auto title = dialog->findChild<QLabel *>("workshopSyncTitle");
            auto status = dialog->findChild<QLabel *>("workshopStatus");
            auto progress = dialog->findChild<QProgressBar *>("workshopSyncProgress");
            auto guide = dialog->findChild<QPushButton *>("workshopRefreshGuide");
            checked = title->text().contains("首次使用") && status->text().contains("立即刷新") && guide->isEnabled();
            const QJsonObject busy{{"busy", true}, {"message", "正在下载并校验队伍代码…"},
                {"completed", 7}, {"downloaded", 6}, {"failed", 1}, {"total", 20}, {"elapsed_seconds", 18}};
            QMetaObject::invokeMethod(window.get(), "workshopActivityChanged", Q_ARG(QJsonObject, busy));
            checked &= progress->isVisible() && progress->value() == 7 && progress->maximum() == 20 &&
                status->text().contains("7 / 20") && status->text().contains("18 秒") &&
                !guide->isEnabled() && !dialog->findChild<QPushButton *>("workshopDownload")->isEnabled();
            const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
            if (!artifacts.isEmpty()) dialog->grab().save(artifacts + "/workshop-refresh.png");
            const QJsonObject failed{{"busy", false}, {"error", "连接超时，请检查网络或代理后重试"}};
            QMetaObject::invokeMethod(window.get(), "workshopActivityChanged", Q_ARG(QJsonObject, failed));
            checked &= guide->isEnabled() && !progress->isVisible() && status->text().contains("连接超时") &&
                window->findChild<QLabel *>("workshopSyncSummary")->text().contains("连接超时");
            if (!artifacts.isEmpty()) dialog->grab().save(artifacts + "/workshop-refresh-failed.png");
            timer.stop();
            dialog->accept();
        });
        timer.start(30);
        QTimer::singleShot(5000, window.get(), [&] {
            if (auto dialog = window->findChild<QDialog *>("workshopDialog")) dialog->reject();
        });
        window->findChild<QPushButton *>("openWorkshop")->click();
        QVERIFY(checked);
        QVERIFY(!QFile::exists(data.path() + "/workshop-library/index.json"));
    }
    void workshopStartupChecksDespiteRecentAttemptAndReportsInvalidSource() {
        QTemporaryDir data;
        QDir().mkpath(data.path() + "/workshop-library");
        writeJson(data.path() + "/workshop-library/settings.json", {{"auto_update", true},
            {"source", "http://invalid/teams.json"}}); // Reject locally; never contact a server.
        writeJson(data.path() + "/workshop-library/index.json", {{"attempted_at", double(QDateTime::currentSecsSinceEpoch())}});
        auto window = create(data);
        QSignalSpy activity(window.get(), &Window::workshopActivityChanged);
        QVERIFY(QMetaObject::invokeMethod(window.get(), "updateWorkshop", Q_ARG(bool, true)));
        QVERIFY(!activity.isEmpty());
        QVERIFY(activity.first()[0].toJsonObject()["busy"].toBool());
        QTRY_VERIFY_WITH_TIMEOUT(activity.count() >= 2 && !activity.last()[0].toJsonObject()["busy"].toBool(), 10000);
        QVERIFY(activity.last()[0].toJsonObject()["error"].toString().contains("HTTPS 地址"));
        QVERIFY(window->findChild<QPushButton *>("openWorkshop")->text().contains("刷新失败"));
        const auto index = readJson(data.path() + "/workshop-library/index.json");
        QVERIFY(index["error"].toString().contains("HTTPS 地址"));
    }
    void workshopShowsCachedVersionsWithoutNetworkOrChangingCurrentTeams() {
        QTemporaryDir data;
        QDir().mkpath(data.path() + "/workshop-library");
        QJsonObject index{{"entries", QJsonArray{QJsonObject{{"id", "test"},
                                                      {"team", "Baizhi, Mortefi, Verina"},
                                                      {"name", "Baizhi_Mortefi_Verina"},
                                                      {"author", "Author"},
                                                      {"version", "1.0"},
                                                      {"description", "离线测试方案\n选中队伍后，可在右侧查看适用场景、角色要求和完整说明。"}}}}};
        const auto fixture = qEnvironmentVariable("OKWW_UI_WORKSHOP_FIXTURE");
        if (!fixture.isEmpty()) {
            index = readJson(fixture);
            QDir source(QFileInfo(fixture).absolutePath() + "/archives");
            QDir().mkpath(data.path() + "/workshop-library/archives");
            for (const auto &name : source.entryList({"*.zip"}, QDir::Files))
                QVERIFY(QFile::copy(source.filePath(name), data.path() + "/workshop-library/archives/" + name));
        }
        const auto expected = index["entries"].toArray();
        writeJson(data.path() + "/workshop-library/index.json", index);
        writeJson(data.path() + "/native-ui.json", {{"theme", "light"}});
        auto window = create(data);
        navigate(*window, "characters");
        bool shown = false;
        bool settingsSent = false;
        QTimer timer;
        timer.setInterval(20);
        connect(&timer, &QTimer::timeout, window.get(), [&] {
            auto dialog = window->findChild<QDialog *>("workshopDialog");
            if (!dialog)
                return;
            auto table = dialog->findChild<QTableWidget *>("workshopTable");
            if (table->rowCount() != expected.size())
                return;
            if (!settingsSent) {
                settingsSent = true;
                dialog->findChild<QSpinBox *>("workshopInterval")->setValue(6);
                dialog->findChild<QPushButton *>("workshopSave")->click();
                return;
            }
            const auto settings = data.path() + "/workshop-library/settings.json";
            if (!QFile::exists(settings) || readJson(settings)["interval_hours"].toInt() != 6)
                return;
            shown = table->item(0, 1)->text() == expected.first().toObject()["author"].toString() &&
                    table->item(0, 0)->text().contains(QRegularExpression("[\\x{4e00}-\\x{9fff}]")) &&
                    dialog->findChild<QLabel *>("workshopMeta")->text().contains("作者：" + expected.first().toObject()["author"].toString()) &&
                    dialog->findChild<QLineEdit *>("workshopSource")->text().contains("yamadafz/ok-ww-char-code");
            for (int slot = 0; slot < 3; ++slot) {
                auto portrait = dialog->findChild<QWidget *>("workshopPortrait-" + QString::number(slot));
                shown &= portrait && portrait->isVisible() && !portrait->accessibleName().isEmpty();
            }
            const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
            if (!artifacts.isEmpty()) {
                dialog->grab().save(artifacts + "/workshop.png");
                for (auto radio : window->findChildren<QRadioButton *>())
                    if (radio->text() == "深色") radio->click();
                dialog->grab().save(artifacts + "/workshop-dark.png");
            }
            dialog->accept();
        });
        timer.start();
        QTimer::singleShot(5000, window.get(), [&] {
            if (auto dialog = window->findChild<QDialog *>("workshopDialog"))
                dialog->reject();
        });
        window->findChild<QPushButton *>("openWorkshop")->click();
        QVERIFY(shown);
        QVERIFY(!QFile::exists(data.path() + "/configs-dualpc/custom_teams"));
    }
    void generalScriptEditorSavesLoopsAndKeepsUnsavedEditsAcrossCatalogUpdates() {
        QTemporaryDir data;
        const auto result =
            runtime::scriptManage(root, data.path(), {{"op", "create"}, {"name", "UiExample"}});
        const auto id = result["selected"].toString();
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, id), 10000);
        navigate(*window, "scripts");
        auto editor = window->findChild<QPlainTextEdit *>("scriptEditor");
        auto repeat = window->findChild<QSpinBox *>("scriptRepeat");
        auto continuous = window->findChild<QCheckBox *>("scriptContinuous");
        auto progress=dynamic_cast<classic::ExpandCard *>(window->findChild<QFrame *>("scriptProgressCard"));
        QVERIFY(editor && repeat && continuous && progress);
        QVERIFY(!progress->expanded());
        progress->setExpanded(true); QVERIFY(progress->body()->isVisible());
        progress->setExpanded(false); QVERIFY(!progress->body()->isVisible());
        QVERIFY(editor->toPlainText().contains("class UiExample"));
        editor->appendPlainText("# unsaved marker");
        editor->document()->setModified(true);
        repeat->setValue(3);
        QMetaObject::invokeMethod(repeat, "editingFinished");
        QTRY_VERIFY(QFile::exists(data.path() + "/native-scripts.json"));
        QTRY_COMPARE(readJson(data.path() + "/native-scripts.json")[id].toObject()["repeat"].toInt(), 3);
        QVERIFY(editor->toPlainText().contains("# unsaved marker"));
        QVERIFY(editor->document()->isModified());
        continuous->click();
        QVERIFY(!repeat->isEnabled());
        window->findChild<QPushButton *>("scriptSave")->click();
        QTRY_VERIFY_WITH_TIMEOUT(!editor->document()->isModified(), 10000);
        QFile file(data.path() + "/ok_tasks/UiExample.py");
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.readAll().contains("# unsaved marker"));
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty())
            window->grab().save(artifacts + "/scripts.png");
    }
    void templateGalleryAndMarkupPersistAChangedRegion() {
        QTemporaryDir data;
        runtime::TemplateStore store(data.path() + "/ok_templates");
        QImage image(1280, 720, QImage::Format_RGB888);
        image.fill(QColor("#24465a"));
        const int id = store.add(image);
        store.saveAnnotations(
            id, QJsonArray{QJsonObject{{"name", "old_name"}, {"bbox", QJsonArray{100, 50, 40, 30}}}});
        auto window = create(data);
        navigate(*window, "templates");
        auto grid = window->findChild<QListWidget *>("templateImages");
        auto count = window->findChild<QLabel *>("templateCount");
        auto detail = window->findChild<QLabel *>("templateDetail");
        auto empty = window->findChild<QLabel *>("templateEmpty");
        auto search = window->findChild<QLineEdit *>("templateSearch");
        QVERIFY(grid && count && detail && empty && search);
        QCOMPARE(grid->count(), 1);
        QCOMPARE(count->text(),QString("1 / 1 张")); QVERIFY(empty->isHidden());
        grid->setCurrentRow(0);
        QVERIFY(detail->text().contains("1280 × 720")); QVERIFY(detail->text().contains("old_name"));
        QVERIFY(detail->height() >= detail->fontMetrics().lineSpacing()*3);
        QVERIFY(grid->item(0)->text().startsWith("old_name"));
        search->setText("没有此名称"); QVERIFY(empty->isVisible()); QVERIFY(grid->isHidden());
        QCOMPARE(count->text(),QString("0 / 1 张"));
        search->clear(); QCOMPARE(grid->count(),1); grid->setCurrentRow(0);
        const auto pageArtifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if(!pageArtifacts.isEmpty()) QVERIFY(window->grab().save(pageArtifacts+"/template-gallery.png"));
        bool opened = false;
        QTimer::singleShot(10, window.get(), [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto regions = dialog->findChild<QTableWidget *>("templateRegions");
            if (!regions) {
                dialog->reject();
                return;
            }
            opened = true;
            regions->item(0, 0)->setText("renamed_button");
            qobject_cast<QSpinBox *>(regions->cellWidget(0, 1))->setValue(123);
            const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
            if (!artifacts.isEmpty())
                dialog->grab().save(artifacts + "/template-markup.png");
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        });
        window->findChild<QPushButton *>("templateMarkup")->click();
        QVERIFY(opened);
        QCOMPARE(store.annotations(id)[0].toObject()["name"].toString(), QString("renamed_button"));
        QCOMPARE(store.annotations(id)[0].toObject()["bbox"].toArray()[0].toInt(), 123);
        QVERIFY(!QFile::exists(data.path() + "/native-last-run.json"));
    }
    void initTestCase() {
        QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
        qApp->setFont(QFont("Microsoft YaHei UI", 10));
    }
    void dropdownOpensBelowAndPreservesSelectionUntilChosen() {
        QWidget host;
        host.setStyleSheet(classic::stylesheet(false));
        host.setGeometry(20, 20, 420, 420);
        classic::ComboBox combo(&host);
        combo.setGeometry(24, 24, 280, 36);
        for (int i = 0; i < 40; ++i)
            combo.addItem(QString("选项 %1").arg(i), i);
        combo.setCurrentIndex(35);
        host.show();
        QSignalSpy activated(&combo, &QComboBox::activated);
        combo.showPopup();
        auto popup = combo.view()->window();
        QTRY_VERIFY(popup->isVisible());
        QVERIFY(popup->y() >= combo.mapToGlobal(QPoint(0, combo.height())).y());
        QCOMPARE(combo.currentIndex(), 35);
        QCOMPARE(combo.view()->verticalScrollBar()->value(), 0);
        for(int i=0;i<combo.count();++i)QCOMPARE(combo.itemData(i).toInt(),i);
        QVERIFY(popup->height() < 40 * 28);
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) {
            QDir().mkpath(artifacts);
            popup->grab().save(artifacts + "/dropdown.png");
        }
        const auto index = combo.model()->index(2, 0);
        combo.view()->scrollTo(index, QAbstractItemView::PositionAtCenter);
        QTest::qWait(10);
        QTest::mouseClick(combo.view()->viewport(), Qt::LeftButton, Qt::NoModifier,
                          combo.view()->visualRect(index).center());
        QTRY_COMPARE(combo.currentData().toInt(), 2);
        QCOMPARE(activated.count(), 1);
        combo.showPopup();
        QTest::keyClick(combo.view(), Qt::Key_Escape);
        QCOMPARE(combo.currentData().toInt(), 2);
        combo.setEditable(true);
        combo.setCurrentText("手动输入");
        combo.showPopup();
        QTest::keyClick(combo.view(), Qt::Key_Escape);
        QCOMPARE(combo.currentText(), QString("手动输入"));
    }
    void numericSliderAndPreciseInputShareTheSameValueAndIgnoreWheel() {
        QWidget host;
        host.setStyleSheet(classic::stylesheet(false));
        auto number = new QSpinBox;
        number->setObjectName("boundedNumber");
        number->setRange(0, 4);
        number->setValue(2);
        auto layout = new QVBoxLayout(&host);
        auto editor = classic::sliderEditor(number);
        layout->addWidget(editor);
        host.show();
        auto slider = editor->findChild<QSlider *>("boundedNumber-slider");
        QVERIFY(slider);
        QSignalSpy committed(number, &QAbstractSpinBox::editingFinished);
        slider->setValue(4);
        QTRY_COMPARE(number->value(), 4);
        QTRY_VERIFY(committed.count() > 0);
        number->setValue(1);
        QCOMPARE(slider->value(), 1);
        QWheelEvent wheel(QPointF(8, 8), QPointF(slider->mapToGlobal(QPoint(8, 8))), QPoint{}, QPoint(0, 120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        // The same application guard used by the main window covers sliders.
        NoWheel guard;
        qApp->installEventFilter(&guard);
        QApplication::sendEvent(slider, &wheel);
        qApp->removeEventFilter(&guard);
        QCOMPARE(number->value(), 1);
        QCOMPARE(slider->value(), 1);
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty())
            host.grab().save(artifacts + "/slider-input.png");
    }
    void numericButtonsHaveSeparateHitAreasAndStepBothWays() {
        for (bool dark : {false, true}) {
            QWidget host;
            host.setStyleSheet(classic::stylesheet(dark));
            auto layout = new QVBoxLayout(&host);
            QSpinBox integer;
            QDoubleSpinBox decimal;
            QTimeEdit time(QTime(12, 30));
            integer.setRange(0, 10);
            integer.setValue(5);
            decimal.setRange(0, 10);
            decimal.setValue(5);
            decimal.setSingleStep(.25);
            time.setDisplayFormat("HH:mm");
            time.setCurrentSection(QDateTimeEdit::MinuteSection);
            for (auto spin : QList<QAbstractSpinBox *>{&integer, &decimal, &time})
                layout->addWidget(spin);
            host.resize(260, 180);
            host.show();
            QTest::qWait(10);
            for (auto spin : QList<QAbstractSpinBox *>{&integer, &decimal, &time}) {
                QStyleOptionSpinBox option;
                option.initFrom(spin);
                option.rect = spin->rect();
                option.stepEnabled = QAbstractSpinBox::StepUpEnabled | QAbstractSpinBox::StepDownEnabled;
                const auto up =
                    spin->style()->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxUp, spin);
                const auto down =
                    spin->style()->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxDown, spin);
                QVERIFY2(!up.isEmpty() && !down.isEmpty() && !up.intersects(down),
                         "Increase and decrease buttons overlap");
                QTest::mouseClick(spin, Qt::LeftButton, Qt::NoModifier, up.center());
                if (spin == &integer)
                    QCOMPARE(integer.value(), 6);
                else if (spin == &decimal)
                    QCOMPARE(decimal.value(), 5.25);
                else
                    QCOMPARE(time.time(), QTime(12, 31));
                QTest::mouseClick(spin, Qt::LeftButton, Qt::NoModifier, down.center());
                if (spin == &integer)
                    QCOMPARE(integer.value(), 5);
                else if (spin == &decimal)
                    QCOMPARE(decimal.value(), 5.);
                else
                    QCOMPARE(time.time(), QTime(12, 30));
            }
            // Avoid deleting stack widgets when the parent layout is destroyed.
            integer.setParent(nullptr);
            decimal.setParent(nullptr);
            time.setParent(nullptr);
        }
    }
    void scheduleDropdownsHandleMonthLengthsAndTimeAndIgnoreWheel() {
        QWidget host;
        host.setStyleSheet(classic::stylesheet(false));
        auto layout = new QVBoxLayout(&host);
        auto editor = new classic::DateTimeEditor(QDateTime(QDate(2035, 1, 31), QTime(9, 30, 47)));
        layout->addWidget(editor);
        host.resize(560, 160);
        host.show();
        auto year = editor->findChild<QComboBox *>("scheduleYear");
        auto month = editor->findChild<QComboBox *>("scheduleMonth");
        auto day = editor->findChild<QComboBox *>("scheduleDay");
        auto time = editor->findChild<QTimeEdit *>("scheduleTime");
        QVERIFY(year && month && day && time);
        QVERIFY(editor->findChildren<QCalendarWidget *>().isEmpty());
        QCOMPARE(editor->dateTime(), QDateTime(QDate(2035, 1, 31), QTime(9, 30)));
        int changed = 0;
        editor->onChanged = [&] { ++changed; };
        month->setCurrentIndex(month->findData(2));
        QCOMPARE(editor->date(), QDate(2035, 2, 28));
        QCOMPARE(day->count(), 28);
        year->setCurrentIndex(year->findData(2036));
        QCOMPARE(day->count(), 29);
        day->setCurrentIndex(day->findData(29));
        QCOMPARE(editor->date(), QDate(2036, 2, 29));
        year->setCurrentIndex(year->findData(2035));
        QCOMPARE(editor->date(), QDate(2035, 2, 28));
        editor->findChild<QPushButton *>("scheduleTomorrow")->click();
        QCOMPARE(editor->date(), QDate::currentDate().addDays(1));
        QCOMPARE(editor->dateTime().time(), QTime(9, 30));
        editor->findChild<QPushButton *>("scheduleToday")->click();
        QCOMPARE(editor->date(), QDate::currentDate());
        QVERIFY(changed >= 6);
        time->setFocus();
        time->setSelectedSection(QDateTimeEdit::HourSection);
        QTest::keyClicks(time, "18");
        time->setSelectedSection(QDateTimeEdit::MinuteSection);
        QTest::keyClicks(time, "45");
        QTest::keyClick(time, Qt::Key_Enter);
        QCOMPARE(editor->dateTime().time(), QTime(18, 45));
        NoWheel guard;
        qApp->installEventFilter(&guard);
        const auto before = editor->dateTime();
        for (auto field : QList<QWidget *>{year, month, day, time}) {
            QWheelEvent wheel(QPointF(8, 8), QPointF(field->mapToGlobal(QPoint(8, 8))), QPoint{},
                              QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(field, &wheel);
        }
        qApp->removeEventFilter(&guard);
        QCOMPARE(editor->dateTime(), before);
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) host.grab().save(artifacts + "/date-dropdowns.png");
    }
    void cancellingConnectionDisconnectsAndNeverStartsTheTaskLate() {
        QTemporaryDir data;
        std::atomic<int> connections{0};
        std::atomic<bool> release{false};
        auto window = create(data, [&](Backend &backend, const Config &config) {
            ++connections;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!release && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            backend.start(config, true);
        });
        QPushButton *start = nullptr;
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool())
                start = button;
        QVERIFY(start);
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "AutoCombatTask"), 5000);
        QTest::mouseClick(start, Qt::LeftButton);
        QTRY_COMPARE(connections.load(), 1);
        QVERIFY(start->property("startupPending").toBool());
        QVERIFY(start->isEnabled());
        QVERIFY(!window->findChild<QPushButton *>("refreshDevices")->isEnabled());
        QVERIFY(!card(*window, "AutoCombatTask")->body()->isEnabled());
        for (auto button : card(*window, "AutoCombatTask")->findChildren<QAbstractButton *>())
            if (button->accessibleName().startsWith("启用"))
                QVERIFY(!button->isEnabled());
        QElapsedTimer cancellation;
        cancellation.start();
        QTest::mouseClick(start, Qt::LeftButton);
        QVERIFY(cancellation.elapsed() < 500);
        QVERIFY(!start->property("startupPending").toBool());
        release = true;
        QTRY_VERIFY_WITH_TIMEOUT(!start->property("deviceBusy").toBool(), 10000);
        QCOMPARE(accepted.count(), 0);
        QTest::mouseClick(start, Qt::LeftButton);
        QTRY_COMPARE(accepted.count(), 1);
        QCOMPARE(connections.load(), 2);
        QCOMPARE(window->findChild<QPlainTextEdit *>("logs")->toPlainText().count("C++ 执行器已就绪"), 1);
        QTest::mouseClick(start, Qt::LeftButton);
        QTRY_VERIFY(!start->property("deviceBusy").toBool());
        QVERIFY(!start->property("devicesRunning").toBool());
    }
    void deviceStartIsInItsFixedHeader() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY(card(*window, "DailyTask2"));
        QList<QPushButton *> controls;
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool())
                controls.append(button);
        QCOMPARE(controls.size(), 1);
        auto nav = window->findChild<QListWidget *>("navigation");
        auto navigationToggle=window->findChild<QToolButton *>("navigationToggle");
        QVERIFY(navigationToggle); navigationToggle->click();
        QCOMPARE(nav->item(1)->data(Qt::UserRole).toString(), QString("dualpc"));
        QCOMPARE(nav->item(2)->data(Qt::UserRole).toString(), QString("capture"));
        navigate(*window, "dualpc");
        QCOMPARE(nav->currentRow(), 1);
        QVERIFY(controls[0]->isVisible());
        QVERIFY(controls[0]->isEnabled());
        auto editor = window->findChild<QWidget *>("deviceSettings");
        QVERIFY(editor);
        QVERIFY(!editor->isAncestorOf(controls[0]));
        QVERIFY(controls[0]->mapTo(window.get(), QPoint{}).y() < 140);
        QVERIFY(controls[0]->mapTo(window.get(), QPoint{}).x() > window->width() / 2);
        navigate(*window, "capture");
        QVERIFY(!controls[0]->isVisible());
        navigate(*window, "dualpc");
        auto debug = dynamic_cast<classic::ExpandCard *>(window->findChild<QFrame *>("deviceDiagnostics"));
        QVERIFY(debug);
        QVERIFY(!debug->body()->isVisible());
        auto preview = window->findChild<QPushButton *>("previewConnection");
        QVERIFY(preview);
        QCOMPARE(preview->text(), QString("仅连接预览"));
        QVERIFY(!preview->isVisible());
    }
    void taskPauseAndStopKeepDevicesUntilDevicePageStopsThem() {
        QTemporaryDir data;
        auto preferences = profile(data);
        for (auto value : preferences.catalog()["tasks"].toArray()) {
            const auto task = value.toObject();
            if (task["trigger"].toBool()) preferences.set(task["id"].toString(), "_enabled", false);
        }
        const auto id = runtime::scriptManage(root, data.path(),
            {{"op", "create"}, {"name", "TaskLifecycle"}})["selected"].toString();
        runtime::scriptManage(root, data.path(), {{"op", "save"}, {"script", id}, {"code",
            "from ok import BaseTask\nclass TaskLifecycle(BaseTask):\n    def run(self):\n"
            "        self.send_key_down('w')\n        self.mouse_down()\n"
            "        while True: self.sleep(.05)\n"}});
        Backend *connectedBackend = nullptr;
        int connections = 0;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            backend.start(config, true);
            connectedBackend = &backend;
            ++connections;
        });
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, id), 15000);
        auto daily = card(*window, id);
        QPushButton *run = nullptr, *pauseTask = nullptr, *stopTask = nullptr, *main = nullptr;
        for (auto button : daily->findChildren<QPushButton *>()) {
            if (button->text() == "开始")
                run = button;
            if (button->text() == "暂停")
                pauseTask = button;
            if (button->property("taskActionRole") == "stop")
                stopTask = button;
        }
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool())
                main = button;
        QVERIFY(run && pauseTask && stopTask && main);
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        connect(window.get(), &Window::startupFailed, window.get(), [](const QString &error) { qWarning() << error; });
        QTRY_VERIFY(run->isEnabled());
        run->click();
        QTRY_COMPARE(accepted.count(), 1);
        QVERIFY(connectedBackend);
        QVERIFY(connectedBackend->snapshot()["running"].toBool());
        QCOMPARE(main->text(), QString("停止"));
        QTRY_VERIFY_WITH_TIMEOUT(connectedBackend->snapshot()["box"].toObject()["keys"].toArray().contains(26), 15000);
        pauseTask->click();
        QVERIFY(connectedBackend->snapshot()["running"].toBool());
        QTRY_VERIFY_WITH_TIMEOUT(connectedBackend->snapshot()["armed"].toBool() &&
            connectedBackend->snapshot()["box"].toObject()["keys"].toArray().isEmpty(), 10000);
        run->click();
        QTRY_COMPARE(accepted.count(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(connectedBackend->snapshot()["box"].toObject()["keys"].toArray().contains(26), 15000);
        stopTask->click();
        QTRY_VERIFY_WITH_TIMEOUT(connectedBackend->snapshot()["armed"].toBool() &&
            connectedBackend->snapshot()["box"].toObject()["keys"].toArray().isEmpty(), 10000);
        const auto stopped = connectedBackend->snapshot();
        QVERIFY(stopped["running"].toBool());
        QVERIFY(stopped["capture_connected"].toBool());
        QVERIFY(stopped["box"].toObject()["connected"].toBool());
        QVERIFY(stopped["armed"].toBool());
        QVERIFY(stopped["box"].toObject()["keys"].toArray().isEmpty());
        QTRY_VERIFY(connectedBackend->latestFrame());
        const auto sequence = connectedBackend->latestFrame()->sequence;
        QTRY_VERIFY(connectedBackend->latestFrame()->sequence > sequence);
        QVERIFY(window->findChild<QPushButton *>("boxTest")->isEnabled());
        QCOMPARE(main->text(), QString("停止"));
        run->click();
        QTRY_COMPARE(accepted.count(), 3);
        QCOMPARE(connections, 1);
        navigate(*window, "dualpc");
        QVERIFY(main->isEnabled());
        QCOMPARE(main->text(), QString("停止"));
        QTest::mouseClick(main, Qt::LeftButton);
        QTRY_VERIFY(!main->property("deviceBusy").toBool());
        QVERIFY(!main->property("devicesRunning").toBool());
        const auto state = connectedBackend->snapshot();
        QVERIFY(!state["running"].toBool());
        QVERIFY(!state["capture_connected"].toBool());
        QVERIFY(!state["box"].toObject()["connected"].toBool());
        QVERIFY(!state["armed"].toBool());
        QCOMPARE(main->text(), QString("开始(F9)"));
    }
    void taskCancellationDuringConnectionKeepsTheConnectionWithoutStartingLate() {
        QTemporaryDir data;
        auto preferences = profile(data);
        for (auto value : preferences.catalog()["tasks"].toArray()) {
            const auto task = value.toObject();
            if (task["trigger"].toBool()) preferences.set(task["id"].toString(), "_enabled", false);
        }
        std::atomic<int> connections{0};
        std::atomic<bool> release{false};
        Backend *connected = nullptr;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            ++connections;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!release && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            backend.start(config, true);
            connected = &backend;
        });
        QTRY_VERIFY(card(*window, "DailyTask2"));
        auto daily = card(*window, "DailyTask2");
        QPushButton *run = nullptr;
        for (auto button : daily->findChildren<QPushButton *>())
            if (button->property("taskActionRole") == "run") run = button;
        QPushButton *main = nullptr;
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool()) main = button;
        QVERIFY(run && main);
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        run->click();
        QTRY_COMPARE(connections.load(), 1);
        QCOMPARE(run->text(), QString("取消启动"));
        QElapsedTimer cancellation;
        cancellation.start();
        run->click();
        QVERIFY(cancellation.elapsed() < 500);
        QVERIFY(main->property("startupPending").toBool());
        release = true;
        QTRY_VERIFY(!main->property("deviceBusy").toBool());
        QVERIFY(connected);
        QVERIFY(connected->snapshot()["running"].toBool());
        QVERIFY(connected->snapshot()["capture_connected"].toBool());
        QVERIFY(connected->snapshot()["box"].toObject()["connected"].toBool());
        QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 15000);
        QCOMPARE(accepted.at(0).at(0).toString(), QString{});
        QTRY_VERIFY_WITH_TIMEOUT(connected->snapshot()["armed"].toBool(), 10000);
        run->click();
        QTRY_COMPARE(accepted.count(), 2);
        QCOMPARE(connections.load(), 1);
        main->click();
        QTRY_VERIFY(!main->property("deviceBusy").toBool());
        QVERIFY(!connected->snapshot()["running"].toBool());
    }
    void failedConnectionDoesNotAcceptOrSilentlyRetryTheTask() {
        QTemporaryDir data;
        std::atomic<int> connections{0};
        auto window = create(data, [&](Backend &, const Config &) {
            ++connections;
            throw std::runtime_error("offline connection failure");
        });
        QPushButton *start = nullptr;
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool())
                start = button;
        QVERIFY(start);
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        QSignalSpy failed(window.get(), &Window::startupFailed);
        start->click();
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(!start->property("startupPending").toBool());
        QCOMPARE(accepted.count(), 0);
        QCOMPARE(connections.load(), 1);
    }
    void unattendedFirstFrameFailureRecordsResultAndCloses() {
        QTemporaryDir data;
        std::atomic<int> connections{0};
        auto window = create(data, [&](Backend &, const Config &) {
            ++connections;
            throw std::runtime_error("offline first-frame timeout");
        });
        QSignalSpy exited(window.get(), &Window::exitAccepted);
        window->startUnattendedTask("DailyTask2", 60);
        QTRY_COMPARE(exited.count(), 1);
        QCOMPARE(connections.load(), 1);
        QCOMPARE(window->unattendedExitCode(), 1);
        QVERIFY(!window->findChild<QDialog *>("runtimeErrorDialog"));
        const auto result = readJson(data.path() + "/native-last-run.json");
        QCOMPARE(result["task"].toString(), QString("DailyTask2"));
        QCOMPARE(result["success"], QJsonValue(false));
        QCOMPARE(result["error"].toString(), QString("offline first-frame timeout"));
        QVERIFY(QFile::exists(result["diagnostic_report"].toString()));
    }
    void unattendedTaskTimeoutRecordsEngineResultAndCloses() {
        QTemporaryDir data;
        Backend *connected = nullptr;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            backend.start(config, true);
            connected = &backend;
        });
        QSignalSpy exited(window.get(), &Window::exitAccepted);
        window->startUnattendedTask("DailyTask2", .05);
        QTRY_COMPARE_WITH_TIMEOUT(exited.count(), 1, 15000);
        QCOMPARE(window->unattendedExitCode(), 1);
        QVERIFY(!window->findChild<QDialog *>("runtimeErrorDialog"));
        QVERIFY(connected);
        QVERIFY(!connected->snapshot()["armed"].toBool());
        QTRY_VERIFY(QFile::exists(data.path() + "/native-last-run.json"));
        const auto result = readJson(data.path() + "/native-last-run.json");
        QCOMPARE(result["task"].toString(), QString("DailyTask2"));
        QCOMPARE(result["success"], QJsonValue(false));
        QVERIFY(result["error"].toString().contains("最长运行时间"));
        QVERIFY(QFile::exists(result["diagnostic_report"].toString()));
    }
    void scheduledRequestUsesTheCancellableStartupPipelineBeforeEngineReady() {
        QTemporaryDir data;
        int connections = 0;
        auto window = create(data, [&](Backend &backend, const Config &config) {
            ++connections;
            backend.start(config, true);
        });
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        QVERIFY(!window->scheduledStart("AutoCombatTask", false, 0));
        QVERIFY(!window->scheduledStart("missing-task", false, 0));
        QVERIFY(window->scheduledStart("DailyTask2", false, 3600));
        QVERIFY(!window->scheduledStart("DailyTask", false, 0));
        QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 10000);
        QCOMPARE(accepted[0][0].toString(), QString("DailyTask2"));
        QCOMPARE(connections, 1);
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool())
                button->click();
    }
    void schedulePageShowsAnHonestEmptyState() {
        QTemporaryDir data;
        auto window=create(data);
        navigate(*window,"schedule");
        auto empty=window->findChild<QLabel *>("scheduleEmpty");
        auto count=window->findChild<QLabel *>("scheduleCount");
        auto table=window->findChild<QTableWidget *>("scheduleTable");
        QVERIFY(empty && count && table);
        QVERIFY(empty->isVisible()); QVERIFY(table->isHidden());
        QVERIFY(count->text().contains("0"));
        QVERIFY(empty->text().contains("没有定时任务"));
    }
    void scheduleCreateAndModifyUseOneFormAndRetainOriginalValues() {
        QTemporaryDir data;
        runtime::Scheduler fixture(QCoreApplication::applicationFilePath(), root, data.path(), "S-1-5-21-123",
                                   [](const QStringList &) { return QByteArray{}; });
        QJsonObject spec{{"task", "DailyTask2"}, {"label", "每日任务"}, {"start", "2035-01-02T09:30:00"},
                         {"kind", "Hours"},      {"interval", 500},     {"limit_hours", 3},
                         {"exit_after", false}};
        const auto name = fixture.add(spec);
        fixture.setEnabled(name, false);
        auto window = create(data);
        QTRY_VERIFY(card(*window, "DailyTask2"));
        navigate(*window, "schedule");
        QVERIFY(window->findChild<QTableWidget *>("scheduleTable")->isVisible());
        QVERIFY(window->findChild<QLabel *>("scheduleEmpty")->isHidden());
        QVERIFY(window->findChild<QLabel *>("scheduleCount")->text().contains("1"));
        const auto pageArtifacts=qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if(!pageArtifacts.isEmpty()) QVERIFY(window->grab().save(pageArtifacts+"/schedule-filled.png"));
        auto modify = window->findChild<QPushButton *>("scheduleModify");
        QVERIFY(modify);
        bool retained = false;
        QTimer::singleShot(60, [&] {
            if (auto dialog = window->findChild<QDialog *>("scheduleEditor")) {
                retained = dialog->findChild<QComboBox *>("scheduleTask")->currentData() == "DailyTask2" &&
                           !dialog->findChild<QComboBox *>("scheduleTask")->isEnabled() &&
                           dialog->findChild<QComboBox *>("scheduleKind")->currentData() == "Hours" &&
                           dialog->findChild<QSpinBox *>("scheduleInterval")->value() == 500 &&
                           dialog->findChild<QSpinBox *>("scheduleLimit")->value() == 3 &&
                           !dialog->findChild<QCheckBox *>("scheduleExit")->isChecked();
                const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
                if (!artifacts.isEmpty())
                    dialog->grab().save(artifacts + "/schedule-modify.png");
                dialog->reject();
            }
        });
        modify->click();
        QVERIFY(retained);
        bool singleForm = false;
        QTimer::singleShot(60, [&] {
            if (auto dialog = window->findChild<QDialog *>("scheduleEditor")) {
                singleForm = dialog->findChild<QComboBox *>("scheduleTask")->count() > 0 &&
                             dialog->findChild<QComboBox *>("scheduleTask")->isEnabled() &&
                             dialog->findChild<QPushButton *>("scheduleSave")->text() == "创建" &&
                             dialog->findChildren<QListWidget *>().isEmpty();
                auto time = dialog->findChild<QTimeEdit *>("scheduleTime");
                time->setFocus();
                time->setSelectedSection(QDateTimeEdit::MinuteSection);
                QTest::keyClicks(time, "45");
                QTest::keyClick(time, Qt::Key_Enter);
                singleForm &= dialog->isVisible();
                auto start = dynamic_cast<classic::DateTimeEditor *>(dialog->findChild<QWidget *>("scheduleStart"));
                auto section = start->parentWidget();
                singleForm &= section->rect().contains(start->geometry()) && start->height() >= start->minimumSizeHint().height();
                singleForm &= dialog->findChildren<QCalendarWidget *>().isEmpty();
                const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
                if (!artifacts.isEmpty())
                    dialog->grab().save(artifacts + "/schedule-create.png");
                dialog->reject();
            }
        });
        window->findChild<QPushButton *>("scheduleCreate")->click();
        QVERIFY(singleForm);
        QCOMPARE(fixture.list().size(), 1);
        QVERIFY(!fixture.list()[0].toObject()["enabled"].toBool());
    }
    void taskSearchKeepsTheExpandedCardAndItsSavedConfiguration() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY(card(*window, "DailyTask2"));
        navigate(*window, "tasks");
        auto daily = card(*window, "DailyTask2");
        auto nest = card(*window, "NightmareNestTask");
        auto search = window->findChild<QLineEdit *>("taskSearch");
        auto empty = window->findChild<QLabel *>("tasksEmpty");
        QVERIFY(daily && nest && search && empty);
        daily->setExpanded(true);
        auto number = daily->findChild<QSpinBox *>("field-Daily Stamina Cube Limit");
        number->setValue(3);
        QMetaObject::invokeMethod(number, "editingFinished", Qt::DirectConnection);
        QTRY_COMPARE(profile(data).value("DailyTask2", "Daily Stamina Cube Limit").toInt(), 3);
        search->setText("噩梦巢穴任务");
        QVERIFY(daily->isHidden());
        QVERIFY(!nest->isHidden());
        QVERIFY(daily->expanded());
        QVERIFY(empty->isHidden());
        search->setText("目标 Boss 序号");
        QVERIFY(!card(*window, "FarmEchoTask2")->isHidden());
        search->setText("there-is-no-such-task");
        QVERIFY(!empty->isHidden());
        search->clear();
        QCOMPARE(card(*window, "DailyTask2"), daily);
        QVERIFY(!daily->isHidden() && daily->expanded());
        QCOMPARE(daily->findChild<QSpinBox *>("field-Daily Stamina Cube Limit")->value(), 3);
        QVERIFY(empty->isHidden());
    }
    void taskCardStartsItsOwnTaskAfterConnectingAndSlidersPersistBothWays() {
        QTemporaryDir data;
        std::atomic<int> connections{0};
        std::atomic<bool> connected{false};
        auto window = create(data, [&](Backend &backend, const Config &config) {
            ++connections;
            backend.start(config, true);
            connected = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "DailyTask2"), 5000);
        navigate(*window, "tasks");
        auto daily = card(*window, "DailyTask2");
        QFrame *statusPanel = nullptr;
        for (auto panel : window->findChildren<QFrame *>("taskRunPanel"))
            if (panel->isVisible()) statusPanel = panel;
        QVERIFY(statusPanel);
        const auto idleHeight=statusPanel->height();
        QVERIFY(statusPanel->findChild<QProgressBar *>("executionProgress"));
        QVERIFY(statusPanel->findChild<QLabel *>("taskInfoTitle")->text().contains("待机"));
        daily->setExpanded(true);
        auto slider = daily->findChild<QSlider *>("field-Daily Stamina Cube Limit-slider");
        QVERIFY(slider);
        slider->setValue(2);
        QTRY_COMPARE(profile(data).value("DailyTask2", "Daily Stamina Cube Limit").toInt(), 2);
        QTest::qWait(10);
        auto number = daily->findChild<QSpinBox *>("field-Daily Stamina Cube Limit");
        QVERIFY(number);
        number->setValue(3);
        QMetaObject::invokeMethod(number, "editingFinished", Qt::DirectConnection);
        QTRY_COMPARE(profile(data).value("DailyTask2", "Daily Stamina Cube Limit").toInt(), 3);
        QTest::qWait(10);
        QCOMPARE(daily->findChild<QSlider *>("field-Daily Stamina Cube Limit-slider")->value(), 3);
        QSignalSpy accepted(window.get(), &Window::taskStartAccepted);
        QPushButton *run = nullptr, *homeStart = nullptr;
        for (auto button : daily->findChildren<QPushButton *>())
            if (button->text() == "开始")
                run = button;
        for (auto button : window->findChildren<QPushButton *>())
            if (button->property("automationControl").toBool())
                homeStart = button;
        QVERIFY(run);
        QVERIFY(homeStart);
        QCOMPARE(run->size(), QSize(76, 32));
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window->grab().save(artifacts + "/tasks-expanded.png");
        const auto taskPosition = daily->mapTo(window.get(), QPoint{});
        run->click();
        QCOMPARE(run->text(), QString("取消启动"));
        QVERIFY(run->width() >= run->fontMetrics().horizontalAdvance(run->text()) + run->iconSize().width() + 16);
        QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 10000);
        QCOMPARE(accepted[0][0].toString(), QString("DailyTask2"));
        QVERIFY(connected.load());
        QCOMPARE(connections.load(), 1);
        QTRY_VERIFY(statusPanel->findChild<QLabel *>("taskInfoTitle")->text().contains("正在运行"));
        QCOMPARE(daily->mapTo(window.get(), QPoint{}), taskPosition);
        QCOMPARE(statusPanel->height(), idleHeight);
        daily->setExpanded(false);
        QTest::qWait(40);
        if (!artifacts.isEmpty()) window->grab().save(artifacts + "/tasks-running.png");
        homeStart->click();
        QTRY_VERIFY(statusPanel->findChild<QLabel *>("taskInfoTitle")->text().contains("已停止"));
        QVERIFY(statusPanel->isVisible());
        QCOMPARE(daily->mapTo(window.get(), QPoint{}), taskPosition);
        QCOMPARE(statusPanel->height(), idleHeight);
    }
    void deviceSourceSelectionsShowOnlyTheRelevantForms() {
        try {
        QTemporaryDir data;int connections=0;
        auto window=create(data,[&](Backend &,const Config &){++connections;});
        navigate(*window, "dualpc");
        auto captureCard=window->findChild<QWidget *>("deviceCaptureCard");
        auto inputCard=window->findChild<QWidget *>("deviceInputCard");
        QVERIFY(captureCard && inputCard);
        window->resize(1440,900);
        QTRY_VERIFY(inputCard->x()>captureCard->x());
        window->resize(850,900);
        QTRY_VERIFY(inputCard->y()>captureCard->y());
        window->resize(1440,900);
        QTRY_VERIFY(inputCard->x()>captureCard->x());
        auto protocols=window->findChild<QComboBox *>("boxProtocol");
        auto boxForms=window->findChild<QStackedWidget *>("boxConnectionForms");
        QVERIFY(protocols && boxForms);QCOMPARE(protocols->count(),2);
        for(int i=0;i<2;++i){protocols->setCurrentIndex(i);QCOMPARE(boxForms->currentIndex(),i);}
        auto capture=window->findChild<QComboBox *>("captureSource");
        auto forms=window->findChild<QStackedWidget *>("captureSourceForms");
        QVERIFY(capture && forms);QCOMPARE(capture->count(),4);QCOMPARE(forms->count(),4);
        QCOMPARE(capture->itemData(0).toString(),QString("card"));
        QCOMPARE(capture->itemData(1).toString(),QString("DXGI_LOCAL"));
        QCOMPARE(capture->itemData(2).toString(),QString("DXGI_REMOTE"));
        QCOMPARE(capture->findData("WIN32"),-1);
        QVERIFY(!window->findChild<QComboBox *>("desktopRecognitionMode"));
        auto fps=window->findChild<QComboBox *>("dxgiCaptureFps");
        QVERIFY(fps && fps->isEditable());
        capture->setCurrentIndex(1);
        QCOMPARE(capture->currentText(), QString("原版单机"));
        QCOMPARE(forms->currentIndex(), 3);
        QVERIFY(protocols->isHidden() && !fps->isVisible());
        const auto originalCapture = window->findChild<QComboBox *>("originalCapture");
        const auto originalInput = window->findChild<QComboBox *>("originalInput");
        QVERIFY(originalCapture && originalCapture->isVisible());
        QVERIFY(originalInput && originalInput->isVisible());
        QCOMPARE(originalCapture->currentData().toString(), QString("WGC"));
        QCOMPARE(originalInput->currentData().toString(), QString("PostMessage"));
        originalCapture->setCurrentIndex(originalCapture->findData("WGC_HDR"));
        originalInput->setCurrentIndex(originalInput->findData("Pynput"));
        const auto saved = [&] {
            const auto path = data.filePath("native-device-settings.json");
            return Config{QFile::exists(path) ? readJson(path)["config"].toObject() : QJsonObject{}};
        };
        QTRY_COMPARE(saved().s("original_pc.capture"), QString("WGC_HDR"));
        QTRY_COMPARE(saved().s("original_pc.input"), QString("Pynput"));
        capture->setCurrentIndex(2);
        QCOMPARE(forms->currentIndex(), 1);
        QVERIFY(!originalInput->isVisible() && protocols->isVisible());
        fps->setCurrentText("90");
        QTRY_COMPARE(saved().s("capture.recognition_mode"), QString("remote"));
        QTRY_COMPARE(saved().n("capture.local_fps"), 90);
        QCOMPARE(saved().s("original_pc.capture"), QString("WGC_HDR"));
        auto target=window->findChild<QComboBox *>("localCaptureTarget");
        auto body=window->findChild<QWidget *>("dxgiTargetSettings");
        auto advanced=body ? body->parentWidget()->parentWidget()->findChild<QPushButton *>("disclosure",Qt::FindDirectChildrenOnly) : nullptr;
        QVERIFY(target && advanced);QVERIFY(!target->isVisible());advanced->click();QVERIFY(target->isVisible());
        auto inputTarget=window->findChild<QComboBox *>("localInputTarget");
        auto inputBody=window->findChild<QWidget *>("sendInputAdvanced");
        auto inputAdvanced=inputBody ? inputBody->parentWidget()->findChild<QPushButton *>("disclosure",Qt::FindDirectChildrenOnly) : nullptr;
        QVERIFY(inputTarget && inputAdvanced);inputAdvanced->click();
        inputTarget->addItem("test",QVariantMap{{"kind","window"},{"title","test"}});inputTarget->setCurrentIndex(inputTarget->count()-1);
        QTRY_VERIFY(readJson(data.path()+"/native-device-settings.json")["config"].toObject()["kmbox"].toObject()["target_enabled"].toBool());
        inputTarget->setCurrentIndex(0);
        QTRY_VERIFY(!readJson(data.path()+"/native-device-settings.json")["config"].toObject()["kmbox"].toObject()["target_enabled"].toBool());
        QCOMPARE(connections,0);
        } catch(const std::exception &error) { QFAIL(error.what()); }
    }

    void completePortraitAssetsCoverEveryBuiltInCharacter() {
        const auto manifest = readJson(root + "/native/resources/portraits/manifest.json");
        QSet<QString> classes;
        for (auto value : manifest["portraits"].toArray()) {
            const auto entry = value.toObject();
            const auto id = entry["class"].toString();
            QCOMPARE(entry["file"].toString(), id + ".png");
            QCOMPARE(entry["crop"].toString(), QString("none"));
            QFile file(root + "/native/resources/portraits/" + entry["file"].toString());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto bytes = file.readAll();
            QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())
                         .toUpper(),
                     entry["sha256"].toString());
            const auto image = QImage::fromData(bytes);
            QVERIFY2(!image.isNull() && image.width() >= 80 && image.height() >= 80, qPrintable(id));
            classes.insert(id);
        }
        const auto characters = readJson(root + "/native/resources/characters.json")["characters"].toArray();
        QCOMPARE(classes.size(), characters.size());
        for (auto value : characters)
            QVERIFY(classes.contains(value.toObject()["class"].toString()));
    }
    void portraitKeepsAllFourCornersForWideAndTallImagesAtDifferentDpi() {
        for (const QSize sourceSize : {QSize(200, 100), QSize(100, 200)})
            for (int dpi : {1, 2}) {
                QPixmap source(sourceSize);
                source.fill(Qt::white);
                QPainter markers(&source);
                markers.fillRect(0, 0, 20, 20, Qt::red);
                markers.fillRect(source.width() - 20, 0, 20, 20, Qt::green);
                markers.fillRect(0, source.height() - 20, 20, 20, Qt::blue);
                markers.fillRect(source.width() - 20, source.height() - 20, 20, 20, Qt::yellow);
                markers.end();
                classic::AspectImageLabel label;
                label.setFixedSize(52, 52);
                label.setContentsMargins(2, 2, 2, 2);
                label.setPixmap(source);
                QImage output(52 * dpi, 52 * dpi, QImage::Format_ARGB32_Premultiplied);
                output.setDevicePixelRatio(dpi);
                output.fill(Qt::transparent);
                label.render(&output);
                QSizeF size(sourceSize);
                size.scale(QSizeF(48, 48), Qt::KeepAspectRatio);
                const QRectF target((52 - size.width()) / 2, (52 - size.height()) / 2, size.width(),
                                    size.height());
                const auto sample = [&](qreal x, qreal y) {
                    return output.pixelColor(qRound(x * dpi), qRound(y * dpi));
                };
                QCOMPARE(sample(target.left() + 2, target.top() + 2), QColor(Qt::red));
                QCOMPARE(sample(target.right() - 2, target.top() + 2), QColor(Qt::green));
                QCOMPARE(sample(target.left() + 2, target.bottom() - 2), QColor(Qt::blue));
                QCOMPARE(sample(target.right() - 2, target.bottom() - 2), QColor(Qt::yellow));
            }
    }
    void expandedNavigationAndInlineCardsRemainAvailable() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "AutoCombatTask"), 5000);
        auto nav = window->findChild<QListWidget *>("navigation");
        auto toggle = window->findChild<QToolButton *>("navigationToggle");
        QVERIFY(toggle);
        toggle->click();
        QCOMPARE(nav->item(0)->text(), QString("首页"));
        QCOMPARE(nav->item(1)->text(), QString("双机设置"));
        QCOMPARE(nav->item(2)->text(), QString("截图"));
        QCOMPARE(nav->item(3)->text(), QString("实时触发"));
        QCOMPARE(nav->item(4)->text(), QString("任务"));
        auto bottom = window->findChild<QListWidget *>("bottomNavigation");
        QVERIFY(bottom);
        QCOMPARE(bottom->count(), 3);
        QCOMPARE(bottom->item(0)->text(), QString("通知"));
        QCOMPARE(bottom->item(1)->text(), QString("设置"));
        QCOMPARE(bottom->item(2)->text(), QString("关于"));
        navigate(*window, "tasks");
        auto daily = card(*window, "DailyTask2");
        QVERIFY(daily);
        QVERIFY(!daily->expanded());
        QVERIFY(daily->property("originalTitle").toString().startsWith("⭐"));
        for (auto frame : window->findChildren<QFrame *>())
            if (frame->objectName().startsWith("task-") &&
                !frame->property("originalTitle").toString().front().isLetterOrNumber()) {
                auto symbol = frame->findChild<QLabel *>("taskSymbol");
                QVERIFY2(symbol && !symbol->pixmap().isNull(), qPrintable(frame->objectName()));
            }
        daily->setExpanded(true);
        QVERIFY(daily->body()->isVisible());
        QVERIFY(daily->body()->findChild<QSpinBox *>("field-Tacet Suppression Count"));
        int startButtons = 0;
        for (auto button : daily->findChildren<QPushButton *>())
            if (button->text() == "开始")
                ++startButtons;
        QCOMPARE(startButtons, 1);
        navigate(*window, "triggers");
        QVERIFY(card(*window, "AutoCombatTask")->isVisible());
        navigate(*window, "Game Hotkey");
        QVERIFY(window->findChild<QWidget *>("Game Hotkey")->isVisible());
    }
    void characterPageRestoresPortraitAndKeepsEditingBehindTheNativeStore() {
        QTemporaryDir data;
        writeJson(data.path() + "/configs-dualpc/custom_teams/Aemeath__Linnai__Mornye/team.json",
                  {{"name", "test"},
                   {"team", QJsonArray{"Aemeath", "Linnai", "Mornye"}},
                   {"code_mode", "builtin"}});
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "AutoCombatTask"), 5000);
        navigate(*window, "characters");
        auto image = window->findChild<QLabel *>("characterPortrait");
        QVERIFY(image);
        QVERIFY(!image->pixmap().isNull());
        QVERIFY(window->findChild<QPlainTextEdit *>("codeEditor"));
        auto teams = window->findChild<QListWidget *>("teamList");
        QCOMPARE(teams->count(), 1);
        QVERIFY(teams->item(0)->text().contains("爱弥斯"));
        QVERIFY(!QFile::exists(data.path() + "/native-last-run.json"));
    }
    void changingOneCardPersistsWithoutCollapsingOrLosingTriggerState() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "AutoCombatTask"), 5000);
        navigate(*window, "triggers");
        auto combat = card(*window, "AutoCombatTask");
        combat->setExpanded(true);
        auto toggle = combat->body()->findChild<QAbstractButton *>("field-Use Liberation");
        QVERIFY(toggle);
        const bool initial = profile(data).value("AutoCombatTask", "Use Liberation").toBool();
        toggle->click();
        QCOMPARE(profile(data).value("AutoCombatTask", "Use Liberation").toBool(), !initial);
        QCOMPARE(card(*window, "AutoCombatTask"), combat);
        QVERIFY(combat->expanded());
        QAbstractButton *enable = nullptr;
        for (auto button : combat->findChildren<QAbstractButton *>())
            if (button->accessibleName().startsWith("启用"))
                enable = button;
        QVERIFY(enable);
        const bool enabled = enable->isChecked();
        enable->click();
        QCOMPARE(profile(data).value("AutoCombatTask", "_enabled").toBool(), !enabled);
        navigate(*window, "Task Recovery");
        auto spin = window->findChild<QSpinBox *>("field-Recovery Retry Limit");
        QVERIFY(spin);
        spin->setValue(4);
        QMetaObject::invokeMethod(spin, "editingFinished", Qt::DirectConnection);
        QCOMPARE(profile(data).value("Task Recovery", "Recovery Retry Limit").toInt(), 4);
        QCOMPARE(profile(data).value("AutoCombatTask", "_enabled").toBool(), !enabled);
        QVERIFY(combat->expanded());
    }
    void characterSelectorUsesTeamMembersAndShowsTheirActualBuiltinCode() {
        QTemporaryDir data;
        writeJson(data.path() + "/configs-dualpc/custom_teams/Cartethyia__Chisa__Ciaccona/team.json",
                  {{"team", QJsonArray{"Cartethyia", "Chisa", "Ciaccona"}}, {"code_mode", "builtin"}});
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "AutoCombatTask"), 5000);
        navigate(*window, "characters");
        auto member = window->findChild<QComboBox *>("characterMember");
        auto source = window->findChild<QComboBox *>("characterSource");
        auto code = window->findChild<QPlainTextEdit *>("codeEditor");
        auto portrait = window->findChild<QLabel *>("characterPortrait");
        QVERIFY(member && source && code && portrait);
        QCOMPARE(member->count(), 3);
        for (const auto &id : QStringList{"Cartethyia", "Chisa", "Ciaccona"}) {
            const auto index = member->findData(id);
            QVERIFY(index >= 0);
            member->setCurrentIndex(index);
            QTRY_VERIFY(code->toPlainText().contains("class " + id + " final"));
            QVERIFY(code->isReadOnly());
            QCOMPARE(portrait->toolTip(), member->currentText());
            QVERIFY(!portrait->pixmap().isNull());
            QVERIFY(!member->currentText().contains(".cpp"));
            QVERIFY(source->count() >= 3);
        }
        QVERIFY(!QFile::exists(data.path() + "/native-last-run.json"));
    }
    void importedFilesDoNotChangePortraitAndDraftsStayWithTheirOriginalTeam() {
        const auto manifestPath = root + "/native/personal/manifests/aemeath.json";
        if (!QFile::exists(manifestPath))
            QSKIP("Ordinary source package intentionally excludes personal modules");
        QTemporaryDir data;
        const auto manifest = readJson(manifestPath);
        const auto first = data.path() + "/configs-dualpc/custom_teams/Aemeath__Linnai__Mornye";
        const auto second = data.path() + "/configs-dualpc/custom_teams/Cartethyia__Chisa__Ciaccona";
        writeJson(first + "/team.json", {{"team", manifest["team"]}, {"code_mode", "import"}});
        writeJson(first + "/native-source.json",
                  {{"id", manifest["id"]}, {"original_sources", manifest["original_sources"]}});
        writeJson(second + "/team.json",
                  {{"team", QJsonArray{"Cartethyia", "Chisa", "Ciaccona"}}, {"code_mode", "builtin"}});
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "AutoCombatTask"), 5000);
        navigate(*window, "characters");
        auto members = window->findChild<QComboBox *>("characterMember");
        auto sources = window->findChild<QComboBox *>("characterSource");
        auto views = window->findChild<QComboBox *>("characterCodeView");
        auto code = window->findChild<QPlainTextEdit *>("codeEditor");
        auto portrait = window->findChild<QLabel *>("characterPortrait");
        auto teams = window->findChild<QListWidget *>("teamList");
        QVERIFY(members && sources && views && code && portrait && teams);
        QCOMPARE(members->count(), 3);
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) window->grab().save(artifacts + "/character-team-avatars.png");
        members->setCurrentIndex(members->findData("Linnai"));
        QTRY_COMPARE(portrait->toolTip(), QString("琳奈"));
        const auto parameters = sources->findData("generated/Aemeath__Linnai__Mornye_Mornye.hpp");
        QVERIFY(parameters >= 0);
        sources->setCurrentIndex(parameters);
        QMetaObject::invokeMethod(sources, "activated", Qt::DirectConnection, Q_ARG(int, parameters));
        QCOMPARE(portrait->toolTip(), QString("琳奈"));
        QVERIFY(code->toPlainText().contains("Aemeath__Linnai__Mornye_Mornye"));
        const auto modeButton = [&]() -> QPushButton * {
            for (auto button : window->findChildren<QPushButton *>())
                if (button->text() == "切换为内置代码" || button->text() == "切换为导入代码")
                    return button;
            return nullptr;
        };
        QVERIFY(modeButton());
        modeButton()->click();
        QTRY_VERIFY(code->toPlainText().contains("class Linnai final"));
        QVERIFY(code->isReadOnly());
        QCOMPARE(views->count(), 2);
        views->setCurrentIndex(views->findData("import"));
        QMetaObject::invokeMethod(views, "activated", Qt::DirectConnection,
                                  Q_ARG(int, views->currentIndex()));
        QVERIFY(code->toPlainText().contains("class AemeathTeam"));
        QVERIFY(code->isReadOnly());
        QCOMPARE(readJson(first + "/team.json")["code_mode"].toString(), QString("builtin"));
        views->setCurrentIndex(views->findData("active"));
        QMetaObject::invokeMethod(views, "activated", Qt::DirectConnection,
                                  Q_ARG(int, views->currentIndex()));
        modeButton()->click();
        QTRY_VERIFY(!code->isReadOnly());
        QCOMPARE(sources->currentData().toString(), QString("aemeath.cpp"));
        code->setPlainText("// draft bound to the original team and source");
        code->document()->setModified(true);
        QTimer::singleShot(0, [] {
            if (auto dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                dialog->button(QMessageBox::Save)->click();
        });
        int secondIndex = -1;
        for (int i = 0; i < teams->count(); ++i)
            if (teams->item(i)->data(Qt::UserRole).toJsonObject()["team"].toArray().contains("Chisa"))
                secondIndex = i;
        QVERIFY(secondIndex >= 0);
        teams->setCurrentRow(secondIndex);
        QTRY_VERIFY(code->isReadOnly());
        QFile draft(first + "/drafts/aemeath.cpp");
        QVERIFY(draft.open(QIODevice::ReadOnly));
        QCOMPARE(draft.readAll(), QByteArray("// draft bound to the original team and source"));
        QVERIFY(!QDir(second + "/drafts").exists());
        QVERIFY(!QFile::exists(data.path() + "/native-last-run.json"));
    }
    void wheelDoesNotEditAndResetOnlyChangesConfiguration() {
        QTemporaryDir data;
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "DailyTask2"), 5000);
        navigate(*window, "tasks");
        auto daily = card(*window, "DailyTask2");
        daily->setExpanded(true);
        auto spin = daily->findChild<QSpinBox *>("field-Tacet Suppression Count");
        QVERIFY(spin);
        const int original = spin->value();
        QWheelEvent wheel(QPointF(8, 8), QPointF(spin->mapToGlobal(QPoint(8, 8))), QPoint{}, QPoint(0, 120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(spin, &wheel);
        QCOMPARE(spin->value(), original);
        spin->setValue(original + 1);
        QMetaObject::invokeMethod(spin, "editingFinished", Qt::DirectConnection);
        QCOMPARE(profile(data).value("DailyTask2", "Tacet Suppression Count").toInt(), original + 1);
        QTest::qWait(1);
        auto reset = daily->findChildren<QPushButton *>();
        bool pressed = false;
        for (auto button : reset)
            if (button->text() == "重置配置" && button->isVisible()) {
                button->click();
                pressed = true;
                break;
            }
        QVERIFY(pressed);
        QCOMPARE(profile(data).value("DailyTask2", "Tacet Suppression Count").toInt(), original);
        QVERIFY(!QFile::exists(data.path() + "/native-last-run.json"));
    }
    void pythonWorkshopEditorShowsTheSelectedMemberAndSwitchesBackToNativeBuiltin() {
        if (!QFile::exists(root + "/workshop/bridge/workshop_worker.py"))
            QSKIP("Python SDK absent");
        QTemporaryDir data;
        const auto folder = data.path() + "/configs-dualpc/custom_teams/Baizhi__Mortefi__Verina";
        QDir().mkpath(folder);
        writeJson(folder + "/team.json",
                  {{"team", QJsonArray{"Baizhi", "Mortefi", "Verina"}}, {"code_mode", "import"}});
        for (const auto &name : QStringList{"Baizhi", "Mortefi", "Verina"}) {
            const auto text = "from src.char." + name + " import " + name + " as Native\nclass " + name +
                              "(Native):\n    pass\n";
            for (const auto &suffix : {".py", ".import.py"}) {
                QFile file(folder + '/' + name + suffix);
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write(text.toUtf8());
            }
        }
        auto window = create(data);
        QTRY_VERIFY_WITH_TIMEOUT(card(*window, "AutoCombatTask"), 5000);
        navigate(*window, "characters");
        auto members = window->findChild<QComboBox *>("characterMember");
        auto code = window->findChild<QPlainTextEdit *>("codeEditor");
        auto source = window->findChild<QComboBox *>("characterSource");
        QCOMPARE(members->count(), 3);
        for (int i = 0; i < 3; ++i) {
            members->setCurrentIndex(i);
            const auto name = members->currentData().toString();
            QTRY_VERIFY(code->toPlainText().contains("class " + name + "(Native)"));
            QVERIFY(!code->isReadOnly());
            QCOMPARE(source->currentData().toString(), name + ".py");
            QCOMPARE(code->document()->property("codeLanguage").toString(), QString("python"));
        }
        QVERIFY(QMetaObject::invokeMethod(window.get(), "handleEngineMessage", Qt::DirectConnection,
            Q_ARG(QJsonObject, (QJsonObject{{"event", "combat_info"}, {"data", QJsonObject{
                {"members", QJsonArray{QJsonObject{{"class", "Baizhi"}, {"current", true}}}},
                {"mode", "python"}}}}))));
        QPushButton *mode = nullptr;
        for (auto button : window->findChildren<QPushButton *>())
            if (button->text() == "切换为内置代码")
                mode = button;
        QVERIFY(mode);
        QElapsedTimer elapsed;
        elapsed.start();
        mode->click();
        QVERIFY2(elapsed.elapsed() < 250, "Switching code blocked the UI click handler");
        QVERIFY(!mode->isEnabled());
        QTRY_VERIFY(code->isReadOnly());
        QVERIFY(code->toPlainText().contains("class Verina final"));
        for (auto summary : window->findChildren<QLabel *>("taskPartySummary")) {
            QVERIFY(summary->property("fullTeamText").toString().contains("下次启动重新识别"));
            QVERIFY(!summary->property("fullTeamText").toString().contains("白芷"));
        }
        QTRY_VERIFY(mode->isEnabled());
        mode->click();
        QTRY_VERIFY(!code->isReadOnly());
        QVERIFY(code->toPlainText().contains("class Verina(Native)"));
        QVERIFY(!QFile::exists(data.path() + "/native-last-run.json"));
        QSignalSpy exited(window.get(), &Window::exitAccepted);
        mode->click();
        window->findChild<QAction *>("trayExit")->trigger();
        QCOMPARE(exited.count(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(exited.count(), 1, 10000);
        QCOMPARE(readJson(folder+"/team.json")["code_mode"].toString(), QString("builtin"));
        QVERIFY(QFile::exists(folder+"/Verina.import.py"));
    }
    void dailyFarm4CRowSelectionAndExpandedHeaderButtonsStayStable() {
        QTemporaryDir data;
        profile(data).set("FarmEchoTask2", "Farm Mode", "Single Boss");
        profile(data).set("FarmEchoTask2", "Teleport to Boss", "Weekly Challenge");
        profile(data).set("FarmEchoTask2", "Which Weekly Boss to Teleport", 10);
        profile(data).set("FarmEchoTask2", "Which Boss Challenge to Teleport", 6);
        auto window = create(data);
        window->resize(1440, 900);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*window), 30000);
        navigate(*window, "daily");
        QTest::qWait(50);

        auto *farmCard = dynamic_cast<classic::ExpandCard *>(window->findChild<QFrame *>("daily-FarmEchoTask2"));
        QVERIFY(farmCard);
        QVERIFY(!farmCard->expanded());

        const auto headerButtons = [](classic::ExpandCard *c) {
            QList<QPair<QString, QRect>> result;
            for (auto *btn : c->findChildren<QToolButton *>()) {
                if (!btn->property("dailyHeaderAction").toBool()) continue;
                result.append({btn->objectName() + ":" + btn->text(), btn->geometry()});
            }
            return result;
        };
        const auto beforeExpand = headerButtons(farmCard);
        QCOMPARE(beforeExpand.size(), 4);
        for (auto *btn : farmCard->findChildren<QToolButton *>())
            if (btn->property("dailyHeaderAction").toBool())
                QVERIFY(btn->isVisible());

        farmCard->setExpanded(true);
        QTest::qWait(50);
        QVERIFY(farmCard->expanded());

        // Original header buttons remain visible at identical positions; redundant footer buttons are gone.
        const auto afterExpand = headerButtons(farmCard);
        QCOMPARE(afterExpand, beforeExpand);
        for (auto *btn : farmCard->findChildren<QToolButton *>())
            if (btn->property("dailyHeaderAction").toBool())
                QVERIFY(btn->isVisible());
        auto *editor = farmCard->body()->findChild<QWidget *>("dailyInlineEditor");
        QVERIFY(editor);
        QVERIFY(!editor->findChild<QPushButton *>("dailyEnqueue"));
        QVERIFY(!editor->findChild<QPushButton *>("dailyStart"));

        // Weekly Challenge mode binds f2TargetRow to Which Weekly Boss to Teleport.
        auto *rowHost = editor->findChild<QWidget *>("f2TargetRowHost");
        auto *label = editor->findChild<QLabel *>("f2OrdinalLabel");
        auto *spin = editor->findChild<QSpinBox *>("f2TargetRow");
        auto *slider = editor->findChild<QSlider *>("f2TargetSlider");
        QVERIFY(rowHost && label && spin && slider);
        QVERIFY(rowHost->isVisible());
        QCOMPARE(label->text(), QString("战歌重奏 · F2 行号"));
        QCOMPARE(spin->value(), 10);

        // Sliding updates Weekly Boss index only.
        slider->setValue(4);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window) &&
            profile(data).value("FarmEchoTask2", "Which Weekly Boss to Teleport").toInt() == 4, 5000);
        QCOMPARE(profile(data).value("FarmEchoTask2", "Which Boss Challenge to Teleport").toInt(), 6);

        // Direct keyboard text editing without pressing Enter also auto-saves instead of getting stuck.
        auto *lineEdit = spin->findChild<QLineEdit *>();
        QVERIFY(lineEdit);
        lineEdit->setFocus();
        lineEdit->selectAll();
        QTest::keyClicks(lineEdit, "12");
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window) &&
            profile(data).value("FarmEchoTask2", "Which Weekly Boss to Teleport").toInt() == 12, 5000);
        QCOMPARE(profile(data).value("FarmEchoTask2", "Which Boss Challenge to Teleport").toInt(), 6);

        // Switching Teleport to Boss -> Boss Challenge binds f2TargetRow to Which Boss Challenge to Teleport.
        QComboBox *teleportCombo = nullptr;
        for (auto *combo : editor->findChildren<QComboBox *>()) {
            if (combo->findData("Boss Challenge") >= 0 && combo->findData("Weekly Challenge") >= 0) {
                teleportCombo = combo;
                break;
            }
        }
        QVERIFY(teleportCombo);
        const int bossIdx = teleportCombo->findData("Boss Challenge");
        QVERIFY(bossIdx >= 0);
        teleportCombo->setCurrentIndex(bossIdx);
        QMetaObject::invokeMethod(teleportCombo, "activated", Qt::DirectConnection, Q_ARG(int, bossIdx));
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window) &&
            label->text() == QString("讨伐强敌 · F2 行号"), 5000);
        QVERIFY(rowHost->isVisible());
        QCOMPARE(spin->value(), 6);
        slider->setValue(9);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window) &&
            profile(data).value("FarmEchoTask2", "Which Boss Challenge to Teleport").toInt() == 9, 5000);
        QCOMPARE(profile(data).value("FarmEchoTask2", "Which Weekly Boss to Teleport").toInt(), 12);

        // Switching Teleport to Boss -> No hides f2TargetRowHost cleanly.
        teleportCombo = nullptr;
        for (auto *combo : editor->findChildren<QComboBox *>()) {
            if (combo->findData("No") >= 0 && combo->findData("Boss Challenge") >= 0) {
                teleportCombo = combo;
                break;
            }
        }
        QVERIFY(teleportCombo);
        const int noIdx = teleportCombo->findData("No");
        teleportCombo->setCurrentIndex(noIdx);
        QMetaObject::invokeMethod(teleportCombo, "activated", Qt::DirectConnection, Q_ARG(int, noIdx));
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window) && !rowHost->isVisible(), 5000);

        // Switching Farm Mode -> Cycle All Dungeons keeps f2TargetRowHost hidden and shows Cycle Start Index.
        auto *cycleBtn = editor->findChild<QPushButton *>("dailyAlternate");
        QVERIFY(cycleBtn);
        cycleBtn->click();
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*window) &&
            editor->findChild<QSpinBox *>("field-Cycle Start Index") != nullptr, 5000);
        QVERIFY(!rowHost->isVisible());
    }
};
QTEST_MAIN(ClassicUiTests)
#include "test_classic_ui.moc"
