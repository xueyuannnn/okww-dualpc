#include "ocr.hpp"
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
    QCommandLineParser parser;
    parser.addHelpOption();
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
         {"hud-probe", "Measure saved party marker matching without issuing input"},
         {"cloud", "Use browser-cloud visual rules for offline combat analysis"},
         {"streamed", "Use compressed desktop visual rules for offline combat analysis"},
         {"local-game", "Use native local desktop game recognition (saved images only)"},
         {"rgb24-card", "Use capture-card RGB24 visual rules (saved images only)"},
         {"garden", "Analyze saved weekly overview without issuing input"},
         {"daily", "Analyze saved daily overview without issuing input"},
         {"stamina", "Analyze saved resource counters without issuing input"}});
    parser.addOption({"weekly-level", "Analyze a saved weekly challenge difficulty and solo button", "level"});
    parser.addOption({"rgb-reference", "Compare --image with an aligned reference; channel results are R, G, B", "path"});
    parser.addOption({"rgb-region", "Only compare this RGB region", "x,y,w,h"});
    parser.process(app);
    QJsonObject report{{"runtime", "Rust"}, {"frontend", "Qt / C++"}, {"hardware_input_sent", false}};
    try {
        const QString root = parser.value("root");
        const bool sampling = parser.isSet("capture-sample-ms");
        if (sampling && (!parser.isSet("capture-config") || parser.isSet("desktop-targets")))
            fail("--capture-sample-ms 仅适用于采集诊断");
        if (parser.isSet("desktop-targets")) {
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
            auto image = readImage(parser.value("image"));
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
