#pragma once
#include "reference_stamina.hpp"
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include "../host/runtime/diagnostics.hpp"
namespace okww::runtime::stamina_actions_test {
struct ClockProbe : Clock {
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
template <bool Rust> QJsonObject cube(int scene, int reserveGain = 0) {
    using Budget = std::conditional_t<Rust, CubeBudget, reference_stamina::CubeBudget>;
    const auto root = QString(OKWW_SOURCE_ROOT);
    QTemporaryDir directory;
    Templates templates(root + "/assets/coco_annotations.json");
    Profile profile(directory.path(), root + "/native/resources/catalog.json");
    profile.set("Monthly Card Config", "Check Monthly Card", false);
    ClockProbe clock;
    ExecutionGate gate;
    Execution execution(gate, gate.start(), clock);
    clock.tick = [&] {
        if ((scene & 64) && clock.time > 2)
            gate.stop();
    };
    QJsonArray events;
    QPointF mouse;
    bool dialog = (scene & 1) != 0;
    int current = (scene % 4) * 40, reserve = 25, stock = scene % 10, confirmations = 0, sources = 0, reads = 0;
    Input input(
        Config::defaults(), {1920, 1080}, true,
        [&](QJsonObject event) {
            event["time"] = clock.time;
            events.append(event);
            if (event["op"] == "absolute")
                mouse = {event["x"].toDouble(), event["y"].toDouble()};
            if (event["op"] == "button" && !event["down"].toBool()) {
                if (mouse.y() < 100)
                    dialog = true;
                else if (mouse.x() > 1100 && mouse.y() > 700) {
                    ++confirmations;
                    dialog = (scene & 8) != 0;
                    if (scene % 7 != 0) {
                        if (reserveGain) reserve += reserveGain;
                        else current += 60;
                    }
                    if (scene % 11 != 0)
                        --stock;
                } else if (mouse.x() < 800 && mouse.y() > 700)
                    dialog = false;
            }
            return QJsonObject{};
        },
        execution);
    cv::Mat frame = cv::Mat::zeros(1080, 1920, CV_8UC3);
    TaskContext context(
        execution, input, templates, profile,
        [&] {
            ++sources;
            return frame;
        },
        [&](const cv::Mat &image, QRect area, double threshold) -> QVector<TextLine> {
            ++reads;
            events.append(QJsonObject{{"read", reads},
                                      {"image", QJsonArray{image.cols, image.rows}},
                                      {"area", rectangle(area)},
                                      {"threshold", threshold},
                                      {"time", clock.time}});
            if (image.rows < 500) {
                if (scene % 17 == 0)
                    return {{"x", {0, 0, 30, 30}, .99}};
                QVector<TextLine> values{{QString::number(stock), {0, 0, 30, 30}, .99}};
                if (scene % 19 == 0)
                    values.append({"2", {30, 0, 20, 30}, .99});
                return values;
            }
            if (area.y() == 0) {
                if (scene % 23 == 0)
                    return {};
                return {{QString("%1/240").arg(current), {1000, 20, 100, 30}, .99},
                        {QString::number(reserve), {900, 20, 50, 30}, .99}};
            }
            if (!dialog)
                return {};
            if (area.y() < 250)
                return {{"补充结晶波片", area, .99}};
            if (area.y() < 650)
                return {{scene % 13 == 0 ? "消耗2结晶溶剂补充60结晶波片" : "消耗1结晶溶剂补充60结晶波片",
                         area, .99}};
            if (area.x() > 900 && scene % 29 == 0)
                return {};
            return {{area.x() > 900 ? "确认" : "取消", area, .99}};
        });
    context.task = "DailyTask2";
    context.frame = frame;
    context.frameVersion = 1;
    context.wallTime = [] { return QDateTime(QDate(2030, 1, 2), QTime(12, 0)); };
    if (scene & 16)
        context.info = [&](QString key, QString value) {
            events.append(QJsonObject{{"info", key}, {"value", value}, {"time", clock.time}});
        };
    const auto file = directory.path() + "/cube.json";
    Budget budget(file, scene % 4 + 1, QDateTime::fromString("2026-11-16T05:00:00Z", Qt::ISODate));
    QJsonObject output;
    try {
        bool result;
        if constexpr (Rust)
            result = useOneDailyCube(context, budget, (scene & 2) != 0);
        else
            result = reference_stamina::reference_useOneDailyCube(context, budget, (scene & 2) != 0);
        output["result"] = result;
        output["error"] = "";
    } catch (const std::exception &e) {
        output["error"] = QString::fromUtf8(e.what()).replace(directory.path(), "DATA");
    }
    output["events"] = events;
    output["time"] = clock.time;
    output["current"] = current;
    output["stock"] = stock;
    output["confirmations"] = confirmations;
    output["sources"] = sources;
    output["used"] = budget.used();
    output["pending"] = budget.pending();
    output["remaining"] = budget.remaining();
    if (QFile::exists(file))
        output["journal"] = readJson(file);
    return output;
}
enum class ClaimEvidence { Receipt, Missing, OneFrame, Balance, Settlement, SettlementTitle };
enum class RewardReturn { Immediate, DelayedTemplate, TextOnly, ReceiptOverlay, UnverifiedOverlay };
QJsonObject claim(int scene, bool rust, bool confirmTransfer = false, ClaimEvidence evidence = ClaimEvidence::Receipt,
                  RewardReturn returned = RewardReturn::Immediate, int once = 60) {
    const auto root = QString(OKWW_SOURCE_ROOT);
    QTemporaryDir directory;
    Templates templates(root + "/assets/coco_annotations.json");
    Profile profile(directory.path(), root + "/native/resources/catalog.json");
    profile.set("Monthly Card Config", "Check Monthly Card", false);
    ClockProbe clock;
    ExecutionGate gate;
    Execution execution(gate, gate.start(), clock);
    QJsonArray events;
    QString stage = "claim";
    QPointF pointer;
    int clicks = 0, reads = 0, sources = 0, receiptSamples = 0, retryFrames = 0;
    bool transferred = false;
    QMap<QString, cv::Mat> images;
    const auto frame = [&](QString name, QStringList features) {
        cv::Mat image(1080, 1920, CV_8UC3, cv::Scalar(17, 23, 31));
        for (const auto &feature : features) {
            const auto box = templates.box(feature, {1920, 1080});
            auto pattern = templates.pattern(feature, {1920, 1080});
            if (pattern.channels() == 1)
                cv::cvtColor(pattern, pattern, cv::COLOR_GRAY2BGR);
            pattern.copyTo(image(cv::Rect(box.x(), box.y(), box.width(), box.height())));
        }
        images[name] = image;
    };
    frame("claim", {"claim_stamina_sign", "confirm_btn_hcenter_vcenter", "cancel_button_hcenter_vcenter"});
    frame("world", {});
    frame("obtained", {});
    const bool receiptOverlay = returned == RewardReturn::ReceiptOverlay || returned == RewardReturn::UnverifiedOverlay;
    std::unique_ptr<Ocr> receiptOcr;
    const auto recorded = qEnvironmentVariable("OKWW_STAMINA_RECEIPT_SCREENSHOT");
    if (returned == RewardReturn::ReceiptOverlay && once == 60 && !recorded.isEmpty()) {
        QFile file(recorded);
        if (!file.open(QIODevice::ReadOnly)) fail("Cannot open the stamina receipt screenshot");
        const auto bytes = file.readAll();
        const std::vector<uchar> encoded(bytes.begin(), bytes.end());
        images["obtained"] = cv::imdecode(encoded, cv::IMREAD_COLOR);
        if (images["obtained"].empty()) fail("Cannot decode the stamina receipt screenshot");
        receiptOcr = std::make_unique<Ocr>(qEnvironmentVariable("OKWW_STAMINA_RECEIPT_MODELS"));
    }
    frame("refill", {"gem_add_stamina"});
    frame("retry", scene & 16 ? QStringList{"claim_stamina_sign"}
                              : QStringList{"claim_stamina_sign", "confirm_btn_hcenter_vcenter",
                                            "cancel_button_hcenter_vcenter"});
    Input input(
        Config::defaults(), {1920, 1080}, true,
        [&](QJsonObject event) {
            event["time"] = clock.time;
            events.append(event);
            if (event["op"] == "absolute")
                pointer = {event["x"].toDouble(), event["y"].toDouble()};
            if (event["op"] == "button" && !event["down"].toBool()) {
                ++clicks;
                if (stage == "claim")
                    stage = scene & 1 ? "refill" : "world";
                else if (stage == "refill" && confirmTransfer) {
                    transferred = true;
                    if (receiptOverlay) stage = "obtained";
                } else if (stage == "obtained" && pointer.y() >= 1080 * .84 && pointer.y() <= 1080 * .96)
                    stage = "retry";
                else if (stage == "retry" && !(scene & 32))
                    stage = "world";
            }
            if (event["op"] == "key" && !event["down"].toBool() &&
                event["code"].toInt() == Input::keyCode("esc") && stage == "refill")
                stage = "retry";
            return QJsonObject{};
        },
        execution);
    const int currents[]{0, 40, 60, 120};
    const bool smallTransfer = returned != RewardReturn::Immediate;
    const int current = receiptOverlay ? 1 : (smallTransfer ? 115 : currents[(scene / 2) % 4]);
    const int reserve = receiptOverlay ? 480 : (smallTransfer ? 19 : (scene & 4 ? 120 : 0));
    const int added = receiptOverlay ? 119 : (smallTransfer ? 6 : 60);
    const int converted = receiptOverlay ? 119 : (smallTransfer ? 5 : 60);
    TaskContext context(
        execution, input, templates, profile,
        [&] {
            ++sources;
            if (stage == "retry" && (returned == RewardReturn::TextOnly ||
                (returned == RewardReturn::DelayedTemplate && ++retryFrames < 4)))
                return images["world"];
            return images[stage];
        },
        [&](const cv::Mat &, QRect area, double threshold) {
            ++reads;
            events.append(QJsonObject{
                {"read", reads}, {"area", rectangle(area)}, {"threshold", threshold}, {"time", clock.time}});
            if (stage == "obtained") {
                if (receiptOcr) {
                    const auto lines = receiptOcr->read(images["obtained"], area, threshold);
                    QJsonArray texts;
                    for (const auto &line : lines) texts.append(line.json());
                    events.append(QJsonObject{{"receipt_area", rectangle(area)}, {"lines", texts}});
                    return lines;
                }
                QVector<TextLine> lines;
                if (returned == RewardReturn::ReceiptOverlay && area.contains(960, 275))
                    lines.append({"获得", {914, 253, 94, 46}, .99});
                if (area.contains(960, 955))
                    lines.append({"点击空白处继续", {880, 942, 161, 25}, .99});
                return lines;
            }
            if (stage == "refill" && area.y() > 1080 * .14 && area.y() < 1080 * .16)
                return QVector<TextLine>{{"兑换结晶波片", {360, 194, 170, 30}, .99}};
            if (stage == "refill" && area.y() > 1080 * .66 && area.y() < 1080 * .68)
                return QVector<TextLine>{{"确认", {1300, 765, 68, 30}, .99}};
            if (area.height() > 1080 * .2) {
                ++receiptSamples;
                if (stage == "retry" && returned == RewardReturn::TextOnly)
                    return QVector<TextLine>{{"领取奖励",{302,202,160,46},.99},
                        {"可消耗结晶波片领取对应奖励，请确认是否领取？",{592,453,730,45},.99},
                        {"60",{400,783,65,38},.99},{"单倍领取",{550,783,175,42},.99},
                        {"120",{1228,786,70,38},.99},{"双倍领取",{1376,786,170,42},.99}};
                if (stage == "world" && (evidence == ClaimEvidence::Settlement || evidence == ClaimEvidence::SettlementTitle)) {
                    QVector<TextLine> lines{{"挑战成功", {850, 290, 220, 52}, .99}};
                    if (evidence == ClaimEvidence::Settlement) {
                        lines.append({"退出副本", {640, 900, 130, 38}, .99});
                        lines.append({"重新挑战", {1140, 900, 130, 38}, .99});
                    }
                    return lines;
                }
                if (stage == "world" && (evidence == ClaimEvidence::Receipt ||
                    (evidence == ClaimEvidence::OneFrame && receiptSamples == 1)))
                    return QVector<TextLine>{{"获得物品", {904, 256, 112, 42}, .99}, {"点击空白处关闭", {810, 915, 192, 42}, .99}};
                return QVector<TextLine>{};
            }
            const auto spent = evidence == ClaimEvidence::Balance && stage == "world" ? 60 : 0;
            return QVector<TextLine>{{QString("%1/240").arg(current + (transferred ? added : 0) - spent), {1000, 20, 100, 30}, .99},
                                     {QString::number(reserve - (transferred ? converted : 0)), {900, 20, 50, 30}, .99}};
        });
    context.task = "TacetTask2";
    context.taskOverrides = {{"Reward Claim Mode", scene & 2 ? "Single" : "Prefer Double"}};
    context.frame = images[stage];
    context.frameVersion = 1;
    context.wallTime = [] { return QDateTime(QDate(2030, 1, 2), QTime(12, 0)); };
    if (scene & 8)
        context.info = [&](QString key, QString value) {
            events.append(QJsonObject{{"info", key}, {"value", value}, {"time", clock.time}});
        };
    QJsonObject output;
    const int limits[]{0, 60, 120, 180};
    const int remaining = limits[(scene / 4) % 4];
    try {
        if (rust) {
            const auto result = claimStamina(context, once, remaining, (scene & 8) != 0);
            output["result"] = QJsonArray{result.used, result.repeat};
        } else {
            const auto result =
                reference_stamina::reference_claimStamina(context, once, remaining, (scene & 8) != 0);
            output["result"] = QJsonArray{result.used, result.repeat};
        }
        output["error"] = "";
    } catch (const ExecutionFailure &e) {
        output["error"] = QString::fromUtf8(e.what());
        output["execution_failure"] = e.details;
    } catch (const std::exception &e) {
        output["error"] = QString::fromUtf8(e.what());
    }
    output["events"] = events;
    output["time"] = clock.time;
    output["stage"] = stage;
    output["clicks"] = clicks;
    output["sources"] = sources;
    if (confirmTransfer)
        output["transfer_confirmed"] = context.state->staminaConfirmation == TaskState::StaminaConfirmation::Confirmed;
    if (evidence != ClaimEvidence::Receipt) {
        if (context.state->staminaConfirmation == TaskState::StaminaConfirmation::Pending) {
            try { claimStamina(context, once, remaining, (scene & 8) != 0); }
            catch (const std::exception &e) { output["retry_error"] = QString::fromUtf8(e.what()); }
        }
        output["confirmed"] = context.state->staminaConfirmation == TaskState::StaminaConfirmation::Confirmed;
        output["clicks_after_retry"] = clicks;
    }
    return output;
}
} // namespace okww::runtime::stamina_actions_test
