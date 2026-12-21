#include "runtime/workshop.hpp"
#include "runtime/team_store.hpp"
#include "runtime/diagnostics.hpp"
#include "runtime/scripts.hpp"
#include "team_replay.hpp"
#include <QtTest>
using namespace okww;
using namespace okww::runtime;
class WorkshopHost final : public test::TeamReplay {
  public:
    QElapsedTimer clock;
    int cancelAfter = 0;
    QSet<int> keys;
    int buttons = 0;
    QJsonArray input;
    QJsonObject telemetry;
    QString contextTask = "AutoCombatTask";
    std::optional<int> hudIndex;
    bool resultVisible = false;
    bool interruptPartyRead = false;
    bool interruptWorkerStartup = false;
    int resultAfter = 0;
    QJsonObject taskConfig;
    bool desktop = false;
    bool localGame = false;
    bool sharedVision = false;
    QStringList visionQueries;
    QJsonArray suppliedFreezes;
    QJsonObject workshopVisionConfig() const override {
        return {{"desktop",desktop},{"streamed",desktop && !localGame},{"local_game",localGame},{"cloud",false},
                {"shared_combat_vision",sharedVision}};
    }
    uint64_t observationId() const override { return sharedVision ? 42 : TeamReplay::observationId(); }
    QJsonObject workshopVisionObservation(const QString &group, const QJsonArray &freezes) override {
        visionQueries.append(group);
        if (group == "target") return {{"locked", true}};
        if (group == "concerto") return {{"index", 0}, {"value", .75}};
        suppliedFreezes = freezes;
        return {{"index", 0}, {"highlighted", QJsonObject{{"liberation", .8}}},
                {"cooldowns", QJsonObject{{"0", QJsonObject{{"liberation", 3.75}}},
                                         {"2", QJsonObject{{"liberation", 5.}}}}}};
    }
    QJsonObject workshopTaskConfig() const override { return taskConfig; }
    void workshopCheckpoint() override {
        if (interruptWorkerStartup && !macroBusy) {
            interruptWorkerStartup = false;
            throw CombatInterrupted("offline worker startup interrupted");
        }
        preciseWait(0);
        if (resultAfter && clock.elapsed() >= resultAfter)
            throw CombatEnded("offline result during Python wait");
    }
    void refreshObservation() override {
        if (resultVisible) throw CombatEnded("offline challenge result");
    }
    int partyIndex() override {
        if (interruptPartyRead) throw CombatInterrupted("offline party observation interrupted");
        return hudIndex.value_or(TeamReplay::partyIndex());
    }
    QString taskId() const override { return contextTask; }
    void workshopTelemetry(QJsonObject value) override { telemetry = std::move(value); }
    WorkshopHost() : TeamReplay({{"names", QJsonArray{"Baizhi", "Mortefi", "Verina"}}}) { clock.start(); }
    void preciseWait(double seconds) override {
        if (cancelAfter && clock.elapsed() >= cancelAfter)
            throw Cancelled();
        TeamReplay::preciseWait(seconds);
    }
    QJsonObject workshopCommand(QJsonObject q) override {
        const auto op = q["op"].toString();
        const auto state = [&] {
            QJsonArray a;
            for (auto k : keys)
                a.append(k);
            return QJsonObject{
                {"connected", true}, {"keyboard", true}, {"keys", a}, {"modifiers", 0}, {"buttons", buttons}};
        };
        if (op == "state" || op == "connect" || op == "heartbeat" || op == "probe")
            return {
                {"capture_connected", true}, {"armed", true}, {"box", state()}, {"actual", QJsonObject{}}};
        input.append(q);
        if (op == "key") {
            if (q["down"].toBool())
                keys.insert(q["code"].toInt());
            else
                keys.remove(q["code"].toInt());
        } else if (op == "button") {
            const int bit = q["name"] == "left" ? 1 : q["name"] == "right" ? 2 : 4;
            if (q["down"].toBool())
                buttons |= bit;
            else
                buttons &= ~bit;
        } else if (op == "release") {
            keys.clear();
            buttons = 0;
        }
        return state();
    }
};
class WorkshopTests final : public QObject {
    Q_OBJECT
    const QString root = qEnvironmentVariable("OKWW_WORKSHOP_TEST_ROOT", OKWW_SOURCE_ROOT);
    const QJsonArray team{"Baizhi", "Mortefi", "Verina"};
    static PythonTeamMacro &python(TeamMacro &macro) { return dynamic_cast<PythonTeamMacro &>(macro); }
    QString source(const QString &name, bool stall = false) {
        return "from src.char." + name + " import " + name + " as Native\nimport time\nclass " + name +
               "(Native):\n"
               "    def get_switch_priority(self, *args, **kwargs):\n        return 333\n"
               "    def do_perform(self):\n        self.task.send_key('e', down_time=.02)\n        "
               "self.task.mouse_down()\n" +
               (stall ? QString("        time.sleep(10)\n") : QString("        self.task.mouse_up()\n"));
    }
    void seed(const QString &data) {
        auto config = Config::defaults();
        config.set("kmbox.dry_run", true);
        config.save(data + "/dualpc.json");
        const auto folder = data + "/configs-dualpc/custom_teams/Baizhi__Mortefi__Verina";
        QDir().mkpath(folder);
        writeJson(folder + "/team.json", {{"name", "offline workshop"},
                                          {"description", "new Python class"},
                                          {"author", "test"},
                                          {"version", "1.0"},
                                          {"team", team},
                                          {"code_mode", "import"}});
        for (auto member : team)
            for (const auto &suffix : {".py", ".import.py"}) {
                QFile file(folder + '/' + member.toString() + suffix);
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write(source(member.toString()).toUtf8());
            }
    }
  private slots:
    void importedRotationUsesSharedVisionWithoutRepeatingQueries() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        store.saveDraft(team, "Baizhi.py", "from src.char.Baizhi import Baizhi as Native\nimport time\n"
            "class Baizhi(Native):\n    def do_perform(self):\n"
            "        self.task.add_freeze_duration(time.time()-.3, .3)\n"
            "        assert self.task.has_target() and self.task.has_target()\n"
            "        assert self.task.get_cd('liberation') == 3.75\n"
            "        assert self.task.get_cd('liberation', 2) == 5.0\n"
            "        assert self.task.box_highlighted('liberation') == 1\n"
            "        assert self.task.get_current_con() == .75\n");
        WorkshopHost host;
        host.desktop = host.sharedVision = true;
        try {
            auto macro = store.create(store.selection(host), host);
            macro->reset();
            QVERIFY(macro->perform(host.entry()));
        } catch (const std::exception &error) {
            QFAIL(qPrintable(errorText(error)));
        }
        QCOMPARE(host.visionQueries, QStringList({"target", "skills", "concerto"}));
        QCOMPARE(host.suppliedFreezes.size(), 1);
        QCOMPARE(host.suppliedFreezes.first().toObject()["duration"].toDouble(), .3);
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
    }
    void workshopImagePolicyFollowsWindowChangesBetweenRotations() {
        QTemporaryDir data;seed(data.path());TeamStore store(root,data.path());
        store.saveDraft(team,"Baizhi.py","from src.char.Baizhi import Baizhi as Native\n"
            "class Baizhi(Native):\n    def do_perform(self):\n"
            "        self.task.send_key('e' if self.task._native_vision.get('local_game') else 'q', down_time=.02)\n");
        WorkshopHost host;host.desktop=true;
        auto macro=store.create(store.selection(host),host);macro->reset();
        for(bool local:{false,true,false}) {
            host.localGame=local;host.input={};QVERIFY(macro->perform(host.entry()));
            bool found=false;
            for(const auto &event:host.input) {
                const auto q=event.toObject();
                if(q["op"]=="key" && q["down"].toBool()) {
                    QCOMPARE(q["code"].toInt(),local?8:20);found=true;
                }
            }
            QVERIFY(found);
        }
    }
    void nativeRecognitionSettingsLoadInEveryPythonWorker_data() {
        QTest::addColumn<QString>("mode");
        for(const auto &mode:{"auto","local","remote"})QTest::newRow(mode)<<QString(mode);
    }
    void nativeRecognitionSettingsLoadInEveryPythonWorker() {
        try {
        QFETCH(QString,mode);
        QTemporaryDir data;seed(data.path());
        auto config=Config::load(data.path()+"/dualpc.json");
        config.set("capture.source","desktop");config.set("capture.local_backend","DXGI");
        config.set("capture.recognition_mode",mode);config.set("kmbox.protocol","sendinput");
        config.save(data.path()+"/dualpc.json");
        TeamStore store(root,data.path());
        store.saveDraft(team,"Baizhi.py",source("Baizhi"));
        WorkshopHost host;host.desktop=true;
        auto macro=store.create(store.selection(host),host);macro->reset();
        QVERIFY(macro->perform(host.entry()));QVERIFY(host.keys.isEmpty());
        const auto script=scriptManage(root,data.path(),{{"op","create"},{"name","RecognitionProbe"}})["selected"].toString();
        scriptManage(root,data.path(),{{"op","save"},{"script",script},{"code",
            "from ok import BaseTask\nclass RecognitionProbe(BaseTask):\n    def run(self):\n"
            "        self.info_set('配置兼容', '通过')\n"}});
        Profile profile(data.path()+"/configs-dualpc",root+"/native/resources/catalog.json");
        Templates templates(root+"/assets/coco_annotations.json");SteadyClock clock;ExecutionGate gate;
        Execution execution(gate,gate.start(),clock);
        Input input(config,{1920,1080},true,[](auto){
            return QJsonObject{{"capture_connected",true},{"armed",true},{"running",true},
                {"box",QJsonObject{{"connected",true},{"keyboard",true},{"keys",QJsonArray{}},{"buttons",0}}}};
        },execution);
        TaskContext c(execution,input,templates,profile,[]{return cv::Mat(1080,1920,CV_8UC3,cv::Scalar(0,0,0));},
            [](const cv::Mat &,QRect,double){return QVector<TextLine>{};});
        c.task=script;ScriptRuntime scripts(c,root,data.path());
        scripts.run({{"id",script},{"fields",QJsonArray{}}});
        QCOMPARE(Config::load(data.path()+"/dualpc.json").s("capture.recognition_mode"),mode);
        } catch(const std::exception &error) { QFAIL(error.what()); }
    }
    void unicodeInstallAndProfileLoadTemplatesOcrAndWorkshopCode() {
        try {
        QTemporaryDir directory;const auto data=directory.path()+"/中文账号 数据";seed(data);
        TeamStore store(root,data);
        store.saveDraft(team,"Baizhi.py","from src.char.Baizhi import Baizhi as Native\n"
            "class Baizhi(Native):\n    def do_perform(self):\n"
            "        assert self.task.get_feature_by_name('char_2_text') is not None\n"
            "        assert self.task.executor.ocr_lib() is not None\n"
            "        self.task.ocr()\n"
            "        self.task.send_key('e', down_time=.02)\n");
        WorkshopHost host;auto macro=store.create(store.selection(host),host);macro->reset();
        QVERIFY(macro->perform(host.entry()));QVERIFY(host.keys.isEmpty());
        QVERIFY(!host.input.isEmpty());
        } catch (const std::exception &error) { QFAIL(error.what()); }
    }
    void unicodeProfileCanValidateAndRunGeneralScript() {
        QTemporaryDir directory;const auto data=directory.path()+"/中文脚本 配置";
        auto config=Config::defaults();config.set("kmbox.dry_run",true);config.save(data+"/dualpc.json");
        const auto id=scriptManage(root,data,{{"op","create"},{"name","UnicodeProbe"}})["selected"].toString();
        scriptManage(root,data,{{"op","save"},{"script",id},{"code",
            "from ok import BaseTask\nclass UnicodeProbe(BaseTask):\n    def run(self):\n"
            "        assert self.get_feature_by_name('char_2_text') is not None\n"
            "        assert self.executor.ocr_lib() is not None\n"
            "        self.ocr()\n        self.info_set('中文路径', '运行正常')\n"}});
        Profile profile(data+"/configs-dualpc",root+"/native/resources/catalog.json");
        Templates templates(root+"/assets/coco_annotations.json");SteadyClock clock;ExecutionGate gate;
        Execution execution(gate,gate.start(),clock);int actions=0;
        Input input(config,{1920,1080},true,[&](QJsonObject q) {
            const auto op=q["op"].toString();
            if(op!="state" && op!="heartbeat" && op!="connect" && op!="probe" && op!="release")++actions;
            return QJsonObject{{"capture_connected",true},{"armed",true},{"running",true},
                {"box",QJsonObject{{"connected",true},{"keyboard",true},{"keys",QJsonArray{}},{"buttons",0}}}};
        },execution);
        TaskContext c(execution,input,templates,profile,[]{return cv::Mat(1080,1920,CV_8UC3,cv::Scalar(0,0,0));},
            [](const cv::Mat &,QRect,double){return QVector<TextLine>{};});
        c.task=id;ScriptRuntime scripts(c,root,data);
        scripts.run({{"id",id},{"fields",QJsonArray{}}});QCOMPARE(actions,0);
    }
    void desktopWorkshopUsesHostHudForAllThreeSlots() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root,data.path());
        for(const auto &value:team) {
            const auto name=value.toString();
            store.saveDraft(team,name+".py","from src.char."+name+" import "+name+" as Native\n"
                "class "+name+"(Native):\n    def do_perform(self):\n"
                "        self.task.next_frame()\n"
                "        assert self.task.in_team() == (True, self.index, 3), self.task.in_team()\n");
        }
        WorkshopHost host;host.desktop=true;
        auto macro=store.create(store.selection(host),host);macro->reset();
        for(int i=0;i<3;++i) {
            host.hudIndex=i;
            QVERIFY(macro->perform(*host.characters()[i]));
        }
        QVERIFY(host.keys.isEmpty());QCOMPARE(host.buttons,0);
    }
    void reportedWorkshopArchiveImportsValidatesAndSwitchesModes() {
        const auto archive = qEnvironmentVariable("OKWW_WORKSHOP_REGRESSION_ZIP");
        if (archive.isEmpty()) QSKIP("Set OKWW_WORKSHOP_REGRESSION_ZIP to replay a reported archive");
        QVERIFY(QFile::exists(archive));
        QTemporaryDir data;
        TeamStore store(root, data.path());
        store.importTeam(archive);
        const auto catalog = store.catalog();
        QCOMPARE(catalog.size(), 1);
        const auto entry = catalog[0].toObject();
        QCOMPARE(entry["team"].toArray(), (QJsonArray{"Chisa", "Suisui", "YangYangSp"}));
        QVERIFY(entry["python"].toBool()); QVERIFY(entry["available"].toBool());
        QVERIFY(store.catalogWarnings().isEmpty());
        store.validateEnabled();
        test::TeamReplay host({{"names", entry["team"]}});
        QCOMPARE(store.selection(host), QString("python:Chisa__Suisui__YangYangSp"));
        store.setMode(entry["team"].toArray(), "builtin");
        QVERIFY(store.selection(host).isEmpty());
        store.setMode(entry["team"].toArray(), "import");
        store.validateEnabled();
        QVERIFY(store.selection(host).startsWith("python:"));
    }
    void builtinActivitiesShareNativeOcrAndCancelWithoutDeviceInput() {
        if(workshopPython(root).isEmpty()) QSKIP("Python compatibility runtime unavailable");
        for(const auto &id:QStringList{"GalGameTask","RahaiBlocksTask"}) {
            QTemporaryDir data;
            auto config=Config::defaults();config.set("kmbox.dry_run",true);config.save(data.path()+"/dualpc.json");
            Profile profile(data.path()+"/configs-dualpc",root+"/native/resources/catalog.json");
            profile.set("Monthly Card Config","Check Monthly Card",false);
            Templates templates(root+"/assets/coco_annotations.json");
            SteadyClock clock;ExecutionGate gate;int reads=0,captures=0,actions=0;
            Execution execution(gate,gate.start(),clock,[&] {if(reads)throw Cancelled();});
            Input input(config,{1920,1080},true,[&](QJsonObject q) {
                const auto op=q["op"].toString();
                if(op!="state" && op!="heartbeat" && op!="connect" && op!="probe" && op!="release")++actions;
                return QJsonObject{{"capture_connected",true},{"armed",true},{"running",true},
                    {"box",QJsonObject{{"connected",true},{"keyboard",true},{"keys",QJsonArray{}},{"buttons",0}}}};
            },execution);
            TaskContext c(execution,input,templates,profile,[&] {
                ++captures;return cv::Mat(1080,1920,CV_8UC3,cv::Scalar(0,0,0));
            },[&](const cv::Mat &,QRect,double){++reads;return QVector<TextLine>{};});
            c.task=id;
            ScriptRuntime activity(c,root,data.path(),true);
            QVERIFY_THROWS_EXCEPTION(Cancelled,activity.run({{"id","activity:"+id},{"fields",QJsonArray{}}}));
            QVERIFY2(reads>0,qPrintable(id));QVERIFY(captures>0);QCOMPARE(actions,0);
        }
    }
    void incompleteScriptInstallationReportsTheMissingFile() {
        QTemporaryDir empty;
        try {
            scriptManage(empty.path(), empty.path(), {{"op", "list"}});
            QFAIL("An application without its environment must report the missing runtime");
        } catch (const ExecutionFailure &error) {
            QVERIFY(errorText(error).contains("环境包"));
            QVERIFY(error.details.endsWith(QDir::toNativeSeparators("workshop-engine/runtime/python.exe")));
        }
    }
    void requestPreparationInterruptionRestoresBusyStateAndCanRunAgain() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        macro->reset();
        host.interruptPartyRead = true;
        QVERIFY_THROWS_EXCEPTION(CombatInterrupted, macro->perform(host.entry()));
        QVERIFY(!host.macroBusy);
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
        host.interruptPartyRead = false;
        host.interruptWorkerStartup = true;
        QVERIFY_THROWS_EXCEPTION(CombatInterrupted, macro->reset());
        QVERIFY(!host.macroBusy);
        macro->reset();
        QVERIFY(macro->perform(host.entry()));
        QVERIFY(!host.macroBusy);
    }
    void hostResultCannotBeSwallowedByWorkshopExceptionHandlers() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        const QString code = "from src.char.Baizhi import Baizhi as Native\n"
            "class Baizhi(Native):\n    def do_perform(self):\n"
            "        self.task.mouse_down()\n"
            "        try:\n            self.task.next_frame()\n"
            "        except Exception:\n            pass\n"
            "        self.task.send_key('e')\n";
        store.saveDraft(team, "Baizhi.py", code);
        store.saveDraft(team, "Verina.py", source("Verina")+
            "\n    @property\n    def is_healer(self):\n        return False\n");
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        macro->reset();
        QVERIFY(!python(*macro).isHealer(*host.characters()[2]));
        host.resultVisible = true;
        QVERIFY_THROWS_EXCEPTION(CombatEnded, macro->perform(host.entry()));
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
        for (const auto &event : host.input)
            QVERIFY(!(event.toObject()["op"] == "key" && event.toObject()["down"].toBool()));
        host.resultVisible = false;
        macro->reset();
        QVERIFY(!python(*macro).isHealer(*host.characters()[2]));
        QVERIFY(macro->perform(host.entry()));
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
    }
    void hiddenHudInterruptsWithoutErasingActorAndRecoveryCanExecuteAgain() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        macro->reset();
        host.hudIndex = -1;
        QVERIFY_EXCEPTION_THROWN(macro->priority(host.entry(), false), CombatInterrupted);
        QVERIFY_EXCEPTION_THROWN(macro->perform(host.entry()), CombatInterrupted);
        QVERIFY(host.entry().state.current);
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
        host.hudIndex = 1;
        QVERIFY_EXCEPTION_THROWN(macro->perform(host.entry()), CombatInterrupted);
        host.hudIndex = 0;
        QVERIFY(macro->perform(host.entry()));
        QCOMPARE(*macro->priority(host.entry(), false), 333);
        QFile trace(data.path()+"/logs/workshop.log");
        QVERIFY(trace.open(QIODevice::ReadOnly));
        const auto log = trace.readAll();
        QVERIFY(log.contains("input_downs="));
        QVERIFY(log.contains("key:8"));
        QVERIFY(log.contains("button:left"));
    }
    void customHealerPolicyAndPythonTracebackSurviveTheBridge() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        for (auto member : team) {
            const auto name = member.toString();
            store.saveDraft(team, name+".py", source(name)+
                "\n    @property\n    def is_healer(self):\n        return False\n"
                "    def do_perform(self):\n        self.task.mouse_down()\n"
                "        self.task.send_key('e')\n        raise RuntimeError('rotation diagnostic marker')\n");
        }
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        QVERIFY(host.characters()[2]->state.role == Role::Healer);
        QVERIFY(!python(*macro).isHealer(*host.characters()[2]));
        try {
            macro->perform(host.entry());
            QFAIL("Expected Python failure");
        } catch (const ExecutionFailure &error) {
            QVERIFY(errorText(error).contains("rotation diagnostic marker"));
            QVERIFY(error.details.contains("Traceback"));
            QVERIFY(error.details.contains("Baizhi.py"));
        }
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
        QFile trace(data.path()+"/logs/workshop.log");
        QVERIFY(trace.open(QIODevice::ReadOnly));
        QVERIFY(trace.readAll().contains("rotation diagnostic marker"));
    }
    void commonCombatStateTransfersBuffsSwitchesAndFreezeAgesAtomically() {
        WorkshopHost host;
        auto chars = host.characters();
        chars[0]->state.lastBuff = host.now()-3;
        chars[0]->state.lastSwitch = host.now()-.2;
        chars[0]->state.lastFullConSwitch = host.now()-1;
        chars[0]->state.hasIntro = true;
        host.freezes.add(host.now(), host.now()-2, .9, -100);
        auto state = workshopCombatState(host);
        chars[0]->state.lastBuff = -1;
        chars[0]->state.hasIntro = false;
        host.freezes.clear();
        applyWorkshopCombatState(host, state);
        QCOMPARE(chars[0]->state.lastBuff, host.now()-3);
        QCOMPARE(chars[0]->state.lastSwitch, host.now()-.2);
        QCOMPARE(chars[0]->state.lastFullConSwitch, host.now()-1);
        QVERIFY(chars[0]->state.hasIntro);
        QCOMPARE(host.freezes.entries().size(), 1);
        auto bad = state;
        auto values = bad["chars"].toArray();
        values[1] = values[0];
        bad["chars"] = values;
        QVERIFY_EXCEPTION_THROWN(applyWorkshopCombatState(host, bad), std::runtime_error);
        QCOMPARE(workshopCombatState(host), state);
        for (const auto &flag : {"current", "intro", "sub_intro", "check_f", "in_liberation"}) {
            auto invalid = state;
            if (QString(flag) == "in_liberation") invalid[flag] = "false";
            else {
                auto entries = invalid["chars"].toArray();
                auto member = entries[1].toObject();
                member[flag] = "false";
                entries[1] = member;
                invalid["chars"] = entries;
            }
            QVERIFY_THROWS_EXCEPTION(std::runtime_error, applyWorkshopCombatState(host, invalid));
            QCOMPARE(workshopCombatState(host), state);
        }
    }
    void protocolRejectsVersionAndCapabilityMismatchBeforeRotations() {
        QJsonObject hello{{"event", "ready"}, {"protocol", 2}, {"api", 1},
            {"capabilities", QJsonArray{"request-identity", "combat-state-ages", "immutable-frame-cache", "bridge-metrics",
                                        "character-policy", "task-config-context"}}};
        validateWorkshopHandshake(hello);
        hello["protocol"] = 1;
        QVERIFY_EXCEPTION_THROWN(validateWorkshopHandshake(hello), std::runtime_error);
        hello["protocol"] = 2;
        hello["capabilities"] = QJsonArray{};
        QVERIFY_EXCEPTION_THROWN(validateWorkshopHandshake(hello), std::runtime_error);
    }
    void authorPoliciesAndPriorityChangesSyncThenRestoreWhenSwitchingBackToNative() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        store.saveDraft(team, "Baizhi.py", "from src.char.Baizhi import Baizhi as Native\n"
            "class Baizhi(Native):\n"
            "    def __init__(self, *a, **kw):\n        super().__init__(*a, **kw)\n"
            "        self.gate = True\n        self.check_f_on_switch = False\n"
            "    def skip_combat_check(self):\n        return self.gate\n"
            "    def get_switch_priority(self, current=None, has_intro=False, target_low_con=False):\n"
            "        self.set_char_type('SubDps')\n        self.set_buff_time(31)\n"
            "        return 444 if target_low_con else 333\n"
            "    def do_perform(self):\n"
            "        assert self.task.config['Repeat Farm Count'] == 4321\n"
            "        assert self.task.use_liberation is False\n"
            "        assert self.task._in_combat and self.task.has_lavitator\n"
            "        self.target_box_short_combat_check = True\n        self.gate = False\n");
        WorkshopHost host;
        host.contextTask = "FarmEchoTask";
        host.taskConfig = {{"Repeat Farm Count", 4321}};
        host.useLiberation = false;
        host.hasLevitator = true;
        const auto originalRole = host.entry().state.role;
        const auto originalBuff = host.entry().state.buffTime;
        const auto originalCheck = host.entry().checkFOnSwitch;
        auto macro = store.create(store.selection(host), host);
        macro->reset();
        QVERIFY(!host.entry().checkFOnSwitch);
        QVERIFY(python(*macro).skipsCombatCheck(host.entry()));
        QCOMPARE(*python(*macro).priority(host.entry(), false, true), 444);
        QCOMPARE(host.entry().state.role, Role::SubDps);
        QCOMPARE(host.entry().state.buffTime, 31.);
        QVERIFY(macro->perform(host.entry()));
        QVERIFY(!python(*macro).skipsCombatCheck(host.entry()));
        QVERIFY(python(*macro).usesShortTarget(host.entry()));
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
        macro.reset();
        QCOMPARE(host.entry().state.role, originalRole);
        QCOMPARE(host.entry().state.buffTime, originalBuff);
        QCOMPARE(host.entry().checkFOnSwitch, originalCheck);
        QFile saved(data.path()+"/configs-dualpc/FarmEchoTask.json");
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(saved.readAll()).object()["Repeat Farm Count"] != 4321);
    }
    void resultDuringPythonSleepStillStopsTheWorkerAndReleasesHeldInput() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        store.saveDraft(team, "Baizhi.py", source("Baizhi", true));
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        macro->reset();
        host.resultAfter = host.clock.elapsed() + 500;
        QElapsedTimer elapsed;
        elapsed.start();
        QVERIFY_EXCEPTION_THROWN(macro->perform(host.entry()), CombatEnded);
        QVERIFY(elapsed.elapsed() < 3000);
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
    }
    void initTestCase() {
        if (workshopPython(root).isEmpty())
            QSKIP("Workshop Python SDK absent in source-only build");
    }
    void fileManagerReusesItsProcessButReloadsEditedHelpersAndRollsBackFailures() {
        QTemporaryDir data;
        seed(data.path());
        const auto folder = data.path()+"/configs-dualpc/custom_teams/Baizhi__Mortefi__Verina";
        WorkshopFileSession session(root, data.path());
        QElapsedTimer clock;
        clock.start();
        session.command({{"op", "mode"}, {"team", team}, {"mode", "builtin"}});
        const auto cold = clock.elapsed();
        const auto pid = session.processId();
        QVERIFY(pid > 0);
        QVector<qint64> warm;
        for (int n = 0; n < 6; ++n) {
            clock.restart();
            session.command({{"op", "mode"}, {"team", team}, {"mode", n % 2 ? "builtin" : "import"}});
            warm.append(clock.elapsed());
            QCOMPARE(session.processId(), pid);
        }
        auto write = [&](const QString &name, const QString &text) {
            QFile file(folder+'/'+name);
            if (!file.open(QIODevice::WriteOnly)) return false;
            return file.write(text.toUtf8()) == text.toUtf8().size();
        };
        const auto helperSource = "import sys\nfrom pathlib import Path\nsys.path.insert(0, str(Path(__file__).parent))\n"
            "import switch_helper\nassert switch_helper.value == 1, 'edited helper was reloaded'\n" + source("Baizhi");
        QVERIFY(write("switch_helper.py", "value = 1\n"));
        QVERIFY(write("Baizhi.import.py", helperSource));
        session.command({{"op", "mode"}, {"team", team}, {"mode", "import"}});
        session.command({{"op", "mode"}, {"team", team}, {"mode", "builtin"}});
        const auto snapshot = readJson(folder+"/team.json");
        QFile active(folder+"/Baizhi.py");
        QVERIFY(active.open(QIODevice::ReadOnly));
        const auto before = active.readAll();
        active.close();
        QVERIFY(write("switch_helper.py", "value = 2\n"));
        QVERIFY_EXCEPTION_THROWN(session.command({{"op", "mode"}, {"team", team}, {"mode", "import"}}), std::runtime_error);
        QCOMPARE(readJson(folder+"/team.json"), snapshot);
        QVERIFY(active.open(QIODevice::ReadOnly));
        QCOMPARE(active.readAll(), before);
        std::sort(warm.begin(), warm.end());
        const QJsonObject metrics{{"cold_ms", double(cold)}, {"warm_median_ms", double(warm[warm.size()/2])},
                                  {"warm_max_ms", double(warm.last())}, {"same_process", true}, {"switches", 7}};
        qInfo().noquote() << QJsonDocument(metrics).toJson(QJsonDocument::Compact);
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) writeJson(artifacts+"/workshop-switch-metrics.json", metrics);
    }
    void newPythonTeamExecutesSwitchesEditsAndExportsWithoutNativeCompilation() {
        QTemporaryDir data, imported;
        seed(data.path());
        TeamStore store(root, data.path());
        QVERIFY(store.catalog()[0].toObject()["python"].toBool());
        store.validateEnabled();
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        QVERIFY(macro);
        macro->reset();
        QCOMPARE(*macro->priority(host.entry(), false), 333);
        QVERIFY(macro->perform(host.entry()));
        QVERIFY(!host.input.isEmpty());
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
        macro.reset();
        store.setMode(team, "builtin");
        QVERIFY(store.selection(host).isEmpty());
        QVERIFY(store.editor(team, "Baizhi")["read_only"].toBool());
        const auto retained = store.editor(team, "Baizhi", {}, "import");
        QCOMPARE(retained["language"].toString(), QString("python"));
        QVERIFY(retained["read_only"].toBool());
        store.setMode(team, "import");
        const auto before = store.editor(team, "Baizhi")["code"].toString();
        QVERIFY_EXCEPTION_THROWN(store.saveDraft(team, "Baizhi.py", "class broken"), std::runtime_error);
        QCOMPARE(store.editor(team, "Baizhi")["code"].toString(), before);
        store.saveDraft(team, "Baizhi.py", before + "\n# saved in Python\n");
        const auto archive = data.path() + "/workshop.zip";
        store.exportTeam(team, archive);
        TeamStore destination(root, imported.path());
        destination.importTeam(archive);
        QCOMPARE(destination.editor(team, "Baizhi")["code"].toString().replace("\r\n", "\n"),
                 before + "\n# saved in Python\n");
    }
    void onlyCurrentWorkshopCharacterEndsCombatOnceAndTaskTypeIsPreserved() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        for (const auto &value : team) {
            const auto name = value.toString();
            const auto code = "from src.char." + name + " import " + name + " as Native\n"
                "from src.task.AutoCombatTask import AutoCombatTask\n"
                "from src.task.FarmEchoTask import FarmEchoTask\n"
                "from src.task.FarmEchoTask2 import FarmEchoTask2\n"
                "class " + name + "(Native):\n"
                "    def get_switch_priority(self, *args, **kwargs):\n"
                "        if isinstance(self.task, AutoCombatTask): return 101\n"
                "        if isinstance(self.task, FarmEchoTask):\n"
                "            assert self.task.name == '🌀 Farm 4C Echo in Dungeon/World'\n"
                "            return 202\n"
                "        if isinstance(self.task, FarmEchoTask2): return 303\n"
                "        raise RuntimeError('Wrong host task')\n"
                "    def on_combat_end(self, chars):\n"
                "        self.task.send_key(str(self.index+1), down_time=.01)\n";
            store.saveDraft(team, name+".py", code);
        }
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        QVERIFY(store.selection(host).startsWith("python:"));
        macro->reset();
        QCOMPARE(*macro->priority(host.entry(), false), 101);
        host.contextTask = "FarmEchoTask";
        QCOMPARE(*macro->priority(host.entry(), false), 202);
        host.contextTask = "FarmEchoTask2";
        QCOMPARE(*macro->priority(host.entry(), false), 303);
        macro->combatEnd();
        macro->combatEnd();
        QJsonArray downs;
        for (const auto &v : host.input)
            if (v.toObject()["op"] == "key" && v.toObject()["down"].toBool()) downs.append(v);
        QCOMPARE(downs.size(), 1);
        QCOMPARE(downs[0].toObject()["code"].toInt(), 30);
        QVERIFY(host.keys.isEmpty());
        QVERIFY(host.telemetry["startup_ms"].toDouble() > 0);
        QVERIFY(host.telemetry["ping_ms"].toDouble() >= 0);
    }
    void validationBatchesTeamsCachesSuccessAndDetectsChangedSource() {
        QTemporaryDir data;
        seed(data.path());
        const auto marker = data.path() + "/checker-processes.txt";
        const QVector<QJsonArray> groups{team, {"Lucy", "Rebecca", "ShoreKeeper"}};
        for (const auto &group : groups) {
            QStringList names;
            for (const auto &name : group)
                names.append(name.toString());
            names.sort();
            const auto folder = data.path() + "/configs-dualpc/custom_teams/" + names.join("__");
            QDir().mkpath(folder);
            writeJson(folder + "/team.json", {{"team", QJsonArray::fromStringList(names)},
                                              {"code_mode", "import"}});
            for (const auto &name : names)
                for (const auto &suffix : {QString(".py"), QString(".import.py")}) {
                    QFile file(folder + '/' + name + suffix);
                    QVERIFY(file.open(QIODevice::WriteOnly));
                    file.write((source(name) + "\nimport os\nwith open(r'" + marker +
                                "', 'a') as marker:\n    marker.write(str(os.getpid()) + '\\n')\n").toUtf8());
                }
        }
        TeamStore store(root, data.path());
        store.validateEnabled();
        QFile log(marker);
        QVERIFY(log.open(QIODevice::ReadOnly));
        const auto checked = log.readAll();
        log.close();
        QSet<QByteArray> processes;
        for (const auto &line : checked.split('\n'))
            if (!line.isEmpty())
                processes.insert(line);
        QCOMPARE(processes.size(), 1);
        store.validateEnabled();
        QVERIFY(log.open(QIODevice::ReadOnly));
        QCOMPARE(log.readAll(), checked);
        log.close();
        // A changed active file must invalidate the cache, including a change
        // of the same byte length, and fail before hardware can be armed.
        QFile active(data.path() + "/configs-dualpc/custom_teams/Baizhi__Mortefi__Verina/Baizhi.py");
        QVERIFY(active.open(QIODevice::ReadWrite));
        const auto original = active.readAll();
        auto changed = original;
        changed.replace("333", "334");
        QCOMPARE(changed.size(), original.size());
        active.seek(0);
        active.write(changed);
        active.close();
        QVERIFY_EXCEPTION_THROWN(store.validateEnabled(), std::runtime_error);
    }
    void pauseKillsOnlyTheWorkshopChildAndReleasesHeldInput() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        store.saveDraft(team, "Baizhi.py", source("Baizhi", true));
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        macro->reset();
        host.cancelAfter = host.clock.elapsed() + 300;
        QVERIFY_EXCEPTION_THROWN(macro->perform(host.entry()), Cancelled);
        QVERIFY(host.keys.isEmpty());
        QCOMPARE(host.buttons, 0);
    }
    void sameFrameIsCopiedOnceAndBridgeMeasurementsRemainSoftwareOnly() {
        QTemporaryDir data;
        seed(data.path());
        TeamStore store(root, data.path());
        const auto code = "from src.char.Baizhi import Baizhi as Native\nclass Baizhi(Native):\n"
            "    def do_perform(self):\n        for i in range(20):\n"
            "            self.task.next_frame()\n            self.task.send_key('e', down_time=0)\n";
        store.saveDraft(team, "Baizhi.py", code);
        WorkshopHost host;
        auto macro = store.create(store.selection(host), host);
        macro->reset();
        QVERIFY(macro->perform(host.entry()));
        QVERIFY(host.telemetry["frame_requests"].toDouble() >= 20);
        QCOMPARE(host.telemetry["frame_copies"].toDouble(), 1.);
        QCOMPARE(host.telemetry["ping_samples"].toInt(), 15);
        QVERIFY(host.telemetry["frame_input_samples"].toInt() >= 20);
        QVERIFY(host.keys.isEmpty());
        const auto artifacts = qEnvironmentVariable("OKWW_UI_ARTIFACTS");
        if (!artifacts.isEmpty()) writeJson(artifacts + "/workshop-metrics.json", host.telemetry);
        qInfo().noquote() << QJsonDocument(host.telemetry).toJson(QJsonDocument::Compact);
    }
};
QTEST_GUILESS_MAIN(WorkshopTests)
#include "test_workshop.moc"
