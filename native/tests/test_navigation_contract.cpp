#include "reference_navigation.hpp"
#include "../host/runtime/combat_session.hpp"
#include "../host/runtime/endgame.hpp"
#include <QtTest>
#include <opencv2/imgproc.hpp>
using namespace okww;
using namespace okww::runtime;
namespace {
struct NavigationClock final : Clock {
    double time = 0;
    std::function<void()> tick;
    double now() const override { return time; }
    void sleep(double seconds) override {
        time += seconds;
        if (tick)
            tick();
    }
};
QJsonArray rectangle(QRect box) { return {box.x(), box.y(), box.width(), box.height()}; }
template <class Nav> QJsonObject replayNavigation(int scenario) {
    const int mode = scenario / 16, variant = scenario % 16;
    const QSize size(640, 360);
    const auto root = qEnvironmentVariable("OKWW_TEST_RESOURCE_ROOT",QString(OKWW_SOURCE_ROOT));
    QTemporaryDir directory;
    Templates templates(root + "/assets/coco_annotations.json");
    Profile profile(directory.path(), root + "/native/resources/catalog.json");
    profile.set("Monthly Card Config", "Check Monthly Card", false);
    profile.set("Task Recovery", "Recovery Retry Limit", 1);
    NavigationClock clock;
    ExecutionGate gate;
    Execution execution(gate, gate.start(), clock);
    QJsonArray events;
    int stage = 0, reads = 0, checks = 0;
    clock.tick = [&] {
        if (clock.time >= ((mode==19&&variant==0)||(mode==20&&variant<3)?45.:20.))
            gate.stop();
    };
    cv::Mat main(size.height(), size.width(), CV_8UC3, cv::Scalar(17, 23, 31)), before = main.clone(),
                                                                                after = main.clone();
    const auto paint = [&](cv::Mat &image, const QString &name, QPoint offset = {}) {
        auto pattern = templates.pattern(name, size);
        if (pattern.channels() == 1)
            cv::cvtColor(pattern, pattern, cv::COLOR_GRAY2BGR);
        const auto box = templates.box(name, size);
        const auto pos = box.topLeft() + offset;
        if (pos.x() >= 0 && pos.y() >= 0 && pos.x() + pattern.cols <= image.cols &&
            pos.y() + pattern.rows <= image.rows)
            pattern.copyTo(image(cv::Rect(pos.x(), pos.y(), pattern.cols, pattern.rows)));
    };
    paint(main, "char_2_text");
    paint(main, "char_3_text");
    paint(main, "world_earth_icon");
    if (variant & 1)
        before = main.clone();
    if (variant & 2) {
        paint(before, "char_2_text");
        paint(before, "char_3_text");
        paint(before, "illusive_realm_exit");
    }
    if (mode == 19 || mode == 20)
        before = after.clone();
    if (mode == 3 || mode == 4) {
        paint(before, variant & 4 ? "cancel_button_hcenter_vcenter" : "confirm_btn_hcenter_vcenter");
        if (variant & 8)
            paint(before, "gray_confirm_exit_button");
        after = main;
    }
    if (mode == 5) {
        if (variant & 4)
            before = main;
        paint(after, "gray_book_all_monsters");
    }
    if (mode == 8) {
        paint(before, "map_way_point");
        paint(after, "gray_teleport");
    }
    if (mode == 9) {
        before = main;
        paint(after, "gray_book_all_monsters");
    }
    if (mode == 10)
        paint(before, variant & 4 ? "fast_travel_custom" : "gray_teleport");
    if (mode == 11) {
        paint(before, "team_start_challenge");
        after = main;
    }
    if (mode == 12) {
        paint(before, "boss_proceed");
        paint(after, variant & 4 ? "team_close" : "gray_teleport");
    }
    if(mode==13){
        before=main.clone();
        // Rebuild the minimap as a realm, with the generic right confirmation
        // exposed on the stale challenge prompt. Variant 2 also has the exit
        // template, which previously implied an unverified left click.
        before=cv::Mat(size.height(),size.width(),CV_8UC3,cv::Scalar(17,23,31));
        paint(before,"char_2_text");
        paint(before,"char_3_text");
        paint(before,"illusive_realm_exit");
        paint(before,"confirm_btn_hcenter_vcenter");
        if(variant&2)paint(before,"gray_confirm_exit_button");
    }
    Input input(
        Config::defaults(), size, true,
        [&](QJsonObject command) {
            command["time"] = clock.time;
            events.append(command);
            if ((command["op"] == "key" || command["op"] == "button") && !command["down"].toBool())
                ++stage;
            return QJsonObject{};
        },
        execution);
    TaskContext context(
        execution, input, templates, profile,
        [&] {
            ++checks;
            return stage > 0 && !(variant & 8) && mode!=13 ? after : before;
        },
        [&](const cv::Mat &, QRect area, double threshold) {
            ++reads;
            events.append(QJsonObject{
                {"read", reads}, {"area", rectangle(area)}, {"threshold", threshold}, {"time", clock.time}});
            if (variant == 15)
                throw std::runtime_error("OCR unavailable");
            QVector<TextLine> lines;
            const auto label=[&](const QString &value,double x,double y) {
                const QPoint center(int(size.width()*x),int(size.height()*y));
                if(area.contains(center))lines.append({value,{center.x()-12,center.y()-5,24,10},.99});
            };
            if(mode==14&&variant==1)label("重新挑战",.657,.626);
            if(mode==19||mode==20){
                if(stage>=2)label("索拉指南",.10,.06);
                else if(stage==1){
                    if(clock.time>=16.)label("点击连接",.50,.90);
                }else{
                    label("此电脑",.03,.06);
                    label("进入游戏",.75,.757);
                    if((mode==19&&variant==0)||(mode==20&&variant<3)){
                        label("鸣潮",.23,.166);
                        label("充值中心",.73,.166);
                        label("使用DX11启动",.745,.80);
                    }
                }
            }
            if(mode==21){
                if(stage==0){
                    label("退出确认",.267,.325);
                    label("【返回深塔】将清空当前进度并结束挑战，【重新挑战】将重开本层",.50,.475);
                    label("返回深塔",.335,.626);
                    label("重新挑战",.653,.629);
                }else if(stage==1){
                    label("逆境深塔",.084,.064);
                    label("残响之塔",.232,.112);
                    label("深境之塔",.500,.112);
                    label("回音之塔",.768,.112);
                    label("离开深境区",.18,.909);
                }else if(stage==2){
                    label("退出确认",.27,.32);
                    label("是否确认返回大世界？",.50,.47);
                    label("取消",.335,.628);
                    label("确认",.65,.628);
                }else label("索拉指南",.10,.06);
            }
            if(mode==18){
                if(stage>0)label("索拉指南",.10,.06);
                else{
                    label("中曲台地",.08,.073);
                    label("探索度100%",.08,.100);
                    label("切换地图",.81,.933);
                    if(variant==1)label("显示屏1(Test)",.85,.030);
                }
            }
            if(mode==15||mode==16||mode==17){
                if(stage>(mode>=16?1:0))label("索拉指南",.10,.06);
                else if(mode>=16&&stage==0){
                    if(mode==16){
                        label("与回音之钥交互开启挑战",.095,.263);
                        if(variant==0)label("在时限内尽可能击败敌人",.085,.296);
                    }else{
                        if(variant!=2)label(variant==1?"险滩－下半":"涡流-上半",.046,.262);
                        if(variant!=3)label("与回音之钥交互开启挑战",.095,.294);
                    }
                }else {
                    const bool matrix=(mode==15&&variant==1)||mode==16;
                    label(matrix?"提示":"退出确认",.25,.325);
                    label(matrix?"【返回】将清空当前进度并结束挑战，【重新挑战】将重开当前队伍的挑战":
                                 "【返回海墟】将清空当前进度并结束挑战，【重新挑战】将重新开启本轮挑战",.50,.475);
                    label(matrix?"返回":"返回海墟",.335,.626);
                    label("重新挑战",.657,.626);
                }
            }
            if (mode == 6 || mode == 9) {
                lines.append({variant & 1 ? "无冠者" : "Other", {90, 100, 40, 12}, .9});
                if ((variant & 4) && reads > 1)
                    lines.append({"无冠者", {90, 132, 40, 12}, .9});
            }
            if (mode == 11 && (variant & 1))
                lines.append({"开启挑战", {500, 320, 50, 15}, .9});
            if (mode == 12 && (variant & 2))
                lines.append({"提前到达目标位置可能影响剧情体验是否确认前往", {200, 160, 200, 15}, .9});
            return lines;
        });
    context.info = [&](QString key, QString value) {
        events.append(QJsonObject{{"info", key}, {"value", value}, {"time", clock.time}});
    };
    context.frame = before;
    context.frameVersion = 1;
    context.state->loggedIn = true;
    context.state->retryingStep = (variant & 4) != 0;
    context.task = mode>=13 ? "DailyTask2" : (variant & 8 ? "AutoCombatTask" : "TacetTask");
    if(mode==20)context.task=QStringList{"TowerTask","WastesTask","MatrixTask","TacetTask"}[variant];
    QJsonObject result;
    try {
        Nav nav(context);
        switch (mode) {
        case 0:
            result["realm"] = nav.inRealm();
            result["world"] = nav.inWorld();
            break;
        case 1:
            result["team"] = nav.waitTeam(.15, (variant & 4) != 0, (variant & 8) != 0);
            break;
        case 2:
            nav.ensureMain(.15, (variant & 8) != 0);
            break;
        case 3:
            nav.confirmDialog((variant & 4) == 0);
            break;
        case 4:
            nav.exitRealm(.15);
            break;
        case 5: {
            const auto m = nav.openBook();
            result["match"] =
                QJsonObject{{"name", m.name}, {"box", rectangle(m.box)}, {"confidence", m.confidence}};
            break;
        }
        case 6: {
            const int pages[]{-1, 1, 3, 101};
            const auto line = nav.selectMonster(variant & 2 ? " " : "无冠者", pages[variant % 4]);
            result["line"] = QJsonObject{{"text", line.text}, {"box", rectangle(line.box)}};
            break;
        }
        case 7: {
            const QStringList categories{"ningsu", "moni",     "qiangdi", "wuyin",
                                         "zhange", "canxiang", "mengyan", "unknown"};
            nav.bookCategory(categories[variant % 8], .1);
            break;
        }
        case 8:
            nav.teleportNearest();
            break;
        case 9:
            nav.healAtBeacon();
            break;
        case 10:
            nav.waitTravel();
            break;
        case 11:
            nav.startChallenge();
            break;
        case 12:
            result["entry"] = nav.selectBookEntry(variant % 5 + 1, 21,
                                                  variant & 1 ? QVector<int>{4, 5, 5, 7} : QVector<int>{});
            break;
        }
        if(mode==13)nav.openBook();
        if((mode>=14&&mode<=19)||mode==21){
            CombatSession combat(context,root,directory.path());
            leaveHighDifficultyBeforeDaily(context,combat);
        }
        if(mode==20){
            CombatSession combat(context,root,directory.path());
            prepareGameTaskStartup(context,combat);
        }
        result["error"] = "";
    } catch (const std::exception &e) {
        result["error"] = QString::fromUtf8(e.what());
    }
    result["events"] = events;
    result["stage"] = stage;
    result["reads"] = reads;
    result["sources"] = checks;
    result["time"] = clock.time;
    result["logged_in"] = context.state->loggedIn;
    result["retrying"] = context.state->retryingStep;
    return result;
}
} // namespace
class NavigationContracts : public QObject {
    Q_OBJECT
  private slots:
    void dailyLaunchesOnlyTheVerifiedGameBeforeCheckingRaidState() {
        const auto real=replayNavigation<Navigation>(19*16);
        QVERIFY2(real["error"].toString().isEmpty(),qPrintable(real["error"].toString()));
        QCOMPARE(real["stage"].toInt(),2);
        QVERIFY(real["time"].toDouble()>16.);
        for(const auto &item:real["events"].toArray())QVERIFY(item.toObject()["op"]!="key");
        const auto foreign=replayNavigation<Navigation>(19*16+1);
        QCOMPARE(foreign["stage"].toInt(),0);
        QVERIFY(!foreign["error"].toString().isEmpty());
    }
    void dailyReturnsFromTowerBeforeStarting() {
        const auto run=replayNavigation<Navigation>(21*16);
        QVERIFY2(run["error"].toString().isEmpty(),qPrintable(run["error"].toString()));
        QCOMPARE(run["stage"].toInt(),3);
        const auto events=run["events"].toArray();
        const auto first=std::find_if(events.cbegin(),events.cend(),[](const QJsonValue &event){
            return event.toObject()["op"]=="absolute";
        });
        QVERIFY(first!=events.cend());
        QVERIFY((*first).toObject()["x"].toInt()<640*.45);
    }
    void selectedRaidsShareTheLauncherAndLoginGate() {
        for(int variant:{0,1,2}){
            const auto run=replayNavigation<Navigation>(20*16+variant);
            QVERIFY2(run["error"].toString().isEmpty(),qPrintable(run["error"].toString()));
            QCOMPARE(run["stage"].toInt(),2);
            QVERIFY(run["time"].toDouble()>16.);
            for(const auto &event:run["events"].toArray())QVERIFY(event.toObject()["op"]!="key");
        }
        const auto desktop=replayNavigation<Navigation>(20*16+3);
        QCOMPARE(desktop["stage"].toInt(),0);
        QVERIFY(!desktop["error"].toString().isEmpty());
    }
    void dailyGuideCannotClickGenericRaidConfirmation() {
        for(int variant : {0,2}){
            const auto r=replayNavigation<Navigation>(13*16+variant);
            QVERIFY2(r["error"].toString().contains("每日任务"),qPrintable(r["error"].toString()));
            for(const auto &event:r["events"].toArray())
                QVERIFY(event.toObject()["op"]!="button");
        }
    }
    void dailyColdStartRequiresKnownWorldOrSafeExit() {
        for(int variant : {0,1}){
            const auto r=replayNavigation<Navigation>(14*16+variant);
            QVERIFY2(r["error"].toString().contains("每日任务未开始"),qPrintable(r["error"].toString()));
            QCOMPARE(r["stage"].toInt(),0);
        }
    }
    void dailyColdStartLeavesVerifiedSeaOrMatrixPrompt() {
        for(int variant : {0,1}){
            const auto r=replayNavigation<Navigation>(15*16+variant);
            QVERIFY2(r["error"].toString().isEmpty(),qPrintable(r["error"].toString()));
            QCOMPARE(r["stage"].toInt(),1);
        }
    }
    void dailyMatrixBeforeChallengeNeedsNoPartyHud() {
        const auto r=replayNavigation<Navigation>(16*16);
        QVERIFY2(r["error"].toString().isEmpty(),qPrintable(r["error"].toString()));
        QCOMPARE(r["stage"].toInt(),2);
        int esc=0, clicks=0;
        for(const auto &item:r["events"].toArray()){
            const auto e=item.toObject();
            if(e["down"].toBool()&&e["op"]=="key"&&e["code"].toInt()==41)++esc;
            if(e["down"].toBool()&&e["op"]=="button")++clicks;
        }
        QCOMPARE(esc,1);
        QCOMPARE(clicks,1);
        const auto incomplete=replayNavigation<Navigation>(16*16+1);
        QVERIFY(incomplete["error"].toString().contains("每日任务未开始"));
        QCOMPARE(incomplete["stage"].toInt(),0);
    }
    void dailySeaBeforeChallengeNeedsNeitherCountdownNorPartyHud() {
        for(int half : {0,1}){
            const auto r=replayNavigation<Navigation>(17*16+half);
            QVERIFY2(r["error"].toString().isEmpty(),qPrintable(r["error"].toString()));
            QCOMPARE(r["stage"].toInt(),2);
            int esc=0, clicks=0;
            int x=-1,y=-1;
            for(const auto &item:r["events"].toArray()){
                const auto e=item.toObject();
                if(e["down"].toBool()&&e["op"]=="key"&&e["code"].toInt()==41)++esc;
                if(e["op"]=="absolute"){x=e["x"].toInt();y=e["y"].toInt();}
                if(e["down"].toBool()&&e["op"]=="button"){
                    ++clicks;
                    QVERIFY(x>=200&&x<=230);
                    QVERIFY(y>=213&&y<=241);
                }
            }
            QCOMPARE(esc,1);
            QCOMPARE(clicks,1);
        }
        for(int missing : {2,3}){
            const auto r=replayNavigation<Navigation>(17*16+missing);
            QVERIFY(r["error"].toString().contains("每日任务未开始"));
            QCOMPARE(r["stage"].toInt(),0);
        }
    }
    void verifiedWorldMapOpensNoOverlayWithGenericClicks(){
        const auto clean=replayNavigation<Navigation>(18*16);
        QVERIFY2(clean["error"].toString().isEmpty(),qPrintable(clean["error"].toString()));
        QCOMPARE(clean["stage"].toInt(),1);
        for(const auto &event:clean["events"].toArray()){
            const auto e=event.toObject();
            QVERIFY(e["op"]!="button");
            if(e["op"]=="key")QCOMPARE(e["code"].toInt(),41);
        }
        const auto blocked=replayNavigation<Navigation>(18*16+1);
        QVERIFY(blocked["error"].toString().contains("未确认已进入游戏"));
        QCOMPARE(blocked["stage"].toInt(),0);
    }
    void workflows_data() {
        QTest::addColumn<int>("scenario");
        for (int i = 0; i < 13 * 16; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void workflows() {
        QFETCH(int, scenario);
        auto expected = replayNavigation<reference_navigation::Navigation>(scenario);
        auto actual = replayNavigation<Navigation>(scenario);
        if(scenario/16==5) {
            QCOMPARE(actual["sources"].toInt(),expected["sources"].toInt()+1);
            actual["sources"]=expected["sources"]; // Additional read-only reuse probe.
        }
        if ((scenario / 16 == 2 || scenario / 16 == 5) && expected["reads"].toInt() == 0) {
            // Navigation can probe the failed-challenge title before sending Escape.
            // Keep comparing the exact input timeline with the reference implementation.
            QJsonArray originalEvents;
            int probes = 0;
            for (const auto &event : actual["events"].toArray()) {
                const auto record = event.toObject();
                if (record.contains("read") && record["threshold"] == 0.72 &&
                    record["area"] == QJsonArray{224, 72, 192, 61}) {
                    ++probes;
                } else {
                    originalEvents.append(event);
                }
            }
            QCOMPARE(actual["reads"].toInt(), probes);
            actual["events"] = originalEvents;
            actual["reads"] = expected["reads"];
        }
        if(scenario/16==7 && scenario%8!=7) {
            QCOMPARE(actual["sources"].toInt(),expected["sources"].toInt()+1);
            QCOMPARE(actual["reads"].toInt(),expected["reads"].toInt()+1);
            QJsonArray input;
            for(const auto &event:actual["events"].toArray())
                if(!event.toObject().contains("read"))input.append(event);
            actual["events"]=input;actual["sources"]=expected["sources"];actual["reads"]=expected["reads"];
        }
        if(scenario/16==12) {
            // One isolated arrow on an otherwise blank frame cannot establish
            // a list ordinal. The scrolling image corpus exercises valid pages.
            QVERIFY(!actual["error"].toString().isEmpty());
            QCOMPARE(actual["stage"].toInt(),0);
            for(const auto &event:actual["events"].toArray())QVERIFY(event.toObject()["op"]!="button");
            return;
        }
        if (scenario >= 136 && scenario <= 143) {
            // Upstream now dismisses an overlapping waypoint selection and tries
            // another beacon instead of retrying the same hidden travel button.
            QCOMPARE(actual["error"], expected["error"]);
            QCOMPARE(actual["reads"].toInt(), 0);
            QCOMPARE(actual["stage"].toInt(), 2);
            QCOMPARE(actual["sources"].toInt(), 65);
            QVERIFY(qAbs(actual["time"].toDouble() - 7.48) < 1e-8);
            const auto events = actual["events"].toArray();
            QCOMPARE(events.size(), 6);
            QCOMPARE(events[0], expected["events"].toArray()[0]);
            QCOMPARE(events[1], expected["events"].toArray()[1]);
            QCOMPARE(events[2], expected["events"].toArray()[2]);
            QCOMPARE(events[3].toObject()["x"].toInt(), 38);
            QCOMPARE(events[3].toObject()["y"].toInt(), 180);
            QCOMPARE(events[4].toObject()["down"].toBool(), true);
            QCOMPARE(events[5].toObject()["down"].toBool(), false);
            QCOMPARE(actual["logged_in"], expected["logged_in"]);
            QCOMPARE(actual["retrying"], expected["retrying"]);
            return;
        }
        QVERIFY2(actual == expected,
                 qPrintable(
                     QString::fromUtf8(QJsonDocument(QJsonObject{{"expected", expected}, {"actual", actual}})
                                           .toJson(QJsonDocument::Compact))));
    }
    void streamedChallengeWithCursorOverlay() {
        const auto imagePath = qEnvironmentVariable("OKWW_DXGI_CHALLENGE_REPLAY");
        const auto modelDirectory = qEnvironmentVariable("OKWW_DXGI_CHALLENGE_OCR_MODELS");
        if (imagePath.isEmpty() || modelDirectory.isEmpty())
            QSKIP("Set OKWW_DXGI_CHALLENGE_REPLAY and OKWW_DXGI_CHALLENGE_OCR_MODELS");
        const auto frame = readImage(imagePath);
        QVERIFY(!frame.empty());
        const QSize size(frame.cols, frame.rows);
        QCOMPARE(size, QSize(1920, 1080));
        const QString root = OKWW_SOURCE_ROOT;
        Ocr ocr(modelDirectory);
        Templates templates(root + "/assets/coco_annotations.json");
        const cv::Mat loaded(size.height(), size.width(), CV_8UC3, cv::Scalar(17, 23, 31));
        const auto originalRegion = gameBox(frame, .64, .82, .99, .98);
        const auto footer = gameBox(frame, .62, .80, .935, .98);
        const auto levelWarning = gameBox(frame, .22, .4, .78, .57);
        const QRect visibleButton(1480, 957, 340, 72);
        std::optional<QVector<TextLine>> originalText, footerText, warningText;
        struct Replay {
            QVector<QPoint> clicks;
            QString error;
            bool readFooter = false;
        };
        const auto replay = [&](bool omitQuickSetup) {
            Replay result;
            QTemporaryDir directory;
            Profile profile(directory.path(), root + "/native/resources/catalog.json");
            NavigationClock clock;
            ExecutionGate gate;
            Execution execution(gate, gate.start(), clock);
            auto config = Config::defaults();
            config.set("capture.output_width", size.width());
            config.set("capture.output_height", size.height());
            config.set("kmbox.desktop_width", size.width());
            config.set("kmbox.desktop_height", size.height());
            QPoint cursor;
            Input input(config, size, true, [&](const QJsonObject &packet) {
                if (packet["op"] == "absolute")
                    cursor = {packet["x"].toInt(), packet["y"].toInt()};
                if (packet["op"] == "button" && !packet["down"].toBool())
                    result.clicks.append(cursor);
                return QJsonObject{};
            }, execution);
            TaskContext context(execution, input, templates, profile, [&] {
                return result.clicks.isEmpty() ? frame : loaded;
            }, [&](const cv::Mat &image, QRect area, double threshold) {
                if (image.data != frame.data)
                    return ocr.read(image, area, threshold);
                const bool isFooter = area == footer;
                if (!isFooter && area != originalRegion && area != levelWarning)
                    return ocr.read(image, area, threshold);
                auto &cache = isFooter ? footerText : (area == originalRegion ? originalText : warningText);
                if (!cache)
                    cache = ocr.read(image, area, threshold);
                auto lines = *cache;
                if (isFooter) {
                    result.readFooter = true;
                    if (omitQuickSetup)
                        lines.removeIf([](const TextLine &line) { return line.text == "快速编队"; });
                }
                return lines;
            });
            context.task = "FarmEchoTask";
            context.streamedCapture = true;
            context.desktopRecognitionMode = "remote";
            context.state->retryingStep = true;
            context.refresh();
            try {
                Navigation(context).startChallenge();
            } catch (const NavigationFailure &error) {
                result.error = QString::fromUtf8(error.what());
            }
            return result;
        };

        const auto recognized = replay(false);
        QVERIFY2(recognized.error.isEmpty(), qPrintable(recognized.error));
        QVERIFY(recognized.readFooter);
        QCOMPARE(recognized.clicks.size(), 1);
        QVERIFY(visibleButton.contains(recognized.clicks.first()));

        const auto unconfirmed = replay(true);
        QVERIFY(unconfirmed.readFooter);
        QCOMPARE(unconfirmed.error, QString("未识别到开始挑战按钮"));
        QVERIFY(unconfirmed.clicks.isEmpty());
    }
    void bookScroll_data() {
        QTest::addColumn<int>("scene");
        for (int i = 0; i < 1024; ++i)
            QTest::newRow(qPrintable(QString::number(i))) << i;
    }
    void bookScroll() {
        QFETCH(int, scene);
        const int serial = scene % 28 - 2, total = (scene / 4) % 25 - 1;
        const QVector<QVector<int>> groups{{}, {4, 5, 5, 7}, {0}, {-1, 5}, {1, 1, 1, 1}, {30, 0}};
        const double tops[]{.1, 424. / 2160, .85, .8806, -1, std::numeric_limits<double>::quiet_NaN()};
        const auto group = groups[(scene / 7) % groups.size()];
        const auto top = tops[(scene / 13) % 6];
        QString actualError, expectedError;
        double actual = 0, expected = 0;
        try {
            expected = reference_navigation::frozen_bookScrollPosition(serial, total, group, top);
        } catch (const std::exception &e) {
            expectedError = QString::fromUtf8(e.what());
        }
        try {
            actual = bookScrollPosition(serial, total, group, top);
        } catch (const std::exception &e) {
            actualError = QString::fromUtf8(e.what());
        }
        QCOMPARE(actualError, expectedError);
        QCOMPARE(actual, expected);
    }
};
QTEST_GUILESS_MAIN(NavigationContracts)
#include "test_navigation_contract.moc"
