#pragma once
#include <QFuture>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QVector>
#include <optional>
#include <memory>

namespace okww::runtime {
class AxisVideoWriter;

// Sole writer of logs/axis_runs. All events come from the executing combat
// session; there is no keyboard hook, desktop capture, or global log tail.
class AxisRunRecorder {
  public:
    struct Options { bool enabled = true, evidence = false, video = true; };
    static constexpr int MaxEvents = 32000;
    static constexpr int MaxFrames = 6;
    static constexpr qint64 MaxJson = 16 * 1024 * 1024;
    static constexpr qint64 MaxPictures = 24 * 1024 * 1024;
    explicit AxisRunRecorder(QString dataDir = {}) : dataDir_(std::move(dataDir)) {}
    void setDataDirectory(QString dataDir) { dataDir_ = std::move(dataDir); }
    bool active() const { return active_; }
    bool evidenceEnabled() const { return active_ && evidence_; }
    static Options options(const QString &dataDir);
    static bool saveOptions(const QString &dataDir, Options options);
    void beginRun(const QString &task, const QStringList &party, double nowSeconds, bool evidence = false, bool video = false);
    void recordVideo(double now, quint64 frame, const QImage &game);
    void linkTaskTrace(QString id,double taskBegan){
        taskTraceId_=std::move(id);
        taskTraceOffset_=qMax(0.,startClock_-taskBegan);
    }
    void recordEvent(const QString &type, double nowSeconds, const QJsonObject &detail = {});
    void recordInput(double now, const QJsonObject &command, const QString &skill = {});
    void recordScreen(double now, quint64 capture, quint64 frame, int readMask,
                      const QJsonObject &observation);
    void recordSwitch(double now, int slot, quint64 capture, quint64 frame,
                      const QString &source, std::optional<bool> intro = {});
    void beginSegment(double now, int slot);
    void endSegment(double now, bool completed);
    // Accept only an already-observed, HUD-positive combat card frame. QImage
    // can be a temporary view into the current BGR buffer and is copied here.
    bool recordEvidence(double now, quint64 capture, quint64 frame, const QImage &game);
    QString finishRun(double nowSeconds, const QString &reason = {});

    static QString directory(const QString &dataDir);
    static QVector<QJsonObject> listRuns(const QString &dataDir, int limit = 50, bool summaries = false);
    static QJsonObject loadRun(const QString &filePath);
    static QImage evidenceImage(const QString &dataDir, const QJsonObject &run, const QJsonObject &event);
    static QByteArray evidenceBytes(const QString &dataDir, const QJsonObject &run, const QJsonObject &event);
    static QString keyLabel(int code);

  private:
    struct Screen { QJsonObject values; double at = 0.; quint64 capture = 0; };
    struct Shot { qsizetype event; QFuture<QByteArray> encoded; };
    QString dataDir_, task_, startedAt_, taskTraceId_;
    double taskTraceOffset_=0.;
    QStringList party_;
    bool active_ = false, evidence_ = false, segmentOpen_ = false, away_ = false;
    double startClock_ = 0., lastTime_ = 0., lastFrameAt_ = -1e9;
    int lap_ = 0, anchor_ = 0, segment_ = 0, current_ = 0, candidate_ = 0;
    int droppedEvents_ = 0, sampledOut_ = 0, screenCount_ = 0, clockCorrections_ = 0;
    qint64 dataBytes_ = 0;
    quint64 candidateFrame_ = 0, candidateCapture_ = 0;
    quint64 screenFrame_ = 0, screenCapture_ = 0, shotFrame_ = 0, shotCapture_ = 0;
    int lastSwitch_ = -1;
    bool frameEligible_ = false;
    QJsonArray events_;
    QHash<int, Screen> screens_;
    QVector<Shot> shots_;
    std::shared_ptr<AxisVideoWriter> video_;
    QJsonObject member(int slot) const;
    void closeLap(double now, bool returned);
};

} // namespace okww::runtime
