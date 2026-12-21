#pragma once
#include "axis_recorder.hpp"
#include "diagnostic_archive.hpp"
#include <QTemporaryDir>

namespace okww::runtime {
// Export a fresh, allow-listed replay, not a copy with a few names removed.
// Even a manually opened JSON is untrusted: its strings are never filenames,
// free-form messages or output paths. Logs stay local; timestamp marks remain.
inline QJsonObject axisFeedbackReport(const QJsonObject &run, bool includePictures = false) {
    static const QSet<QString> types{
        "combat_start", "combat_end", "skill_input", "key_input", "mouse_input", "wheel_input",
        "release_all", "switch", "log", "interrupt", "interrupted", "error", "timeout",
        "f_grace_start", "f_grace_end", "screen_read", "frame_evidence", "frame_skipped",
        "lap_start", "lap_end", "segment_start", "segment_end", "challenge_result"};
    static const QSet<QString> sources{"native", "workshop", "transport", "hud_pair"};
    static const QSet<QString> skills{"resonance", "echo", "liberation", "extra_action"};
    static const QSet<QString> buttons{"left", "middle", "right"};
    QJsonObject report{{"axis_schema", 2}, {"feedback_schema", 1}, {"task", "跑轴反馈"},
                       {"reason", "已移除日志原文和个人信息"}, {"pictures_included", includePictures}};
    for (const auto key : {"duration", "switch_count", "intro_count", "lap_count", "segment_count",
                           "dropped_events", "clock_corrections", "sampled_reads"})
        if (run[key].isDouble()) report[key] = run[key];
    QJsonArray party;
    for (int i = 0; i < std::min(qsizetype(3), run["party"].toArray().size()); ++i)
        party.append(QString("角色 %1").arg(i + 1));
    report["party"] = party;
    QJsonArray result;
    const auto events = run["events"].toArray();
    for (const auto &entry : events) {
        const auto in = entry.toObject();
        const auto type = in["type"].toString();
        QJsonObject out{{"type", types.contains(type) ? type : QString("other")}};
        for (const auto key : {"t", "slot", "from", "to", "steps", "lap", "anchor", "segment",
                               "mask", "party_size", "lit_mask", "concerto"})
            if (in[key].isDouble() || in[key].isNull()) out[key] = in[key];
        for (const auto key : {"has_intro", "down", "returned", "completed", "valid", "hud",
                               "locked", "health", "success"})
            if (in[key].isBool() || in[key].isNull()) out[key] = in[key];
        for (const auto key : {"capture", "frame"}) {
            bool ok = false;
            const auto id = in[key].toString().toULongLong(&ok);
            if (ok) out[key] = QString::number(id);
        }
        if (sources.contains(in["source"].toString())) out["source"] = in["source"];
        if (buttons.contains(in["button"].toString())) out["button"] = in["button"];
        if (skills.contains(in["skill"].toString())) out["skill"] = in["skill"];
        if (in["skills"].isArray()) {
            QJsonArray states;
            for (const auto &v : in["skills"].toArray()) {
                states.append(v.isBool() ? QJsonValue(v.toBool()) : QJsonValue(QJsonValue::Null));
                if (states.size() == 4) break;
            }
            out["skills"] = states;
        }
        const int code = in["code"].toInt(-1);
        if (code >= 0 && code <= 255) {
            out["code"] = code;
            out["key"] = AxisRunRecorder::keyLabel(code);
        } else if (type == "key_input" || type == "skill_input") {
            static const QRegularExpression legacy("^(?:[a-z0-9]|f[1-9]|f1[012]|shift|ctrl|space|alt|esc)$",
                                                   QRegularExpression::CaseInsensitiveOption);
            const auto key = in["key"].toString();
            if (legacy.match(key).hasMatch()) out["key"] = key;
        }
        if (type == "frame_evidence") {
            const auto number = in["picture"].toInt();
            if (includePictures && number >= 1 && number <= AxisRunRecorder::MaxFrames)
                out["attachment"] = QString("frame-%1.png").arg(number, 2, 10, QChar('0'));
            else out["type"] = "frame_skipped";
        }
        result.append(out);
    }
    report["events"] = result;
    return report;
}

inline bool exportAxisFeedback(const QString &dataDir, const QJsonObject &run,
                               const QString &destination, bool includePictures, QString &error) {
    error.clear();
    auto reject = [&](const QString &message) { error = message; return false; };
    if (run["events"].toArray().isEmpty()) return reject("请先选择一条跑轴记录。");
    const auto target = QFileInfo(destination);
    if (!target.isAbsolute() || target.suffix().compare("zip", Qt::CaseInsensitive) ||
        QDir::fromNativeSeparators(destination).startsWith("//") || target.isSymLink() ||
        target.dir().canonicalPath().isEmpty() || target.dir().canonicalPath().startsWith("//") ||
        (target.exists() && !target.isFile()))
        return reject("请选择本机的 ZIP 文件。");
    if (includePictures && (run["_temporary"].toBool() || run["picture_count"].toInt() < 1))
        return reject("该记录没有可验证的本机原图。");
    QTemporaryDir staging;
    if (!staging.isValid()) return reject("无法创建临时目录。");
    const auto id = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz-") +
                    QUuid::createUuid().toString(QUuid::Id128).left(8);
    const QDir folder(staging.filePath(id));
    if (!QDir().mkpath(folder.absolutePath())) return reject("无法创建反馈目录。");
    const auto stage = [&](const QString &name, const QByteArray &bytes) {
        QSaveFile file(folder.absoluteFilePath(name));
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    };
    if (includePictures) {
        qint64 remaining = AxisRunRecorder::MaxPictures;
        QSet<int> seen;
        for (const auto &value : run["events"].toArray()) {
            const auto event = value.toObject();
            if (event["type"] != "frame_evidence") continue;
            const auto n = event["picture"].toInt();
            if (n < 1 || n > AxisRunRecorder::MaxFrames || seen.contains(n)) return reject("原图索引无效。");
            const auto png = AxisRunRecorder::evidenceBytes(dataDir, run, event);
            if (png.isEmpty() || png.size() > remaining)
                return reject("原图丢失、被改动或超出上限，请改为仅导出时间轴。");
            if (!stage(QString("frame-%1.png").arg(n, 2, 10, QChar('0')), png)) return reject("写入原图失败。");
            remaining -= png.size();
            seen.insert(n);
        }
        if (seen.size() != run["picture_count"].toInt()) return reject("原图数量不符。");
    }
    const auto report = QJsonDocument(axisFeedbackReport(run, includePictures)).toJson(QJsonDocument::Compact);
    if (report.size() > AxisRunRecorder::MaxJson || !stage("axis.json", report)) return reject("写入时间轴失败。");
    try { writeLocalArchive(folder, destination); }
    catch (const std::exception &e) { return reject(errorText(e)); }
    return true;
}
} // namespace okww::runtime
