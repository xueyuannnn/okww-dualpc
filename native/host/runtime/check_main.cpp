#include "raid_exit.hpp"
#include "matrix_start.hpp"
#include "matrix_resume.hpp"
#include "tower_screen.hpp"
#include "matrix_return.hpp"
#include "endgame_policy.hpp"
#include "ocr.hpp"
#include "release_version.hpp"
#include "navigation.hpp"
#include "wastes_portraits.hpp"
#include "workshop.hpp"
#include <QTemporaryDir>
#include <QFileInfo>
#include "backend.hpp"
#include "combat_vision.hpp"
#include "combat_session.hpp"
#include "echo_detector.hpp"
#include "capture.hpp"
#include "desktop.hpp"
#include "garden.hpp"
#include "daily.hpp"
#include "stamina.hpp"
#include "navigation.hpp"
#include <iostream>
#include <opencv2/videoio.hpp>
#include <cmath>
#include <optional>
using namespace okww;
using namespace okww::runtime;
namespace {
QJsonObject compareRgb(const cv::Mat &image, const cv::Mat &reference, const QString &region) {
    if (image.size() != reference.size() || image.type() != CV_8UC3 || reference.type() != CV_8UC3)
        fail("RGB 对比需要两张尺寸相同、已经对齐的图像");
    cv::Rect area(0, 0, image.cols, image.rows);
    if (!region.isEmpty()) {
        const auto fields = region.split(',');
        if (fields.size() != 4) fail("RGB 对比区域格式为 x,y,w,h");
        std::array<int, 4> values{};
        for (int i = 0; i < 4; ++i) {
            bool ok = false;
            values[i] = fields[i].toInt(&ok);
            if (!ok) fail("RGB 对比区域坐标必须为整数");
        }
        const auto [x,y,w,h] = values;
        if (x < 0 || y < 0 || w < 1 || h < 1 || x > image.cols - w || y > image.rows - h)
            fail("RGB 对比区域超出画面");
        area = {x,y,w,h};
    }
    std::array<std::array<uint64_t, 256>, 3> histogram{};
    uint64_t exact = 0;
    for (int y = area.y; y < area.y + area.height; ++y) {
        const auto *received = image.ptr<cv::Vec3b>(y), *original = reference.ptr<cv::Vec3b>(y);
        for (int x = area.x; x < area.x + area.width; ++x) {
            exact += received[x] == original[x];
            for (int channel = 0; channel < 3; ++channel)
                ++histogram[channel][std::abs(int(received[x][channel]) - int(original[x][channel]))];
        }
    }
    const uint64_t count = uint64_t(area.width) * area.height;
    QJsonArray mean, p95, peak;
    for (int channel : {2, 1, 0}) {
        uint64_t total = 0, seen = 0;
        int percentile = -1, maximum = 0;
        for (int delta = 0; delta < 256; ++delta) {
            const auto frequency = histogram[channel][delta];
            total += frequency * delta;
            seen += frequency;
            if (percentile < 0 && seen * 100 >= count * 95) percentile = delta;
            if (frequency) maximum = delta;
        }
        mean.append(double(total) / count);
        p95.append(percentile);
        peak.append(maximum);
    }
    return {{"region", QJsonArray{area.x, area.y, area.width, area.height}}, {"pixels", double(count)},
            {"exact_pixel_percent", 100. * exact / count}, {"mean_absolute_difference_rgb", mean},
            {"p95_absolute_difference_rgb", p95}, {"max_absolute_difference_rgb", peak}};
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationVersion(QString::fromLatin1(OKWW_RELEASE_VERSION));
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions(
        {{"root", "Resource root", "path"},
         {"models", "PP-OCR model directory", "path"},
         {"image", "Saved image to recognize (no capture/input)", "path"},
         {"report", "JSON report", "path"},
         {"capture-config", "Read-only capture using this dualpc.json; never connect a box", "path"},
         {"capture-seconds", "Capture diagnostic duration, 1 to 30 seconds (180 with sampling)", "seconds", "5"},
         {"capture-sample-ms", "Save up to 360 timed JPEG samples while capturing, 250 to 5000 ms", "ms"},
         {"desktop-targets", "List local monitors and windows without capturing or sending input"},
         {"feature", "Template to match", "name"},
         {"garden-scan", "Profile saved Garden template scan without issuing input"},
         {"echo", "Run original echo model on saved image"},
         {"combat", "Analyze saved combat HUD without issuing input"},
         {"combat-entry", "Replay combat entry on a saved image with recorded, simulated input only"},
        {"raid-roster-fixture", "Inspect raid downed portraits on an offline combat fixture", "portraits"},
         {"hud-probe", "Measure saved party marker matching without issuing input"},
         {"cloud", "Use browser-cloud visual rules for offline combat analysis"},
         {"streamed", "Use compressed desktop visual rules for offline combat analysis"},
         {"local-game", "Use native local desktop game recognition (saved images only)"},
         {"rgb24-card", "Use capture-card RGB24 visual rules (saved images only)"},
         {"garden", "Analyze saved weekly overview without issuing input"},
         {"daily", "Analyze saved daily overview without issuing input"},
         {"stamina", "Analyze saved resource counters without issuing input"}});
    parser.addOption({"raid-start-task", "With --combat, replay an exact high-difficulty startup on a saved frame", "TowerTask|WastesTask|MatrixTask"});
    parser.addOption({"weekly-level", "Analyze a saved weekly challenge difficulty and solo button", "level"});
    parser.addOption({"rgb-reference", "Compare --image with an aligned reference; channel results are R, G, B", "path"});
    parser.addOption({"rgb-region", "Only compare this RGB region", "x,y,w,h"});
    parser.addOption({"workshop-check", "Check portable workshop IPC and trusted fixture import in a temporary profile"});
    parser.addOption({"online-index", "With --workshop-check: read the public index only; never download remote scripts"});
    parser.addOption({"raid-screen-probe", "Read role slots in a saved raid screenshot without sending input", "sea|sea-picker|sea-map|matrix|tower-return|tower-formation|tower-entry|tower-startup-settlement"});
    parser.addOption({"video","Read an existing local video only; never connects to game or input","path"});
    parser.addOption({"video-at","Time in seconds for offline frame analysis","seconds","0"});
    parser.process(app);
    QJsonObject report{{"runtime", "Rust"}, {"frontend", "Qt / C++"}, {"hardware_input_sent", false}};
    try {
        const QString root = parser.value("root");
        const bool sampling = parser.isSet("capture-sample-ms");
        if(parser.isSet("video")&&(parser.isSet("image")||parser.isSet("capture-config")||
           parser.isSet("desktop-targets")||parser.isSet("workshop-check")||parser.isSet("online-index")))
            fail("录像离线回放不可与采集、设备、工坊或图片参数混用");
        if(parser.isSet("video-at")&&!parser.isSet("video"))fail("--video-at 需要本地录像");
        if (sampling && (!parser.isSet("capture-config") || parser.isSet("desktop-targets")))
            fail("--capture-sample-ms 仅适用于采集诊断");
        if (parser.isSet("online-index") && !parser.isSet("workshop-check"))
            fail("--online-index 只能配合 --workshop-check 使用");
        if (parser.isSet("workshop-check")) {
            if (parser.isSet("desktop-targets") || parser.isSet("capture-config") || parser.isSet("image"))
                fail("工坊自检不接受设备或游戏画面参数");
            const auto package = QCoreApplication::applicationDirPath();
            if (!root.isEmpty() && QFileInfo(root).canonicalFilePath() != QFileInfo(package).canonicalFilePath())
                fail("工坊自检仅允许验证同目录的完整包");
            const auto engine = workshopRoot(package);
            if (engine != package + "/workshop-engine" || workshopPython(package) != engine + "/runtime/python.exe" ||
                !QFile::exists(engine + "/workshop/bridge/workshop_manager.py"))
                fail("工坊兼容引擎或随包 Python 缺失");
            report["runtime"] = "C++ + separate Python workshop process";
            report["bundled_workshop"] = true;
            report["remote_code_executed"] = false;
            report["profile"] = "temporary test fixture";
            QTemporaryDir folder;
            if (!folder.isValid()) fail("无法创建工坊自检临时配置");
            const auto profile = folder.path();
            const auto catalog = workshopManage(package,profile,{{"op", "library"}});
            if (!catalog["entries"].isArray() || catalog["total"].toInt(-1) != 0)
                fail("新建临时目录未通过工坊读取校验");
            report["local_catalog"] = true;
            // Embedded, deterministic ZIP: team.json plus three inert local
            // subclasses (Baizhi/Mortefi/Verina). No external archive is accepted.
            const auto sample = QByteArray::fromBase64(
                "UEsDBBQAAAAIAAAAIQCV6lyqaAAAAH8AAAAJAAAAdGVhbS5qc29uLYqxCoNQDEV/JWQWqWvHblLabnUOGjFQX0peFLH03zXi"
                "ds8594fONOIV8EayDlLAQ82538ebTRJhAUiTD2pxet2bJkyikYPrrB9y7qCXxSfjaB3n1uTroikuTwVqD9jbzJZPX5UX/G9Q"
                "SwMEFAAAAAgAAAAhAGj43Hw9AAAATAAAAAkAAABCYWl6aGkucHlLK8rPVSguStZLzkgs0nNKzKzKyFTIzC3ILypRgPISixX8"
                "Eksyy1K5knMSi4uhwhoQMU0rLgUgKABKcAEAUEsDBBQAAAAIAAAAIQD3H+D5PAAAAE8AAAAKAAAATW9ydGVmaS5weUsrys9V"
                "KC5K1kvOSCzS880vKklNy1TIzC0AshRg3MRiBb/EksyyVK7knMTiYpi4BkRQ04pLAQgKgDJcAFBLAwQUAAAACAAAACEAmvwJ"
                "TD0AAABMAAAACQAAAFZlcmluYS5weUsrys9VKC5K1kvOSCzSC0stysxLVMjMLcgvKlGA8hKLFfwSSzLLUrmScxKLi6HCGhAx"
                "TSsuBSAoAEpwAQBQSwECFAAUAAAACAAAACEAlepcqmgAAAB/AAAACQAAAAAAAAAAAAAAgAEAAAAAdGVhbS5qc29uUEsBAhQA"
                "FAAAAAgAAAAhAGj43Hw9AAAATAAAAAkAAAAAAAAAAAAAAIABjwAAAEJhaXpoaS5weVBLAQIUABQAAAAIAAAAIQD3H+D5PAAA"
                "AE8AAAAKAAAAAAAAAAAAAACAAfMAAABNb3J0ZWZpLnB5UEsBAhQAFAAAAAgAAAAhAJr8CUw9AAAATAAAAAkAAAAAAAAAAAAA"
                "AIABVwEAAFZlcmluYS5weVBLBQYAAAAABAAEAN0AAAC7AQAAAAA="
            );
            QFile zip(profile + "/test.zip");
            if (!zip.open(QIODevice::WriteOnly) || zip.write(sample) != sample.size())
                fail("无法写入工坊自检夹具");
            zip.close();
            WorkshopFileSession session(package,profile);
            const auto imported = session.command({{"op","import"},{"path",zip.fileName()}});
            if (!imported["ok"].toBool()) fail("工坊本地导入失败");
            const auto checked = session.command({{"op","validate"},{"team",QJsonArray{"Baizhi","Mortefi","Verina"}}});
            if (!checked["valid"].toBool() || checked["checked"].toArray().size()!=3)
                fail("工坊本地导入后角色校验失败");
            report["import_checked_roles"] = 3;
            if (parser.isSet("online-index")) {
                const auto online = workshopManage(package,profile,{{"op","library_probe"}});
                if (online["variants"].toInt()<1 || online["teams"].toInt()<1)
                    fail("工坊索引没有可选队伍");
                report["public_index"] = online;
            }
        } else if (parser.isSet("desktop-targets")) {
            report["targets"] = desktopTargets();
        } else if (parser.isSet("capture-config")) {
            if (parser.isSet("image") || !parser.isSet("report"))
                fail("采集诊断需要 --report，且不能同时指定 --image");
            const auto path = parser.value("capture-config");
            if (!QFile::exists(path))
                fail("采集诊断配置文件不存在");
            bool samplingIntervalValid = false;
            const int sampleIntervalMs = sampling ? parser.value("capture-sample-ms").toInt(&samplingIntervalValid) : 0;
            if (sampling && (!samplingIntervalValid || sampleIntervalMs < 250 || sampleIntervalMs > 5000))
                fail("采集样本间隔须为 250 至 5000 毫秒的整数");
            bool valid = false;
            const auto seconds = parser.value("capture-seconds").toDouble(&valid);
            const int maximumSeconds = sampling ? 180 : 30;
            if (!valid || !std::isfinite(seconds) || seconds < 1 || seconds > maximumSeconds)
                fail(QString("采集诊断时间须为 1 至 %1 秒").arg(maximumSeconds));
            const auto config = Config::load(path);
            config.validateCapture();
            if (sampling && config.browserCloud())
                fail("定时采集样本仅支持采集卡和本机桌面截图");
            const auto folder = QFileInfo(parser.value("report")).absolutePath();
            std::optional<QTemporaryDir> sampleFolder;
            if (sampling) {
                if (!QDir().mkpath(folder))
                    fail("无法创建采集诊断目录");
                sampleFolder.emplace(QDir(folder).filePath("capture-samples-XXXXXX"));
                if (!sampleFolder->isValid())
                    fail("无法创建采集样本目录");
                sampleFolder->setAutoRemove(false);
            }
            QJsonArray available;
            if (config.s("capture.source") == "card") for (const auto &mode : modes(config))
                if (mode.width == config.n("capture.width") && mode.height == config.n("capture.height") &&
                    mode.fourcc == config.s("capture.fourcc"))
                    available.append(mode.json());
            report["advertised_modes"] = available;
            // Capture owns only the video device. No Backend/Controller is
            // created on this diagnostic path, even with a live box profile.
            Capture capture(config);
            capture.start();
            QElapsedTimer timer;
            timer.start();
            uint64_t last = 0, first = 0;
            int observed = 0;
            constexpr int sampleLimit = 360;
            const double durationMs = seconds * 1000;
            qint64 nextSampleMs = 0;
            QJsonArray samples;
            QString sampleError;
            while (timer.elapsed() < durationMs) {
                if (auto frame = capture.next(last)) {
                    if (!observed)
                        first = frame->sequence;
                    last = frame->sequence;
                    ++observed;
                    if (!sampling || samples.size() >= sampleLimit || !sampleError.isEmpty())
                        continue;
                    const qint64 elapsedMs = timer.elapsed();
                    if (elapsedMs < nextSampleMs || elapsedMs >= durationMs)
                        continue;

                    const auto sequence = QString::number(frame->sequence);
                    const auto name = QString("frame-%1ms-seq-%2.jpg").arg(elapsedMs, 6, 10, QChar('0')).arg(sequence);
                    try {
                        QSaveFile file(sampleFolder->filePath(name));
                        if (file.open(QIODevice::WriteOnly) && frameImage(*frame).save(&file, "JPEG", 90) && file.commit())
                            samples.append(QJsonObject{{"elapsed_ms", double(elapsedMs)}, {"file", name},
                                                       {"frame_sequence", sequence}});
                        else
                            sampleError = QString("无法保存采集样本 %1").arg(name);
                    } catch (const std::exception &error) {
                        sampleError = QString("无法保存采集样本 %1：%2").arg(name, errorText(error));
                    }
                    nextSampleMs = elapsedMs + sampleIntervalMs;
                }
            }
            if (sampleFolder) {
                QJsonObject sampleReport{{"directory", QFileInfo(sampleFolder->path()).fileName()},
                                         {"interval_ms", sampleIntervalMs},
                                         {"count", int(samples.size())},
                                         {"limit_reached", samples.size() == sampleLimit},
                                         {"frames", samples}};
                if (!sampleError.isEmpty())
                    sampleReport["error"] = sampleError;
                report["capture_samples"] = sampleReport;
            }
            report["actual"] = capture.actual();
            report["measured_fps"] = capture.fps();
            report["frames_observed"] = observed;
            report["elapsed_ms"] = timer.elapsed();
            report["frames_skipped_by_reader"] = double(observed ? last - first + 1 - observed : 0);
            const auto sample = capture.latest();
            const auto error = capture.error();
            capture.stop();
            if (!error.isEmpty() || !sample || !observed)
                fail(error.isEmpty() ? "未采集到有效画面" : error);
            if (!QDir().mkpath(folder))
                fail("无法创建采集诊断目录");
            const auto samplePath = folder + "/capture-frame.png";
            report["sample_saved"] = frameImage(*sample).save(samplePath);
            report["sample_path"] = samplePath;
            report["preview_valid"] = !previewImage(*sample).isNull();
            if (!report["sample_saved"].toBool() || !report["preview_valid"].toBool())
                fail("采集诊断画面转换或保存失败");
            if (!sampleError.isEmpty())
                fail(sampleError);
        } else {
            cv::Mat image;
            if(parser.isSet("video")){
                const QFileInfo file(parser.value("video"));
                const auto path=file.canonicalFilePath();
                const QStringList allowed{"mp4","mkv","mov","avi"};
                bool ok=false;const double seconds=parser.value("video-at").toDouble(&ok);
                if(!ok||!std::isfinite(seconds)||seconds<0.||seconds>14400.||
                   !file.isFile()||file.isSymLink()||path.isEmpty()||path.startsWith("//")||
                   !allowed.contains(file.suffix().toLower())||file.size()>4LL*1024*1024*1024)
                    fail("选择本机录像，并输入有效的回放秒数");
                cv::VideoCapture video(path.toUtf8().constData(),cv::CAP_FFMPEG);
                const double fps=video.get(cv::CAP_PROP_FPS),count=video.get(cv::CAP_PROP_FRAME_COUNT);
                if(!video.isOpened()||!std::isfinite(fps)||fps<1||fps>480)
                    fail("录像打不开或帧率无效");
                const auto frame=qRound64(seconds*fps);
                if((count>0&&frame>=count)||(frame>0&&!video.set(cv::CAP_PROP_POS_FRAMES,double(frame)))||
                   !video.read(image)||image.empty())fail("录像在指定秒数没有可读画面");
                report["source"]="offline_video";report["video_seconds"]=seconds;
                report["frame_index"]=frame;
                report["source_size"]=QJsonArray{image.cols,image.rows};
                if(parser.isSet("raid-screen-probe")&&image.cols<1280&&
                   std::abs(double(image.cols)/image.rows-16./9.)<.04){
                    cv::resize(image,image,{1280,720},0,0,cv::INTER_CUBIC);
                    report["enlarged_for_probe"]=true;
                    report["resolution_note"]="Compressed replay enlarged; tiny OCR/portrait details may require original capture";
                }
            }else image=readImage(parser.value("image"));
            report["image_size"] = QJsonArray{image.cols, image.rows};
            if (parser.isSet("rgb-reference"))
                report["rgb_comparison"] = compareRgb(image, readImage(parser.value("rgb-reference")), parser.value("rgb-region"));
            if (parser.isSet("hud-probe")) {
                Templates templates(root + "/assets/coco_annotations.json");
                QJsonArray probes;
                for (int slot=1;slot<=3;++slot)
                    for (double sigma:{.6,.9,1.5,2.2})
                        for (double scale:{.9,1.,1.1}) {
                            auto hit=templates.one(image,QString("char_%1_text").arg(slot),
                                {.threshold=0,.horizontal=.006,.vertical=.012,.grayscale=true,
                                 .templateScale=scale,.blurSigma=sigma});
                            probes.append(QJsonObject{{"slot",slot},{"sigma",sigma},{"scale",scale},
                                {"confidence",hit?hit->confidence:0}});
                        }
                report["hud_probes"]=probes;
            }
            if (parser.isSet("echo")) {
                EchoDetector detector(root + "/assets/echo_model/echo.onnx");
                QJsonArray cases;
                for (double threshold : {.3, .5, .8}) {
                    QJsonArray found;
                    for (const auto &item : detector.detect(image, threshold))
                        found.append(QJsonObject{{"name", item.name},
                                                 {"confidence", item.confidence},
                                                 {"box", QJsonArray{item.box.x(), item.box.y(),
                                                                    item.box.width(), item.box.height()}}});
                    cases.append(QJsonObject{{"threshold", threshold}, {"detections", found}});
                }
                report["echo"] = cases;
            }
            if (parser.isSet("feature")) {
                Templates templates(root + "/assets/coco_annotations.json");
                QJsonArray matches;
                for (const auto &name : parser.values("feature")) {
                    auto match = templates.one(image, name);
                    QJsonObject value{{"name", name}, {"found", bool(match)}};
                    if (match)
                        value["confidence"] = match->confidence;
                    matches.append(value);
                }
                report["features"] = matches;
            }
            if (parser.isSet("garden-scan")) {
                Templates templates(root + "/assets/coco_annotations.json");
                QElapsedTimer scan;
                scan.start();
                QJsonArray costs;
                for (const auto &name : templates.names()) {
                    if (!name.startsWith("garden_") || name == "garden_get_confirm_gray" ||
                        name == "garden_not_interested_confirm") continue;
                    MatchOptions options;
                    options.limit = 0;
                    if (name == "garden_not_interested") options.vertical = .4;
                    const auto began = scan.nsecsElapsed();
                    const auto matches = templates.find(image, name, options);
                    costs.append(QJsonObject{{"name", name}, {"ms", (scan.nsecsElapsed()-began)/1e6},
                                             {"matches", matches.size()}});
                }
                report["garden_scan"] = QJsonObject{{"elapsed_ms", scan.nsecsElapsed()/1e6}, {"templates", costs}};
            }
            std::unique_ptr<Ocr> ocr;
            if (parser.isSet("models")) {
                QElapsedTimer timer;
                timer.start();
                ocr = std::make_unique<Ocr>(parser.value("models"));
                report["ocr_load_ms"] = timer.elapsed();
                timer.restart();
                QJsonArray lines;
                for (const auto &line : ocr->read(image))
                    lines.append(line.json());
                report["ocr_ms"] = timer.elapsed();
                report["lines"] = lines;
            }
            if(parser.isSet("raid-screen-probe")){
                if(!ocr)fail("raid screen probe needs --models");
                QTemporaryDir temp;Profile profile(temp.path(),root+"/native/resources/catalog.json");
                const raid::Directory roster(profile.catalog()["characters"].toArray());
                if(parser.value("raid-screen-probe")=="matrix-return"){
                    const auto full=ocr->read(image,{},.8);
                    const auto words=raid::matrix::matrixProtocolWords(full,image.cols,image.rows,[&](const QRect &area){
                        constexpr double scale=1.6;
                        cv::Mat enlarged;
                        cv::resize(image(cv::Rect(area.x(),area.y(),area.width(),area.height())),
                                   enlarged,cv::Size{},scale,scale,cv::INTER_CUBIC);
                        auto focused=ocr->read(enlarged,{},.78);
                        QStringList names;
                        for(auto &line:focused){
                            line.box={area.x()+qRound(line.box.x()/scale),area.y()+qRound(line.box.y()/scale),
                                      qRound(line.box.width()/scale),qRound(line.box.height()/scale)};
                            names<<line.text;
                        }
                        report["matrix_protocol_crop"]=QJsonArray::fromStringList(names);
                        return focused;
                    });
                    const auto matrixHeader=raid::matrix::readProtocolHeader(words,image.cols,image.rows);
                    report["matrix_header"]=QJsonObject{{"title",matrixHeader.title},{"protocol",int(matrixHeader.mode)}};
                    raid::sea::Screen shell;
                    for(const auto &line:words){
                        const auto p=line.center();
                        shell<<raid::sea::Word{raid::sea::clean(line.text),{p.x()/image.cols,p.y()/image.rows}};
                    }
                    report["matrix_team_page"]=raid::exitflow::classify(shell).state==raid::exitflow::State::MatrixTeam;
                    report["matrix_start_objective"]=raid::sea::rayKeyObjective(shell);
                    report["matrix_start_prompt"]=raid::matrix::startAction(shell).has_value();
                    report["matrix_resume_shell"]=raid::matrix::resumeArenaShell(shell);
                    report["matrix_resume_account_confirmed"]=!raid::matrix::resumeArenaAccount(shell).isEmpty();
                    if(raid::sea::rayKeyObjective(shell)&&raid::matrix::startScreenSafe(shell))
                        if(const auto point=raid::matrix::keyMarker(image))
                            report["matrix_start_marker"]=QJsonArray{point->x(),point->y()};
                    report["matrix_blocking_dialog"]=raid::matrix::matrixBlockingDialog(words,image.cols,image.rows);
                    if(const auto terminal=raid::matrix::completedStableSettlementReturn(words,image.cols,image.rows);
                        terminal&&!raid::matrix::matrixBlockingDialog(words,image.cols,image.rows)){
                        report["matrix_stable_final_return"]=QJsonArray{terminal->x(),terminal->y()};
                        QStringList labels;
                        for(const auto &line:words)labels<<line.text;
                        const auto text=labels.join(' ');
                        const auto fullScore=matrixResultNumber(text,false);
                        const auto total=matrixResultNumber(text,true);
                        const auto focused=raid::matrix::isolatedStableFinalPartyScore(image.cols,image.rows,[&](const QRect &area,double scale){
                            cv::Mat enlarged;
                            cv::resize(image(cv::Rect(area.x(),area.y(),area.width(),area.height())),
                                       enlarged,cv::Size{},scale,scale,cv::INTER_CUBIC);
                            QStringList rows;
                            for(const auto &line:ocr->read(enlarged,{},.72))rows<<line.text;
                            return rows;
                        });
                        report["matrix_final_score_whole"]=fullScore.value_or(-1);
                        report["matrix_final_score_focused"]=focused.value_or(-1);
                        report["matrix_final_total"]=total.value_or(-1);
                    }
                    report["matrix_settlement"]=raid::matrix::matrixSettlementVisible(words,image.cols,image.rows,false)||
                        raid::matrix::matrixSettlementVisible(words,image.cols,image.rows,true);
                    for(bool stable:{false,true})if(const auto record=raid::matrix::keepMatrixRecord(words,image.cols,image.rows,stable)){
                        report["matrix_keep_record"]=QJsonObject{{"team",record->team},{"original_total",record->originalTotal},
                            {"cancel_xy",QJsonArray{record->cancel.x()/image.cols,record->cancel.y()/image.rows}}};
                        break;
                    }
                    for(bool stable:{false,true})if(const auto evidence=raid::matrix::readTeamProgressWithScore(words,image.cols,image.rows,stable,false,
                        [&](const QRect &area,double scale){
                            cv::Mat enlarged;
                            cv::resize(image(cv::Rect(area.x(),area.y(),area.width(),area.height())),
                                       enlarged,cv::Size{},scale,scale,cv::INTER_CUBIC);
                            QStringList reads;
                            for(const auto &line:ocr->read(enlarged,{},.72))reads<<line.text;
                            return reads;
                        })){
                        report["matrix_return"]=QJsonObject{{"total",evidence->total},{"team_score",evidence->partyScore},
                            {"team",evidence->team},{"enemy",evidence->enemy},{"stable",stable},{"account_confirmed",true}};
                        break;
                    }
                }else if(parser.value("raid-screen-probe")=="matrix-picker"){
                    using namespace raid::matrix;
                    Faces faces; faces.load(roster,Faces::directory(),true,true);
                    QJsonArray rows;
                    const auto read=[&](const QRect &area,double scale){
                        if(area.isEmpty())return QString{};
                        cv::Mat enlarged;
                        cv::resize(image(cv::Rect(area.x(),area.y(),area.width(),area.height())),
                                   enlarged,cv::Size{},scale,scale,cv::INTER_CUBIC);
                        QStringList words;
                        for(const auto &line:ocr->read(enlarged,{},.78))words<<line.text.trimmed();
                        return words.join(' ');
                    };
                    for(const auto &c:cards(image,faces)){
                        const auto a=read(rect(image,c.x+150,c.y+140,30,39),4.);
                        const auto b=read(rect(image,c.x+112,c.y+128,74,52),3.5);
                        const auto l=read(rect(image,c.x+55,c.y+186,131,40),3.5);
                        const int count=parseNumber(a,false);
                        rows<<QJsonObject{{"id",c.id},{"x",c.x},{"y",c.y},{"left",count>=0?count:parseNumber(b,false)},
                             {"level",parseNumber(l,true)},{"digit_ocr",a},{"badge_ocr",b},{"level_ocr",l}};
                    }
                    const auto full=ocr->read(image,{},.78);
                    QJsonArray exhausted;
                    for(const auto &c:depletedCards(image,faces,full,[&](const QRect &area){
                        return parseNumber(read(area,4.),false);
                    }))exhausted<<QJsonObject{{"id",c.id},{"x",c.x},{"y",c.y},{"left",0}};
                    report["matrix_depleted_cards"]=exhausted;
                    const auto scroll=scrollMarker(image);
                    report["matrix_card_tab"]=tab(image);
                    report["matrix_scroll"]=scroll.value_or(-1);
                    report["matrix_cards"]=rows;
                }else if(parser.value("raid-screen-probe")=="matrix-overview"){
                    report["matrix_stable_complete"]=raid::matrix::completedStableOverview(
                        [&](double l,double t,double r,double b,double scale){
                        const QRect area(QPoint(qRound(l*image.cols),qRound(t*image.rows)),
                                         QPoint(qRound(r*image.cols)-1,qRound(b*image.rows)-1));
                        QStringList lines;
                        if(scale<=1.)for(const auto &line:ocr->read(image,area,.55))lines<<line.text;
                        else{
                            cv::Mat enlarged;
                            cv::resize(image(cv::Rect(area.x(),area.y(),area.width(),area.height())),
                                       enlarged,cv::Size{},scale,scale,cv::INTER_CUBIC);
                            for(const auto &line:ocr->read(enlarged,{},.72))lines<<line.text;
                        }
                        return lines;
                    });
                }else if(parser.value("raid-screen-probe")=="daily-raid-handoff"){
                    raid::sea::Screen words;
                    for(const auto &word:ocr->read(image,{},.65)){
                        const auto pt=word.center();
                        words<<raid::sea::Word{raid::sea::clean(word.text),{pt.x()/image.cols,pt.y()/image.rows}};
                    }
                    const auto worldPrompt=raid::exitflow::classify(words);
                    using ExitState=raid::exitflow::State;
                    report["verified_game_menu"]=worldPrompt.state==ExitState::GameMenu ? "esc-menu" :
                        worldPrompt.state==ExitState::GameSettings ? "game-settings" : "none";
                    if(worldPrompt.state==raid::exitflow::State::WorldConfirm&&worldPrompt.click)
                        report["matrix_startup_world_exit_xy"]=QJsonArray{worldPrompt.click->x(),worldPrompt.click->y()};
                    const auto step=raid::exitflow::dailyExitStep(words);
                    report["daily_raid_exit"]=int(step.action);
                    report["daily_matrix_prestart_escape_cue"]=raid::matrix::dailyPrestartEscapeCue(words);
                    report["daily_sea_prestart_escape_cue"]=raid::exitflow::dailySeaArenaEscapeCue(words);
                    report["sea_record_review_visible"]=raid::sea::recordReviewVisible(words);
                    if(const auto record=raid::sea::recordOffer(words)){
                        report["sea_record_old"]=record->oldScore;
                        report["sea_record_new"]=record->newScore;
                        report["sea_record_landmark"]=record->landmark;
                        report["sea_record_same_six"]=raid::sea::sameRecordRoster(image);
                    }
                    report["raid_entry_world_map"]=raid::exitflow::overworldMap(words);
                    report["raid_entry_foreign_capture"]=raid::exitflow::remoteToolbarOrDesktop(words);
                    report["official_launcher_entry"]=raid::exitflow::officialLauncherEntry(words);
                    report["game_login_entry"]=raid::exitflow::gameLoginEntry(words);
                    for(const auto &[key,pattern]:std::array<std::pair<const char*,const char*>,5>{{
                        {"raid_entry_sea_regen","^再生海域$"},{"raid_entry_sea_forbidden","^禁忌海域$"},
                        {"raid_entry_tower_deep","^(深境区|深境區)$"},{"raid_entry_matrix_stable","^(稳态协议|穩態協議)$"},
                        {"raid_entry_matrix_singular","^(奇点扩张|奇點擴張)$"}}}){
                        if(const auto point=raid::exitflow::periodicPortal(words,pattern))
                            report[key]=QJsonArray{point->x(),point->y()};
                    }
                    if(const auto rayMarker=raid::matrix::keyMarker(image))
                        report["matrix_ray_marker"]=QJsonArray{rayMarker->x(),rayMarker->y()};
                    if(raid::matrix::resumeArenaShell(words)){
                        if(const auto closeCue=raid::matrix::nearKey(words,image)){
                            report["matrix_near_ray_key"]=QJsonArray{closeCue->position.x(),closeCue->position.y(),closeCue->meters};
                            raid::matrix::NearKeyApproach probe;
                            probe.step(*closeCue);
                            const auto action=probe.step(*closeCue);
                            report["matrix_near_action"]=int(action.action);
                            report["matrix_near_action_amount"]=action.amount;
                        }
                    }
                    if(step.click)report["daily_raid_exit_xy"]=QJsonArray{step.click->x(),step.click->y()};
                }else if(parser.value("raid-screen-probe")=="tower-formation"){
                    raid::matrix::Faces faces;
                    report["atlas_count"]=faces.load(roster,raid::matrix::Faces::directory(),true);
                    const auto observed=raid::tower::team(image,faces);
                    report["tower_team_known"]=observed.has_value();
                    report["tower_team"]=QJsonArray::fromStringList(observed.value_or(QStringList{}));
                    if(const auto thumb=raid::tower::rosterThumb(image)){
                        report["tower_roster_thumb"]=QJsonObject{{"y",thumb->top},{"end",thumb->bottom},
                            {"at_top",thumb->atTop()},{"at_bottom",thumb->atBottom()}};
                        raid::tower::RosterSweep sweep;
                        report["tower_search_first_step"]=int(sweep.next(thumb,"fixture"));
                    }
                    QJsonArray cards;
                    for(const auto &c:raid::matrix::cards(image,faces))
                        cards<<QJsonObject{{"id",c.id},{"x",c.x},{"y",c.y}};
                    report["tower_cards"]=cards;
                    QList<QPair<QString,QPointF>> labels;
                    for(const auto &line:ocr->read(image,{},.8)){
                        const auto pt=line.center();
                        if(pt.x()<image.cols*.39)labels<<qMakePair(line.text,QPointF(pt.x()/image.cols,pt.y()/image.rows));
                    }
                    QJsonArray labelled;
                    for(const auto &c:raid::tower::labelCards(image,faces,labels))
                        labelled<<QJsonObject{{"id",c.id},{"x",c.x},{"y",c.y}};
                    report["tower_label_cards"]=labelled;
                }else if(parser.value("raid-screen-probe")=="tower-entry"){
                    if(parser.isSet("capture-config")) fail("tower-entry only reads a saved picture");
                    raid::sea::Screen s;
                    for(const auto &line:ocr->read(image,{},.8)){
                        const auto pt=line.center();
                        s<<raid::sea::Word{raid::sea::clean(line.text),{pt.x()/image.cols,pt.y()/image.rows}};
                    }
                    const auto primary=raid::exitflow::towerArenaTitle(s);
                    raid::sea::Screen focused;
                    for(const auto &line:ocr->read(image,raid::exitflow::towerTitleCrop(image.cols,image.rows),.72)){
                        const auto pt=line.center();
                        focused<<raid::sea::Word{raid::sea::clean(line.text),{pt.x()/image.cols,pt.y()/image.rows}};
                    }
                    report["tower_title_crop_floor"]=raid::exitflow::towerArenaTitle(focused)
                        .value_or(raid::exitflow::TowerArena{}).floor+1;
                    if(!primary&&raid::exitflow::classify(s).state==raid::exitflow::State::Unknown)
                        s+=focused;
                    const auto title=raid::exitflow::towerArenaTitle(s);
                    const auto arena=raid::exitflow::towerArena(s);
                    report["tower_zone"]=title ? title->tower+1 : 0;
                    report["tower_floor"]=title ? title->floor+1 : 0;
                    report["tower_arena_confirmed"]=arena.has_value();
                    report["tower_start_confirmed"]=title && raid::exitflow::towerStartPrompt(s,*title);
                }else if(parser.value("raid-screen-probe")=="tower-startup-settlement"){
                    raid::sea::Screen s;
                    for(const auto &line:ocr->read(image,{},.8)){
                        const auto pt=line.center();
                        s<<raid::sea::Word{raid::sea::clean(line.text),{pt.x()/image.cols,pt.y()/image.rows}};
                    }
                    const auto next=raid::exitflow::towerStartupStep(s);
                    report["tower_startup_step"]=next?int(next->action):-1;
                    if(next)report["tower_startup_action_xy"]=QJsonArray{next->click.x(),next->click.y()};
                }else if(parser.value("raid-screen-probe")=="tower-return"){
                    raid::sea::Screen s;
                    for(const auto &line:ocr->read(image,{},.8)){
                        const auto pt=line.center();
                        s<<raid::sea::Word{raid::sea::clean(line.text),{pt.x()/image.cols,pt.y()/image.rows}};
                    }
                    report["tower_return_overview"]=raid::exitflow::towerReturnOverview(s);
                    report["tower_loading_progress"]=raid::exitflow::towerLoadingProgress(s);
                }else if(parser.value("raid-screen-probe")=="sea-picker"||parser.value("raid-screen-probe")=="sea-map"){
                    const bool mapTest=parser.value("raid-screen-probe")=="sea-map";
                    raid::sea::Screen s;
                    for(const auto &line:ocr->read(image,{},.8)){
                        const auto pt=line.center();
                        s<<raid::sea::Word{raid::sea::clean(line.text),{pt.x()/image.cols,pt.y()/image.rows}};
                    }
                    if(mapTest?!raid::sea::isMap(s):!raid::sea::isSelector(s))
                        fail("保存帧没有确认所要求的海墟界面");
                    SteadyClock clock;
                    ExecutionGate gate;
                    Execution exam(gate,gate.start(),clock);
                    Templates templates(root+"/assets/coco_annotations.json");
                    Input input(Config::defaults(),{image.cols,image.rows},false,[](auto command)->QJsonObject{
                        if(command["op"]!="release")fail("离线信物测试禁止输入");
                        return {};
                    },exam);
                    TaskContext context(exam,input,templates,profile,[&]{return image;},
                        [&](const auto &frame,auto area,double threshold){return ocr->read(frame,area,threshold);});
                    context.refresh();
                    if(mapTest){
                        s=raid::sea::enrichMapDigits(s,image.cols,image.rows,[&](const QRect &crop){
                            raid::sea::Screen digits;
                            for(const auto &line:context.textScaled(crop,.90,3.0)){
                                const auto pt=line.center();
                                digits<<raid::sea::Word{raid::sea::clean(line.text),{pt.x()/image.cols,pt.y()/image.rows}};
                            }
                            return digits;
                        });
                        QJsonArray scoped,cards;
                        for(const auto &word:s)if(word.scoped)scoped<<raid::sea::levelLabel(word.text);
                        for(int i=1;i<=raid::sea::endless;++i)if(const auto card=raid::sea::ship(s,i))
                            cards<<QJsonObject{{"level",i},{"scoped",card->scoped},{"landmark",card->name}};
                        report["map_scoped"]=scoped;report["map_cards"]=cards;
                        report["towards_seven"]=raid::sea::mapDirection(s,7);
                    }else{
                    const auto right=raid::sea::selectorName(s);
                    report["selector_title"]=right;
                    QJsonArray badgeRows,verifiedCards;
                    const auto visible=[&](int tier,QPointF pt){
                        return raid::sea::pickerCardStripe(tier,pt,image.cols,image.rows,[&](int x,int y){
                            const auto &bgr=image.at<cv::Vec3b>(y,x);
                            return std::array<int,3>{bgr[2],bgr[1],bgr[0]};
                        });
                    };
                    for(const auto &cell:raid::sea::readBank(s,visible)){
                        if(cell.visual)verifiedCards<<QJsonObject{{"tier",cell.tier},{"column",cell.column},{"label",cell.name}};
                        if(cell.tier>1)continue; // scoped digit validation, not infinity
                        const auto rect=raid::sea::selectorCountCrop(cell.at,image.cols,image.rows);
                        const auto scaled=context.textScaled(rect,.90,4.0);
                        const auto digit=scaled.size()==1?raid::sea::clean(scaled.front().text):QString{};
                        const int count=(digit=="0"||digit=="1"||digit=="2")?digit.toInt():-2;
                        const bool matches=raid::sea::cellFor({{},right,cell.tier,-1,2,0}, {cell}).has_value();
                        badgeRows<<QJsonObject{{"tier",cell.tier},{"column",cell.column},{"label",cell.name},
                            {"full_frame_count",cell.left.value_or(-2)},{"focused_count",count},{"matches_full_title",matches}};
                    }
                    report["selector_cards"]=badgeRows;
                    report["verified_card_geometry"]=verifiedCards;
                    report["has_carry"]=raid::sea::action(s,{"携带","攜带"}).has_value();
                    }
                }else if(parser.value("raid-screen-probe")=="sea"){
                    raid::sea::Screen s;
                    for(const auto &line:ocr->read(image,{},.8)){
                        const auto pt=line.center();
                        s<<raid::sea::Word{raid::sea::clean(line.text),{pt.x()/image.cols,pt.y()/image.rows}};
                    }
                    raid::sea::Portraits faces(temp.path(),roster);faces.update(image,s);
                    const auto layout=raid::sea::detail(s,{"急潮",{}},9);
                    QJsonArray rows;
                    for(int i=0;i<2;++i){
                        const double y=layout?layout->teamY[i]:i==0?.397:.726;
                        rows<<QJsonObject{{"y",y},{"ids",QJsonArray::fromStringList(faces.row(i,y))}};
                    }
                    report["raid_rows"]=rows;
                }else{
                    raid::matrix::Faces faces;
                    report["atlas_count"]=faces.load(roster,raid::matrix::Faces::directory(),true,true,
                        parser.value("raid-screen-probe")=="matrix-stable");
                    report["raid_rows"]=QJsonArray::fromStringList(raid::matrix::team(image,faces));
                    report["matrix_circuit_equipped"]=raid::matrix::filled(image);
                }
            }
            if (parser.isSet("daily") || parser.isSet("stamina") || parser.isSet("weekly-level")) {
                if (!ocr) fail("离线页面检查需要 --models");
                Templates templates(root + "/assets/coco_annotations.json");
                QTemporaryDir directory;
                Profile profile(directory.path(), root + "/native/resources/catalog.json");
                SteadyClock clock;
                ExecutionGate gate;
                Execution execution(gate, gate.start(), clock);
                Input input(Config::defaults(), {image.cols,image.rows}, false,
                    [](auto command)->QJsonObject {
                        if (command["op"]!="release") fail("离线图像检查禁止输入");
                        return {};
                    },execution);
                TaskContext context(execution,input,templates,profile,[&] { return image; },
                    [&](const auto &frame,auto area,double threshold) { return ocr->read(frame,area,threshold); });
                context.streamedCapture = parser.isSet("streamed") || parser.isSet("local-game");
                if (parser.isSet("rgb24-card")) context.cardFrameFormat = PixelFormat::BGR24;
                context.browserCapture = parser.isSet("cloud");
                if(parser.isSet("local-game")) {
                    context.desktopRecognitionMode="local";context.observeDesktopImage({});
                }
                context.refresh();
                if (parser.isSet("daily")) {
                    QJsonObject observation;
                    const auto progress=observeDailyProgress(context,&observation);
                    report["daily"]=QJsonObject{{"progress",progress.points},{"stamina",progress.stamina.value_or(-1)},
                        {"echo_needed",progress.echoNeeded ? QJsonValue(*progress.echoNeeded) : QJsonValue()},
                        {"observation",observation}};
                }
                if (parser.isSet("stamina")) {
                    const auto values=readStamina(context);
                    report["stamina"]=QJsonObject{{"current",values.current},{"reserve",values.reserve},{"total",values.total}};
                }
                if (parser.isSet("weekly-level")) {
                    const auto level = parser.value("weekly-level");
                    const auto match = domainDifficulty(context.text(.030, .113, .323, .660), level);
                    const auto button = soloDomainButton(context, level);
                    report["weekly_level"] = QJsonObject{{"label", match ? match->text : QString{}},
                        {"selected", match && selectedDomainDifficulty(context.frame, *match)},
                        {"solo_allowed", bool(button)}};
                }
            }
            if (parser.isSet("garden")) {
                if (!ocr) fail("周常图像检查需要 --models");
                Templates templates(root + "/assets/coco_annotations.json");
                QTemporaryDir directory;
                Profile profile(directory.path(), root + "/native/resources/catalog.json");
                SteadyClock clock;
                ExecutionGate gate;
                Execution execution(gate, gate.start(), clock);
                Input input(Config::defaults(), {image.cols, image.rows}, false,
                            [](auto command) -> QJsonObject {
                                if (command["op"] != "release") fail("离线图像检查禁止输入");
                                return {};
                            }, execution);
                TaskContext context(execution, input, templates, profile, [&] { return image; },
                    [&](const auto &frame, auto area, double threshold) { return ocr->read(frame, area, threshold); });
                context.refresh();
                QJsonArray probes;
                for (const auto area : {gameBox(image, .19, .83, .275, .90),
                                        gameBox(image, .16, .81, .30, .95),
                                        gameBox(image, .05, .78, .98, .97),
                                        gameBox(image, 0, 0, 1, 1)}) {
                    QJsonArray lines;
                    for (const auto &line : context.text(area)) lines.append(line.json());
                    probes.append(QJsonObject{{"area", QJsonArray{area.x(), area.y(), area.width(), area.height()}},
                                               {"lines", lines}});
                }
                Garden garden(context, root);
                const auto points = garden.weeklyProgress();
                report["garden"] = QJsonObject{{"progress", points ? QJsonValue(*points) : QJsonValue()},
                                                {"probes", probes}, {"observation", garden.weeklyObservation()}};
            }
            if (parser.isSet("combat") || parser.isSet("combat-entry")) {
                if (!ocr)
                    fail("战斗图像检查需要 --models");
                Templates templates(root + "/assets/coco_annotations.json");
                QTemporaryDir directory;
                Profile profile(directory.path(), root + "/native/resources/catalog.json");
                SteadyClock clock;
                ExecutionGate gate;
                Execution execution(gate, gate.start(), clock);
                QJsonArray simulatedInput;
                Input input(
                    Config::defaults(), {image.cols, image.rows}, false,
                    [&](auto command) -> QJsonObject {
                        if (command["op"] != "release" && !parser.isSet("combat-entry"))
                            fail("离线图像检查禁止输入");
                        if (command["op"] != "release") simulatedInput.append(command);
                        return {};
                    },
                    execution);
                TaskContext context(
                    execution, input, templates, profile, [&] { return image; },
                    [&](const auto &frame, auto area, double threshold) {
                        return ocr->read(frame, area, threshold);
                    });
                context.refresh();
                CombatVision vision(context, root + "/native/resources/characters.json");
                context.streamedCapture = parser.isSet("streamed") || parser.isSet("local-game");
                if (parser.isSet("rgb24-card")) context.cardFrameFormat = PixelFormat::BGR24;
                context.browserCapture = parser.isSet("cloud");
                if(parser.isSet("local-game")) {
                    context.desktopRecognitionMode="local";context.observeDesktopImage({});
                }
                auto hud = vision.party();
                QJsonArray chars;
                Concerto concerto;
                QJsonObject combat{{"party", hud.visible}, {"current", hud.current}, {"size", hud.size}};
                if(parser.isSet("raid-start-task")) {
                    const auto raidTask=parser.value("raid-start-task");
                    if(raidTask!="TowerTask"&&raidTask!="WastesTask"&&raidTask!="MatrixTask")
                        fail("Invalid raid startup replay task");
                    context.task=raidTask;
                    Navigation replayNavigation(context);
                    combat["raid_start_in_world"]=replayNavigation.inWorld();
                    combat["raid_start_in_realm"]=replayNavigation.inRealm();
                }
                if(context.streamedCapture) combat["hud"]=context.partyObservation;
                if (hud.visible) {
                    for (int i = 0; i < hud.size; ++i) {
                        auto identity = vision.character(i);
                        QJsonObject c{{"index", i}, {"recognized", bool(identity)}};
                        if (identity) {
                            c["class"] = identity->definition.className;
                            c["confidence"] = identity->confidence;
                        }
                        if (i == hud.current) {
                            CharacterState state;
                            state.ringIndex = identity ? identity->definition.element : -1;
                            c["concerto"] = concerto.detect(image, state);
                            c["element"] = state.ringIndex;
                        }
                        chars.append(c);
                    }
                    vision.refreshCooldowns(hud.current);
                    auto values = vision.cooldowns().value(hud.current).seconds;
                    combat["cooldowns"] =
                        QJsonObject{{"resonance", values[0]}, {"echo", values[1]}, {"liberation", values[2]}};
                }
                combat["characters"] = chars;
                if (hud.visible && parser.isSet("raid-roster-fixture")) {
                    const auto names=parser.value("raid-roster-fixture").split(',');
                    QJsonArray downed, afterTaps;
                    for(int i=0;i<hud.size && i<names.size();++i) {
                        if(vision.downedMember(i,names[i],true)) downed.append(i);
                        if(vision.downedMember(i,names[i],true,true)) afterTaps.append(i);
                    }
                    combat["raid_downed"]=downed;
                    combat["raid_downed_after_failed_switch"]=afterTaps;
                }
                combat["target"] = vision.hasTarget();
                combat["target_observation"] = vision.targetEvidence();
                combat["health"] = vision.healthBar(false);
                combat["health_in_combat"] = vision.healthBar(true);
                combat["shifted_health"] = vision.shiftedHealthBar();
                combat["low_boss_health"] = vision.lowBossHealth();
                combat["shielded_boss_health"] = vision.shieldedBossHealth();
                combat["death_dialog"] = vision.deathDialog();
                combat["system_run_dialog"] = systemRunDialogConfirmed(context.text(0,.7,.35,1,.65));
                const auto result = vision.challengeResult();
                combat["challenge_result"] = result ? (*result ? "success" : "failure") : "none";
                combat["mouse_forte"] = vision.forte(Forte::Mouse);
                combat["bar_forte"] = vision.forte(Forte::Bar);
                if (parser.isSet("combat-entry")) {
                    context.task="AutoCombatTask";
                    CombatSession session(context,root,directory.path());
                    combat["would_enter_combat"]=session.active();
                    combat["simulated_input"]=simulatedInput;
                }
                report["combat"] = combat;
            }
        }
        bool python = false;
        for (int minor = 8; minor <= 15; ++minor)
            python |= GetModuleHandleW(
                          reinterpret_cast<LPCWSTR>(QString("python3%1.dll").arg(minor).utf16())) != nullptr;
        python |= GetModuleHandleW(L"python3.dll") != nullptr;
        report["python_loaded"] = python;
        report["ok"] = !python;
    } catch (const std::exception &error) {
        report["ok"] = false;
        report["error"] = errorText(error);
    }
    if (parser.isSet("report"))
        writeJson(parser.value("report"), report);
    std::cout << QJsonDocument(report).toJson(QJsonDocument::Indented).constData();
    return report["ok"].toBool() ? 0 : 1;
}

