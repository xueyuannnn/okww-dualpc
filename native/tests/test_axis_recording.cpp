#include "runtime/axis_feedback.hpp"
#include "runtime/axis_video_writer.hpp"
#include "runtime/axis_task_trace.hpp"
#include <opencv2/videoio.hpp>
#include "runtime/input.hpp"
#include "../ui/axis_diagnostics.hpp"
#include <QCoreApplication>
#include <QThreadPool>
#include <limits>

// Only synthetic card frames, a fake clock and an in-memory input transport.
// No physical HID, credentials, OS keyboard listener or network are used.
namespace okww::runtime {
struct InputContractAccess {
    static void watch(Input &input, Input::TransportObserver observe) {
        input.combatObserver_ = std::move(observe);
    }
};
} // namespace okww::runtime

using namespace okww;
using namespace okww::runtime;
namespace {
struct TestClock final : Clock {
    double time = 100;
    double now() const override { return time; }
    void sleep(double seconds) override { time += seconds; }
};
QJsonObject matching(const QJsonObject &run, const QString &type, int n = 0) {
    for (const auto &event : run["events"].toArray())
        if (event.toObject()["type"] == type && !n--) return event.toObject();
    return {};
}
int count(const QJsonObject &run, const QString &type) {
    int result = 0;
    for (const auto &event : run["events"].toArray()) result += event.toObject()["type"] == type;
    return result;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    int checks = 0;
#define CHECK(test) do { if (!(test)) { qCritical() << "FAIL" << __LINE__ << #test; return 1; } ++checks; } while (false)
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto root = dir.path();
    CHECK(AxisRunRecorder::options(root).enabled);
    CHECK(!AxisRunRecorder::options(root).evidence);
    CHECK(AxisRunRecorder::saveOptions(root, {false, true}));
    CHECK(!AxisRunRecorder::options(root).enabled && !AxisRunRecorder::options(root).evidence);
    CHECK(AxisRunRecorder::saveOptions(root, {true, true}));
    CHECK(AxisRunRecorder::options(root).evidence);
    CHECK(AxisRunRecorder::listRuns(root).isEmpty());
    const QStringList party{"alphaSecret", "betaSecret", "gammaSecret"};
    AxisRunRecorder recorder(root);
    TestClock clock;
    ExecutionGate gate;
    Execution execution(gate, gate.start(), clock);
    bool reject = false;
    int forwarded = 0;
    Input input(Config::defaults(), {1920,1080}, false, [&](QJsonObject command) {
        ++forwarded;
        if (reject && command["op"] == "key") return QJsonObject{{"ok", false}};
        return QJsonObject{{"ok", true}};
    }, execution);
    {
        QTemporaryDir clips;
        CHECK(clips.isValid());
        CHECK(AxisRunRecorder::options(clips.path()).video);
        CHECK(AxisRunRecorder::saveOptions(clips.path(),{true,false,false}));
        CHECK(!AxisRunRecorder::options(clips.path()).video);
        AxisRunRecorder rolling(clips.path());
        QImage video(640,360,QImage::Format_BGR888);video.fill(QColor(50,100,140));
        auto record=[&](double base,bool frames){
            rolling.beginRun("离线录像验收",party,base,false,true);
            if(frames)for(int i=0;i<16;++i)rolling.recordVideo(base+i*.09,i+1,video);
            return rolling.finishRun(base+1.6,"完成");
        };
        const auto older=record(1.,true);
        const auto before=AxisVideoWriter::clip(clips.path(),older);
        CHECK(!before.isEmpty());
        const auto first=record(10.,true);
        const auto firstClip=AxisVideoWriter::clip(clips.path(),first);
        CHECK(!firstClip.isEmpty()&&firstClip!=before&&!QFileInfo::exists(before));
        CHECK(AxisVideoWriter::clip(clips.path(),older).isEmpty());
        {
            cv::VideoCapture stream(firstClip.toUtf8().constData(),cv::CAP_FFMPEG);
            cv::Mat decoded;CHECK(stream.read(decoded)&&decoded.rows==360&&decoded.cols==640);
            CHECK(std::abs(stream.get(cv::CAP_PROP_FPS)-12)<.1);
        }
        CHECK(!record(20.,false).isEmpty());
        CHECK(AxisVideoWriter::clip(clips.path(),first)==firstClip);
        CHECK(AxisVideoWriter::save(clips.path(),first));
        bool pinned=false;
        const auto saved=AxisVideoWriter::clip(clips.path(),first,&pinned);
        CHECK(pinned&&QFileInfo::exists(saved)&&saved!=firstClip);
        const auto second=record(30.,true);
        CHECK(AxisVideoWriter::latestRun(clips.path())==QFileInfo(second).fileName());
        CHECK(!QFileInfo::exists(firstClip)&&AxisVideoWriter::clip(clips.path(),first)==saved);
        const auto archived=AxisVideoWriter::savedRuns(clips.path());
        CHECK(archived.size()==1&&AxisRunRecorder::loadRun(archived[0])["task"]=="离线录像验收");
        CHECK(AxisVideoWriter::clip(clips.path(),archived[0])==saved);
    }
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid());
        AxisTaskTrace task;
        task.begin(tmp.path(),"AutoCombatTask",5.);
        CHECK(task.id().isEmpty());
        task.begin(tmp.path(),"TowerTask",100.);
        CHECK(!task.id().isEmpty()&&task.began()==100.);
        task.record(101.,"深塔编队","等待 卡片",10);
        task.record(102.,"深塔编队","等待 卡片",11);
        task.record(104.,"异常","UID: 12345678 E:/private/profiles/settings.json",14,true);
        const auto recovered=AxisTaskTrace::read(tmp.path(),task.id());
        const auto rows=recovered["events"].toArray();
        CHECK(rows.size()==3);
        CHECK(rows[1].toObject()["t"]==1.);
        CHECK(!rows[2].toObject()["detail"].toString().contains("12345678"));
        CHECK(!rows[2].toObject()["detail"].toString().contains("private"));
        CHECK(AxisTaskTrace::recent(tmp.path()).size()==1);
        CHECK(AxisTaskTrace::read(tmp.path(),"../private").isEmpty());
        AxisRunRecorder combat(tmp.path());
        combat.beginRun("TowerTask",party,105.);
        combat.linkTaskTrace(task.id(),task.began());
        const auto rec=AxisRunRecorder::loadRun(combat.finishRun(108.,"结束"));
        CHECK(rec["task_trace_id"].toString()==task.id()&&rec["task_trace_offset"]==5.);
    }
    QImage frame(64, 48, QImage::Format_BGR888);
    frame.fill(QColor(90, 61, 170));
    QJsonObject read{{"valid", true}, {"hud", true}, {"party_size", 3}, {"slot", 1},
                     {"locked", true}, {"health", QJsonValue(QJsonValue::Null)}};
    recorder.beginRun("privateTask", party, clock.now());
    recorder.recordScreen(clock.now(), 1, 5, 1, read);
    CHECK(!recorder.recordEvidence(clock.now(), 1, 5, frame));
    const auto noFrames = recorder.finishRun(clock.now(), "privateReason");
    CHECK(AxisRunRecorder::loadRun(noFrames)["picture_count"].toInt() == 0);
    recorder.beginRun("privateTask", party, clock.now(), true);
    InputContractAccess::watch(input, [&](const auto &command) {
        recorder.recordInput(clock.now(), command, command["code"] == 8 ? "resonance" : "");
    });
    recorder.beginSegment(clock.now(), 1);
    input.key("e", .02);
    input.workshopCommand({{"op", "key"}, {"code", 31}, {"down", true}, {"hidden", "secretField"}});
    input.workshopCommand({{"op", "key"}, {"code", 31}, {"down", false}});
    input.click({}, .03, "left");
    input.text("PRIVATE");
    reject = true;
    input.key("z");
    reject = false;
    CHECK(forwarded >= 20);
    InputContractAccess::watch(input, [](const auto &) { throw std::runtime_error("probe"); });
    input.key("a");
    InputContractAccess::watch(input, {});
    recorder.recordScreen(101, 1, 10, 1, read);
    CHECK(!recorder.recordEvidence(101, 1, 9, frame));
    CHECK(!recorder.recordEvidence(101, 2, 10, frame));
    CHECK(recorder.recordEvidence(101, 1, 10, frame));
    frame.fill(Qt::white);
    CHECK(!recorder.recordEvidence(101, 1, 10, frame));
    read["slot"] = 2;
    recorder.recordScreen(102, 1, 11, 1, read);
    recorder.recordScreen(102.1, 1, 11, 1, read);
    recorder.recordScreen(102.2, 1, 12, 1, read);
    recorder.recordSwitch(102.2, 2, 1, 12, "native", true);
    recorder.endSegment(102.3, true);
    recorder.beginSegment(103, 2);
    recorder.recordEvent("log", 103.1, {{"message", "C:/private/secretField"}, {"password", "privateToken"}});
    recorder.recordSwitch(104, 1, 1, 15, "workshop");
    recorder.endSegment(104.1, true);
    recorder.beginSegment(104.2, 1);
    read["hud"] = false;
    recorder.recordScreen(105, 1, 16, 1, read);
    CHECK(!recorder.recordEvidence(105, 1, 16, frame));
    recorder.recordEvent("interrupt", 105.1, {{"reason", "privateError"}});
    recorder.recordEvent("log", 104.9);
    recorder.recordEvent("log", std::numeric_limits<double>::quiet_NaN());
    const auto path = recorder.finishRun(106, "privateReason");
    CHECK(!path.isEmpty() && path != noFrames && !recorder.active());
    CHECK(recorder.finishRun(106).isEmpty());
    auto run = AxisRunRecorder::loadRun(path);
    CHECK(run["axis_schema"] == 2 && run["clock"] == "monotonic_seconds");
    CHECK(run["duration"] == 6 && run["clock_corrections"] == 2);
    CHECK(run["switch_count"] == 2 && run["intro_count"] == 1);
    CHECK(run["lap_count"] == 2 && run["segment_count"] == 3);
    CHECK(run["picture_count"] == 1);
    CHECK(matching(run,"lap_end")["returned"].toBool());
    CHECK(!matching(run,"lap_end",1)["returned"].toBool());
    CHECK(matching(run,"switch")["source"] == "native");
    CHECK(matching(run,"switch",1)["source"] == "workshop");
    CHECK(matching(run,"screen_read")["health"].isNull());
    CHECK(count(run,"skill_input") == 2 && count(run,"key_input") == 2 && count(run,"mouse_input") == 2);
    CHECK(matching(run,"skill_input")["down"].toBool() && !matching(run,"skill_input",1)["down"].toBool());
    CHECK(matching(run,"skill_input")["key"] == "E" && matching(run,"key_input")["key"] == "2");
    CHECK(!matching(run,"key_input").contains("hidden"));
    CHECK(axis::diagnose(run).findings.size() == 2);
    CHECK(AxisRunRecorder::listRuns(root, 20, true).size() == 2);
    CHECK(!AxisRunRecorder::listRuns(root, 20, true).first().contains("events"));
    CHECK(AxisRunRecorder::listRuns(root).first().contains("events"));
    run["path"] = path;
    const auto picture = matching(run,"frame_evidence");
    const auto image = AxisRunRecorder::evidenceImage(root, run, picture);
    CHECK(!image.isNull() && image.size() == frame.size() && image.pixelColor(7,7) == QColor(90,61,170));
    auto bad = picture;
    bad["sha256"] = "wrong";
    CHECK(AxisRunRecorder::evidenceBytes(root,run,bad).isEmpty());
    bad = picture;
    bad["picture"] = "../escape";
    CHECK(AxisRunRecorder::evidenceBytes(root,run,bad).isEmpty());
    auto foreign = run;
    foreign["_temporary"] = true;
    CHECK(AxisRunRecorder::evidenceBytes(root,foreign,picture).isEmpty());
    foreign["path"] = root + "/elsewhere.json";
    foreign.remove("_temporary");
    CHECK(AxisRunRecorder::evidenceBytes(root,foreign,picture).isEmpty());
    const auto report = axisFeedbackReport(run);
    const auto safe = QJsonDocument(report).toJson().toLower();
    CHECK(!safe.contains("secret") && !safe.contains("private") && !safe.contains("sha256") && !safe.contains(".png"));
    CHECK(matching(report,"skill_input")["key"] == "E");
    CHECK(matching(report,"log").size() == 4);
    CHECK(matching(report,"switch")["to"] == 2);
    QString error;
    CHECK(!exportAxisFeedback(root,run,root+"/bad.json",false,error));
    CHECK(!exportAxisFeedback(root,foreign,root+"/bad.zip",true,error));
    for (const bool withImages : {false,true}) {
        const auto destination = root + (withImages ? "/with.zip" : "/without.zip");
        CHECK(exportAxisFeedback(root,run,destination,withImages,error));
        QFile archive(destination);
        CHECK(archive.open(QIODevice::ReadOnly));
        const auto bytes = archive.readAll();
        CHECK(bytes.startsWith("PK\x03\x04") && bytes.contains("axis.json") && bytes.contains("PK\x05\x06"));
        CHECK(!bytes.contains("native.log") && !bytes.contains("workshop.log"));
        CHECK(bytes.contains("frame-01.png") == withImages);
    }
    CHECK(AxisRunRecorder::loadRun(path).value("events") == run.value("events"));
    // Old events remain readable and do not require evidence metadata.
    QFile legacy(AxisRunRecorder::directory(root) + "/run-legacy.json");
    CHECK(legacy.open(QIODevice::WriteOnly));
    legacy.write(R"({"events":[{"t":0,"type":"combat_start"}],"duration":2})");
    legacy.close();
    CHECK(AxisRunRecorder::listRuns(root,12,true).size() == 3);
    recorder.beginRun("bound",party,0);
    for (int i=0; i<AxisRunRecorder::MaxEvents+5; ++i) recorder.recordInput(i,{{"op","key"},{"code",5},{"down",true}});
    const auto capped=AxisRunRecorder::loadRun(recorder.finishRun(40000));
    CHECK(capped["events"].toArray().size() == AxisRunRecorder::MaxEvents + 1);
    CHECK(capped["dropped_events"].toInt() == 6 && capped["events"].toArray().last().toObject()["type"] == "combat_end");
    CHECK(capped["duration"] == 40000);
    qInfo() << "Axis recording checks passed:" << checks;
    return 0;
}
