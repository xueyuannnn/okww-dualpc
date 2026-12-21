#include "window.hpp"
#include "axis_recorder.hpp"
#include "axis_task_trace.hpp"
#include "endgame_plan.hpp"
#include "team_store.hpp"
#include "profile.hpp"
#include "scheduler.hpp"
#include <QLocalServer>
#include <QLocalSocket>
#include <QCryptographicHash>
#include <QColor>
#include <shellapi.h>
using namespace okww;
namespace {
bool requestAdministratorLaunch() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    TOKEN_ELEVATION elevation{};
    DWORD returned = 0;
    const bool readable = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &returned);
    CloseHandle(token);
    if (!readable || elevation.TokenIsElevated)
        return false;

    QStringList quoted;
    for (const auto &argument : QCoreApplication::arguments().mid(1))
        quoted.append(runtime::Scheduler::quoteArgument(argument));
    const auto executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    const auto arguments = quoted.join(' ').toStdWString();
    return reinterpret_cast<INT_PTR>(
               ShellExecuteW(nullptr, L"runas", executable.c_str(), arguments.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
}
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    QCoreApplication::setApplicationName("OKWW-DualPC-Native-Dev");
    QGuiApplication::setApplicationDisplayName(product::title);
    QCoreApplication::setApplicationVersion(product::releaseVersion);
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOptions({{"root", "Native resources root", "path"},
                       {"data", "Isolated profile directory", "path"},
                       {"run-task", "Start a scheduled native task", "id"},
                       {"exit-after-task", "Exit after scheduled execution (nonzero on failure in a new session)"},
                       {"limit-seconds", "Maximum scheduled execution time; 0 is unlimited", "seconds", "0"},
                       {"review-views", "Capture native module views with an isolated offline profile (requires --smoke)"},
                       {"smoke", "Offline native UI check report", "path"}});
    parser.process(app);
    const bool review=parser.isSet("review-views");
    if(review && (!parser.isSet("smoke") || parser.isSet("run-task") || parser.isSet("data"))) return 2;
    app.setProperty("offlineReview",review);
    app.setProperty("interactiveRoleAtlas",!parser.isSet("smoke")&&!parser.isSet("run-task"));
    app.setProperty("previewRoleAtlas",review&&qEnvironmentVariable("OKWW_ROLE_QA")=="1");
    const bool unattended = parser.isSet("run-task") && parser.isSet("exit-after-task") && !parser.isSet("smoke");
    if (!parser.isSet("run-task") && !parser.isSet("smoke") && requestAdministratorLaunch())
        return 0;
    try {
        QString root = parser.value("root");
        if (root.isEmpty()) {
            QDir directory(QCoreApplication::applicationDirPath());
            for (int i = 0; i < 6; ++i) {
                if (directory.exists("native/resources/catalog.json")) {
                    root = directory.absolutePath();
                    break;
                }
                if (!directory.cdUp())
                    break;
            }
        }
        if (root.isEmpty() || !QFile::exists(root + "/assets/coco_annotations.json"))
            fail("缺少原生资源目录");
        if (update::installationBusy(root)) fail("软件正在安装更新，请稍候再打开。");
        QString data = parser.value("data");
        std::unique_ptr<QTemporaryDir> sample;
        if(review) {
            sample=std::make_unique<QTemporaryDir>();
            if(!sample->isValid())fail("不能创建验收临时目录");
            data=sample->path();
            if(const auto fixtures=qEnvironmentVariable("OKWW_ADVICE_REVIEW_FIXTURES");!fixtures.isEmpty()){
                const auto cache=data+"/cache/seasonal/encore-zh-Hans-Live-v1";
                if(!QDir().mkpath(cache))fail("不能建立配队验收缓存");
                for(const auto &name:QStringList{"whiwa.json","dpmatrix.json","dpmatrix-encounters.json"}){
                    const auto path=QDir(fixtures).filePath(name);
                    if(QFileInfo(path).size()<=0||QFileInfo(path).size()>528*1024||!QFile::copy(path,cache+"/"+name))
                        fail("配队验收缓存不可用："+name);
                }
            }
            runtime::Profile profile(data+"/configs-dualpc",root+"/native/resources/catalog.json");
            // Deliberately isolated examples. These are persisted through the
            // same catalog as normal usage; no gameplay, network or HID output.
            auto roster=profile.catalog()["characters"].toArray();
            QStringList names,ids;
            for(auto v:roster) {
                auto item=v.toObject(); auto name=item["name"].toString();
                if(!name.isEmpty() && !names.contains(name)){names<<name;ids<<item["id"].toString();}
            }
            // Align the example cast with the approved rosters. Never apply
            // sample data to a real profile, and resolve names from the catalog.
            const QStringList sampleCast{"Jiyan","Yinlin","Verina","Camellya","Sanhua","ShoreKeeper",
                                         "Jinhsi","Zhezhi","Baizhi","Changli","Encore","Mortefi"};
            for(int i=0;i<sampleCast.size();++i){
                const int j=ids.indexOf(sampleCast[i]);
                if(j>=i){ids.swapItemsAt(i,j);names.swapItemsAt(i,j);}
            }
            if(names.size()>=18) {
                // Reproduce the chosen squads in the temporary review's recent
                // list so all occupied characters are visible on its first page.
                QJsonObject reviewUi{{"endgame_recent_characters",QJsonArray::fromStringList(ids.mid(0,12))}};
                const auto reviewTone=qEnvironmentVariable("OKWW_UI_REVIEW_TONE");
                if(reviewTone=="blue"||reviewTone=="green"||reviewTone=="violet"){
                    reviewUi["theme"]="light";
                    reviewUi["light_tone"]=reviewTone;
                }
                writeJson(data+"/native-ui.json",reviewUi);
                auto team=[&](int n){return names.mid(n*3,3).join(',');};
                profile.set("TowerTask","Echo Tower Team",team(0));
                profile.set("TowerTask","Echo Tower Upper Team",team(1));
                profile.set("TowerTask","Resonance Tower Team",team(2));
                profile.set("TowerTask","Resonance Tower Upper Team",team(3));
                profile.set("TowerTask","Overdrive Tower Team",team(4));
                profile.set("TowerTask","Overdrive Tower Upper Team",team(5));
                // Isolated UI review: make the twelve floor assignments explicit.
                auto tower=runtime::raid::Plan::freshTower();
                for(int t=0;t<3;++t)for(int f=0;f<4;++f)
                    tower.setTowerCrew({},t,f,team(t*2+(f<2?1:0)));
                profile.set("TowerTask",runtime::raid::planKey,tower.encode());
                profile.set("WastesTask","Upper Half Team",team(0));
                profile.set("WastesTask","Lower Half Team",team(1));
                profile.set("MatrixTask","Team List",team(0)+";"+team(1)+";"+team(2)+";"+team(3));
                runtime::TeamStore teams(root,data);
                for(int i=0;i<4;++i)teams.createTeam(QJsonArray::fromStringList(ids.mid(3*i,3)));
                runtime::AxisRunRecorder recorder(data);
                const bool axisVideo=qEnvironmentVariableIntValue("OKWW_UI_REVIEW_AUTO_VIDEO")==1;
                recorder.beginRun("离线示例",ids.mid(0,3),0.,false,axisVideo);
                if(qEnvironmentVariableIntValue("OKWW_UI_REVIEW_TASK_TRACE")==1){
                    runtime::AxisTaskTrace trace;
                    trace.begin(data,"TowerTask",-4.);
                    trace.record(-2.,"逆境深塔","已确认楼层列表",17);
                    trace.record(-1.,"深塔编队","已核对三个队伍槽位",19);
                    trace.record(2.,"当前阶段","开始战斗",30);
                    trace.record(4.,"异常","未核实目标，停止发送指令",42,true);
                    recorder.linkTaskTrace(trace.id(),trace.began());
                    qApp->setProperty("reviewOfflineProbeFile",root+"/assets/controls/fake.png");
                }
                if(axisVideo){
                    QImage frame(640,360,QImage::Format_BGR888);
                    for(int i=0;i<48;++i){
                        frame.fill(QColor(36+i*2,65,122));
                        recorder.recordVideo(i*.10,i+1,frame);
                    }
                }
                for(int i=0;i<12;++i) {
                    int at=i/4;
                    if(i%4==0)recorder.recordEvent("switch",.4+i,{{"to",at+1},{"to_name",ids[at]},{"has_intro",at>0}});
                    recorder.recordEvent("skill_input",.65+i,{{"key",QStringList{"E","Q","R","A"}[i%4]},{"character",ids[at]},{"slot",at+1}});
                }
                recorder.finishRun(12.8,"离线示例 · 不含游戏画面");
            }
            // The demonstration uses the same first-run battle default as a new profile.
            profile.set("DailyTask2","Tacet Suppression Count",4);
            profile.set("DailyTask2","Additional Tasks to Run After Daily Task",QJsonArray{"Check Weekly Garden","Auto Farm all Nightmare Nest"});
            profile.set("FarmEchoTask2","Teleport to Boss","Boss Challenge");
            profile.set("FarmEchoTask2","Repeat Farm Count",10);
            profile.set("TacetTask2","Tacet Suppression Count",3);
            profile.set("ForgeryTask2","Forgery Challenge Count",2);
        }
        if (data.isEmpty())
            data = root + "/native-full-data";
        QDir().mkpath(data);
        if (!QFile::exists(data + "/dualpc.json"))
            writeJson(data + "/dualpc.json", Config::defaults().json);
        data = QDir(data).absolutePath();
        const auto socketName =
            "okww-native-" +
            QString::fromLatin1(
                QCryptographicHash::hash(data.toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex());
        bool validLimit = false;
        const auto limit = parser.value("limit-seconds").toDouble(&validLimit);
        if (!validLimit || !std::isfinite(limit) || limit < 0 || limit > 604800)
            fail("任务运行时限无效");
        QLockFile lock(data + "/.native-session.lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock()) {
            QLocalSocket socket;
            socket.connectToServer(socketName);
            if (!socket.waitForConnected(3000))
                fail("此配置目录已打开，但现有窗口尚未就绪");
            socket.write(QJsonDocument(QJsonObject{{"op", parser.isSet("run-task") ? "run" : "show"},
                                                   {"task", parser.value("run-task")},
                                                   {"exit_after", parser.isSet("exit-after-task")},
                                                   {"limit", limit}})
                             .toJson(QJsonDocument::Compact) +
                         '\n');
            socket.flush();
            QElapsedTimer deadline;
            deadline.start();
            while (!socket.canReadLine()) {
                if (deadline.elapsed() >= 3000 || !socket.waitForReadyRead(int(3000 - deadline.elapsed())))
                    fail("现有窗口未确认计划请求");
                if (socket.bytesAvailable() > 65536)
                    fail("现有窗口返回内容过大");
            }
            const auto reply = QJsonDocument::fromJson(socket.readLine()).object();
            return reply["ok"].toBool() ? 0 : 3;
        }
        Window window(root, data, {});
        if (unattended)
            app.setQuitOnLastWindowClosed(false);
        QObject::connect(&window, &Window::exitAccepted, &app, [&] {
            app.exit(window.unattendedExitCode());
        }, Qt::QueuedConnection);
        QLocalServer server;
        server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!review && !server.listen(socketName))
            fail("无法创建当前配置的本地任务入口");
        QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
            while (auto socket = server.nextPendingConnection()) {
                auto pending = std::make_shared<QByteArray>();
                QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QLocalSocket::readyRead, &window, [&, socket, pending] {
                    pending->append(socket->readAll());
                    if (pending->size() > 65536) {
                        socket->abort();
                        return;
                    }
                    if (!pending->contains('\n'))
                        return;
                    const auto request =
                        QJsonDocument::fromJson(pending->left(pending->indexOf('\n'))).object();
                    bool accepted = false;
                    if (request["op"] == "show") {
                        window.showNormal();
                        window.raise();
                        window.activateWindow();
                        accepted = true;
                    } else if (request["op"] == "run" && request["task"].isString() &&
                               request["exit_after"].isBool() && request["limit"].isDouble())
                        try {
                            accepted = window.scheduledStart(request["task"].toString(),
                                                             request["exit_after"].toBool(),
                                                             request["limit"].toDouble());
                        } catch (const std::exception &e) {
                            qWarning().noquote() << errorText(e);
                        }
                    socket->write(
                        QJsonDocument(QJsonObject{{"ok", accepted}}).toJson(QJsonDocument::Compact) + '\n');
                    socket->disconnectFromServer();
                });
            }
        });
        if(review) {
            window.setAttribute(Qt::WA_ShowWithoutActivating);
            window.setAttribute(Qt::WA_DontShowOnScreen);
            const auto geometry=qEnvironmentVariable("OKWW_UI_REVIEW_SIZE").toLower().split('x');
            QSize size(1600,900);
            if(geometry.size()==2){
                const int w=geometry.at(0).toInt(),h=geometry.at(1).toInt();
                if(w>=1000&&w<=2560&&h>=680&&h<=1440)size={w,h};
            }
            if(qEnvironmentVariable("OKWW_UI_REVIEW_STATE")!="default")window.resize(size);
        }
        const auto reviewState=review?qEnvironmentVariable("OKWW_UI_REVIEW_STATE"):QString{};
        if(reviewState=="maximized")window.showMaximized();
        else if(reviewState=="fullscreen")window.showFullScreen();
        else window.show();
        if (parser.isSet("smoke"))
            window.smoke(parser.value("smoke"), false);
        else if (parser.isSet("run-task"))
            QTimer::singleShot(0, &window, [&] {
                if (unattended)
                    window.startUnattendedTask(parser.value("run-task"), limit);
                else if (!window.scheduledStart(parser.value("run-task"), false, limit))
                    qWarning() << "计划任务未能启动";
            });
        return app.exec();
    } catch (const std::exception &e) {
        qCritical().noquote() << errorText(e);
        if (!parser.isSet("smoke") && !unattended)
            QMessageBox::critical(nullptr, product::displayName, errorText(e));
        return 1;
    }
}
