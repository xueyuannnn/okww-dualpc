#include "axis_recorder.hpp"
#include "axis_video_writer.hpp"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace okww::runtime {
namespace {
bool writeAtomically(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

bool safeDirectory(const QString &data, bool create) {
    if (data.isEmpty() || QDir::fromNativeSeparators(data).startsWith("//")) return false;
    const auto base = QFileInfo(data).canonicalFilePath();
    if (base.isEmpty() || base.startsWith("//")) return false;
    for (const QString &suffix : {QString("logs"), QString("logs/axis_runs")}) {
        const auto path = QDir(base).filePath(suffix);
        if (create && !QDir().mkpath(path)) return false;
        const QFileInfo info(path);
        if (!info.isDir() || info.isSymLink() || info.canonicalFilePath() != path) return false;
    }
    return true;
}

bool trustedRunName(const QString &path) {
    static const QRegularExpression name(R"(^run-\d{8}-\d{6}-\d{3}-[a-f0-9]{12}\.json$)");
    return name.match(QFileInfo(path).fileName()).hasMatch();
}

QString imagePath(const QString &runPath, int frame) {
    return runPath.chopped(5) + QString("-f%1.png").arg(frame, 2, 10, QChar('0'));
}

QByteArray digest(const QByteArray &image) {
    return QCryptographicHash::hash(image, QCryptographicHash::Sha256).toHex();
}

QJsonObject readSummary(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > AxisRunRecorder::MaxJson) return {};
    const auto head = file.readLine(8192);
    if (head.endsWith(",\n")) {
        const auto metadata = QJsonDocument::fromJson(head.chopped(2) + '}').object();
        if (metadata["axis_schema"].toInt() == 2 && metadata.contains("duration")) return metadata;
    }
    auto legacy = AxisRunRecorder::loadRun(filePath);
    legacy.remove("events");
    return legacy;
}
} // namespace

QString AxisRunRecorder::directory(const QString &dataDir) {
    return dataDir + "/logs/axis_runs";
}

AxisRunRecorder::Options AxisRunRecorder::options(const QString &dataDir) {
    if (dataDir.isEmpty()) return {false, false, false};
    const QFileInfo info(dataDir + "/axis-recording.json");
    if (!info.exists()) return {};
    QFile file(info.filePath());
    if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 1024)
        return {false, false, false};
    const auto json = QJsonDocument::fromJson(file.read(1024)).object();
    const bool enabled = json["enabled"].toBool();
    return {enabled, enabled && json["evidence"].toBool(), json["video"].toBool(true)};
}

bool AxisRunRecorder::saveOptions(const QString &dataDir, Options options) {
    const auto path = dataDir + "/axis-recording.json";
    if (dataDir.isEmpty() || !QDir(dataDir).exists() || QFileInfo(path).isSymLink()) return false;
    return writeAtomically(path, QJsonDocument(QJsonObject{
        {"enabled", options.enabled}, {"evidence", options.enabled && options.evidence}, {"video", options.video}
    }).toJson(QJsonDocument::Compact));
}

void AxisRunRecorder::beginRun(const QString &task, const QStringList &party, double now, bool evidence, bool video) {
    if (active_) finishRun(now, "会话切换");
    const auto directory = dataDir_;
    *this = AxisRunRecorder(directory);
    active_ = true;
    if(video)video_=std::make_shared<AxisVideoWriter>(dataDir_);
    evidence_ = evidence;
    task_ = task.left(128);
    for (const auto &name : party.mid(0, 3)) party_ << name.left(96);
    startedAt_ = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    startClock_ = std::isfinite(now) ? now : 0.;
    recordEvent("combat_start", startClock_, {{"task", task_}, {"party", QJsonArray::fromStringList(party_)}});
}

void AxisRunRecorder::recordVideo(double now,quint64 frame,const QImage &game){
    if(active_&&video_)video_->offer(now-startClock_,frame,game);
}

void AxisRunRecorder::recordEvent(const QString &type, double now, const QJsonObject &detail) {
    if (!active_) return;
    double t = now - startClock_;
    if (!std::isfinite(t) || t < lastTime_) {
        ++clockCorrections_;
        t = lastTime_;
    }
    lastTime_ = t;
    const bool end = type == "combat_end";
    if (!end && (events_.size() >= MaxEvents || dataBytes_ >= MaxJson - 65536)) {
        ++droppedEvents_;
        return;
    }
    QJsonObject entry = detail;
    entry["t"] = t;
    entry["type"] = type;
    if (lap_) entry["lap"] = lap_;
    if (segmentOpen_) entry["segment"] = segment_;
    const auto bytes = QJsonDocument(entry).toJson(QJsonDocument::Compact).size() + 1;
    if (!end && bytes > 8192) { ++droppedEvents_; return; }
    dataBytes_ += bytes;
    events_.append(entry);
}

QJsonObject AxisRunRecorder::member(int slot) const {
    if (slot <= 0 || slot > party_.size()) return {};
    return {{"slot", slot}, {"character", party_.at(slot - 1)}};
}

QString AxisRunRecorder::keyLabel(int code) {
    if (code >= 4 && code <= 29) return QString(QChar(ushort('A' + code - 4)));
    if (code >= 30 && code <= 39) return QString::number((code - 29) % 10);
    if (code >= 58 && code <= 69) return "F" + QString::number(code - 57);
    static const QHash<int, QString> names{
        {40,"Enter"},{41,"Esc"},{42,"Backspace"},{43,"Tab"},{44,"Space"},{45,"-"},{46,"="},
        {47,"["},{48,"]"},{49,"\\"},{51,";"},{52,"'"},{53,"`"},{54,","},{55,"."},{56,"/"},{57,"CapsLock"},
        {73,"Ins"},{74,"Home"},{75,"PgUp"},{76,"Del"},{77,"End"},{78,"PgDn"},
        {79,"Right"},{80,"Left"},{81,"Down"},{82,"Up"},{224,"Ctrl"},{225,"Shift"},
        {226,"Alt"},{227,"Win"},{228,"RCtrl"},{229,"RShift"},{230,"RAlt"}};
    return names.value(code, QString("HID %1").arg(code));
}

void AxisRunRecorder::recordInput(double now, const QJsonObject &command, const QString &skill) {
    if (!active_) return;
    const auto op = command["op"].toString();
    auto item = member(current_);
    item["source"] = "transport";
    if (op == "release") { recordEvent("release_all", now, item); return; }
    if (op == "wheel") {
        item["steps"] = command["steps"].toInt();
        recordEvent("wheel_input", now, item);
        return;
    }
    if (!command["down"].isBool()) return;
    item["down"] = command["down"];
    if (op == "key") {
        const auto code = command["code"].toInt(-1);
        if (code < 0 || code > 255) return;
        item["code"] = code;
        item["key"] = keyLabel(code);
        if (!skill.isEmpty()) item["skill"] = skill;
        recordEvent(skill.isEmpty() ? "key_input" : "skill_input", now, item);
    } else if (op == "button") {
        const auto button = command["name"].toString();
        if (button != "left" && button != "right" && button != "middle") return;
        item["button"] = button;
        recordEvent("mouse_input", now, item);
    }
}

void AxisRunRecorder::recordScreen(double now, quint64 capture, quint64 frame, int mask,
                                   const QJsonObject &values) {
    if (!active_) return;
    const int slot = values["slot"].toInt();
    const bool visible = frame && values["valid"].toBool() && values["hud"].toBool()
        && values["party_size"].toInt() == party_.size() && slot > 0 && slot <= party_.size();
    // A key alone is never a switch. A reconciled change outside the explicit
    // switch callbacks requires two distinct observations from the same stream.
    if (!visible || current_ == slot) {
        candidate_ = 0;
    } else if (!current_) {
        current_ = slot;
    } else if (candidate_ == slot && capture == candidateCapture_ && frame > candidateFrame_) {
        recordSwitch(now, slot, capture, frame, "hud_pair");
    } else {
        candidate_ = slot;
        candidateFrame_ = frame;
        candidateCapture_ = capture;
    }
    screenFrame_ = frame;
    screenCapture_ = capture;
    frameEligible_ = visible && (values["locked"].toBool() || values["health"].toBool());
    auto &last = screens_[mask];
    if ((last.values == values && last.capture == capture && now - last.at < .5) || screenCount_ >= 4000) {
        ++sampledOut_;
        return;
    }
    last = {values, now, capture};
    ++screenCount_;
    auto item = values;
    item["capture"] = QString::number(capture);
    item["frame"] = QString::number(frame);
    item["mask"] = mask;
    if (visible) item["character"] = party_.at(slot - 1);
    recordEvent("screen_read", now, item);
}

void AxisRunRecorder::recordSwitch(double now, int slot, quint64 capture, quint64 frame,
                                   const QString &source, std::optional<bool> intro) {
    if (!active_ || !frame || slot < 1 || slot > party_.size()) return;
    candidate_ = 0;
    if (current_ == slot) {
        // A confirmed native/workshop switch may immediately follow its two
        // observed HUD frames. Enrich that entry instead of counting it twice.
        if (lastSwitch_ >= 0 && source != "hud_pair") {
            auto entry = events_.at(lastSwitch_).toObject();
            if (entry["source"] == "hud_pair" && entry["to"] == slot &&
                entry["capture"] == QString::number(capture) &&
                entry["frame"].toString().toULongLong() == frame) {
                entry["source"] = source;
                if (intro) entry["has_intro"] = *intro;
                events_[lastSwitch_] = entry;
            }
        }
        return;
    }
    QJsonObject detail{{"to", slot}, {"to_name", party_.at(slot - 1)}, {"source", source},
                       {"capture", QString::number(capture)}, {"frame", QString::number(frame)}};
    if (current_) {
        detail["from"] = current_;
        detail["from_name"] = party_.at(current_ - 1);
    }
    if (intro) detail["has_intro"] = *intro;
    current_ = slot;
    if (anchor_ && slot != anchor_) away_ = true;
    const int index = int(events_.size());
    recordEvent("switch", now, detail);
    lastSwitch_ = events_.size() > index ? index : -1;
}

void AxisRunRecorder::closeLap(double now, bool returned) {
    if (lap_) recordEvent("lap_end", now, {{"returned", returned}, {"anchor", anchor_}});
}

void AxisRunRecorder::beginSegment(double now, int slot) {
    if (!active_ || slot < 1 || slot > party_.size()) return;
    endSegment(now, false);
    if (!anchor_) anchor_ = slot;
    if (slot != anchor_) away_ = true;
    if (!lap_ || (slot == anchor_ && away_)) {
        closeLap(now, true);
        ++lap_;
        away_ = false;
        recordEvent("lap_start", now, {{"anchor", anchor_}, {"rule", "actor_return"}});
    }
    ++segment_;
    segmentOpen_ = true;
    // The execution actor is not a confirmed switch. Keep the previous HUD
    // position until the host or a second independent frame verifies a change.
    if (!current_) current_ = slot;
    recordEvent("segment_start", now, member(slot));
}

void AxisRunRecorder::endSegment(double now, bool completed) {
    if (!active_ || !segmentOpen_) return;
    recordEvent("segment_end", now, {{"completed", completed}});
    segmentOpen_ = false;
}

bool AxisRunRecorder::recordEvidence(double now, quint64 capture, quint64 frame, const QImage &game) {
    if (!evidenceEnabled() || !frameEligible_ || !frame || capture != screenCapture_ || frame != screenFrame_
        || (capture == shotCapture_ && frame == shotFrame_) || shots_.size() >= MaxFrames
        || now - lastFrameAt_ < 4. || (!shots_.isEmpty() && !shots_.last().encoded.isFinished())
        || game.isNull() || game.width() > 4096 || game.height() > 2304
        || game.sizeInBytes() > 32 * 1024 * 1024 || game.format() != QImage::Format_BGR888) return false;

    const auto index = events_.size();
    recordEvent("frame_evidence", now, {{"frame", QString::number(frame)}, {"capture", QString::number(capture)},
        {"picture", shots_.size() + 1}, {"width", game.width()}, {"height", game.height()}});
    if (index == events_.size()) return false;
    // At most one PNG worker. Do not access the game buffer once the callback
    // returns, and never let the background encoder mutate the recording.
    shots_.append({index, QtConcurrent::run([copy = game.copy()] {
        QByteArray png;
        QBuffer buffer(&png);
        if (!buffer.open(QIODevice::WriteOnly) || !copy.save(&buffer, "PNG") || png.size() > MaxPictures)
            return QByteArray{};
        return png;
    })});
    shotFrame_ = frame;
    shotCapture_ = capture;
    lastFrameAt_ = now;
    return true;
}

QString AxisRunRecorder::finishRun(double now, const QString &reason) {
    if (!active_) return {};
    endSegment(now, false);
    closeLap(now, false);
    const auto stop = reason.left(256);
    recordEvent("combat_end", now, {{"reason", stop}});
    active_ = false;
    if (!safeDirectory(dataDir_, true)) return {};
    const auto stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
    const auto nonce = QUuid::createUuid().toString(QUuid::Id128).left(12);
    const auto path = directory(dataDir_) + "/run-" + stamp + "-" + nonce + ".json";
    if (QFileInfo::exists(path)) return {};

    int switches = 0, intros = 0;
    for (const auto &v : std::as_const(events_)) {
        const auto event = v.toObject();
        if (event["type"] == "switch") {
            ++switches;
            if (event["has_intro"].toBool()) ++intros;
        }
    }
    QStringList pictures;
    qint64 remaining = MaxPictures;
    for (auto &shot : shots_) {
        auto item = events_.at(shot.event).toObject();
        const auto file = imagePath(path, item["picture"].toInt());
        QByteArray bytes;
        try { bytes = shot.encoded.takeResult(); } catch (...) { /* keep the timeline */ }
        if (!bytes.isEmpty() && bytes.size() <= remaining && !QFileInfo::exists(file) && writeAtomically(file, bytes)) {
            remaining -= bytes.size();
            item["sha256"] = QString::fromLatin1(digest(bytes));
            pictures << file;
        } else {
            item["type"] = "frame_skipped";
            item.remove("picture");
        }
        events_[shot.event] = item;
    }
    shots_.clear();
    const QJsonObject header{
        {"axis_schema", 2}, {"clock", "monotonic_seconds"}, {"started_at", startedAt_}, {"task", task_},
        {"task_trace_id",taskTraceId_},{"task_trace_offset",taskTraceOffset_},
        {"party", QJsonArray::fromStringList(party_)}, {"duration", lastTime_}, {"reason", stop},
        {"switch_count", switches}, {"intro_count", intros}, {"lap_count", lap_}, {"segment_count", segment_},
        {"picture_count", pictures.size()}, {"evidence_enabled", evidence_}, {"sampled_reads", sampledOut_},
        {"dropped_events", droppedEvents_}, {"clock_corrections", clockCorrections_}};
    // Keep the first line cheap to scan. The whole file is ordinary JSON;
    // older readers still see party, duration, reason, events, type and t.
    auto content = QJsonDocument(header).toJson(QJsonDocument::Compact).chopped(1);
    content += ",\n\"events\":";
    content += QJsonDocument(events_).toJson(QJsonDocument::Compact);
    content += '}';
    if (content.size() > MaxJson || !writeAtomically(path, content)) {
        for (const auto &picture : pictures) QFile::remove(picture);
        return {};
    }
    if(video_){video_->finish(path,lastTime_);video_.reset();}
    events_ = {};
    const QDir dir(directory(dataDir_));
    const auto entries = dir.entryInfoList({"run-*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    static const QRegularExpression older(R"(^run-\d{8}-\d{6}-\d{3}\.json$)");
    int kept = 0;
    for (auto it = entries.crbegin(); it != entries.crend(); ++it) {
        const auto name = it->absoluteFilePath();
        const bool v2 = trustedRunName(name);
        if (!v2 && !older.match(it->fileName()).hasMatch()) continue;
        if (++kept <= 100 || name == path) continue;
        if (!QFile::remove(name) || !v2) continue;
        for (int n = 1; n <= MaxFrames; ++n) {
            const auto png = imagePath(name, n);
            if (QFileInfo(png).isFile() && !QFileInfo(png).isSymLink()) QFile::remove(png);
        }
    }
    return path;
}

QVector<QJsonObject> AxisRunRecorder::listRuns(const QString &dataDir, int limit, bool summaries) {
    QVector<QJsonObject> runs;
    if (!safeDirectory(dataDir, false)) return runs;
    const QDir dir(directory(dataDir));
    const auto entries = dir.entryInfoList({"run-*.json"}, QDir::Files | QDir::NoSymLinks,
                                           QDir::Name | QDir::Reversed);
    for (const auto &entry : entries) {
        if (runs.size() >= limit) break;
        const auto file = entry.absoluteFilePath();
        auto obj = summaries ? readSummary(file) : loadRun(file);
        if (obj.isEmpty()) continue;
        obj["path"] = file;
        obj["name"] = entry.fileName();
        runs.append(obj);
    }
    return runs;
}

QJsonObject AxisRunRecorder::loadRun(const QString &filePath) {
    const QFileInfo info(filePath);
    QFile file(filePath);
    if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > MaxJson) return {};
    const auto bytes = file.read(MaxJson + 1);
    if (bytes.size() > MaxJson) return {};
    const auto obj = QJsonDocument::fromJson(bytes).object();
    if (!obj["events"].isArray() || obj["events"].toArray().size() > MaxEvents + 1 ||
        obj["party"].toArray().size() > 3) return {};
    return obj;
}

QByteArray AxisRunRecorder::evidenceBytes(const QString &dataDir, const QJsonObject &run,
                                          const QJsonObject &event) {
    // No path is ever read from a replay event. Only an original v2 history
    // entry in our own logs can resolve a fixed sibling image name.
    if (run["axis_schema"] != 2 || run["_temporary"].toBool() || event["type"] != "frame_evidence")
        return {};
    const auto number = event["picture"].toInt();
    const auto path = run["path"].toString();
    if (number < 1 || number > MaxFrames || !trustedRunName(path) || !safeDirectory(dataDir, false)) return {};
    const auto dir = QFileInfo(directory(dataDir)).canonicalFilePath();
    const auto expected = QDir(dir).filePath(QFileInfo(path).fileName());
    if (QDir::cleanPath(path) != expected || QFileInfo(path).isSymLink() ||
        QFileInfo(path).canonicalFilePath() != expected) return {};
    const QFileInfo picture(imagePath(path, number));
    if (!picture.isFile() || picture.isSymLink() || picture.canonicalFilePath() != picture.absoluteFilePath()
        || picture.size() > MaxPictures) return {};
    QFile file(picture.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto png = file.read(MaxPictures + 1);
    if (png.size() > MaxPictures || !png.startsWith("\x89PNG\r\n\x1a\n")
        || event["sha256"].toString().toLatin1() != digest(png)) return {};
    return png;
}

QImage AxisRunRecorder::evidenceImage(const QString &dataDir, const QJsonObject &run,
                                      const QJsonObject &event) {
    auto bytes = evidenceBytes(dataDir, run, event);
    if (bytes.isEmpty()) return {};
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&buffer, "PNG");
    reader.setAutoDetectImageFormat(false);
    const auto size = reader.size();
    if (size.isEmpty() || size.width() > 4096 || size.height() > 2304 ||
        size != QSize(event["width"].toInt(),event["height"].toInt())) return {};
    return reader.read();
}
} // namespace okww::runtime
