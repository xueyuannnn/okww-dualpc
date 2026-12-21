#pragma once
#include "input.hpp"
#include "ocr.hpp"
#include "profile.hpp"

namespace okww::runtime {
using FrameSource = std::function<cv::Mat()>;
using TextReader = std::function<QVector<TextLine>(const cv::Mat &, QRect, double)>;
struct TaskState {
    bool loggedIn = false;
    bool inCombat = false, retryingStep = false;
    std::atomic<uint64_t> combatEnableRevision{0};
    enum class StaminaConfirmation { Ready, Pending, Confirmed };
    StaminaConfirmation staminaConfirmation = StaminaConfirmation::Ready;
    QString monthlyWindowHandled;
    // Worker-thread only. Keep the origin across cancellation, before the
    // next task receives the capture and input devices.
    QString pendingRaidExit;
};
struct PartyHud {
    bool visible = false;
    int current = -1, size = 0;
};
class TaskContext {
    FrameSource source_;
    TextReader textReader_;
    bool handlingMonthlyWindow_ = false;
    QJsonArray workflow_;
    QJsonObject timingHistory_;
    QString timingPath_, workflowTask_;
    double workflowBegan_ = 0;
    uint64_t remotePartyVersion_ = UINT64_MAX;
    cv::Size remotePartySize_;
    PartyHud remoteParty_;
    int knownRemotePartySize_ = 0;
    struct OcrCacheEntry {
        QRect area;
        double threshold = 0;
        QVector<TextLine> lines;
    };
    uint64_t ocrCacheVersion_ = UINT64_MAX;
    QVector<OcrCacheEntry> ocrCache_;
    double lastRemotePartySeen_ = -1;
    void publishWorkflow();
    std::array<double, 3> rustRun(int method, std::initializer_list<double> args = {},
                                  const QJsonObject &request = {});

  public:
    Execution &execution;
    Input &input;
    Templates &templates;
    Profile &profile;
    cv::Mat frame;
    uint64_t frameVersion = 0;
    i64 frameCapturedAt = 0;
    QString task;
    QString axisTaskTraceId;
    double axisTaskTraceBegan=0.;
    // Supplied by TaskRunner; isolated checks leave these empty and do not write.
    QString runtimeRootDir, runtimeDataDir;
    QString gameLanguage = "zh_CN";
    bool streamedCapture = false;
    bool browserCapture = false;
    bool localDesktopGame = false;
    std::optional<PixelFormat> cardFrameFormat;
    QString desktopRecognitionMode = "local";
    QJsonObject recognitionEnvironment;
    std::function<QJsonObject()> desktopEnvironment;
    void observeDesktopImage(const QJsonObject &environment);
    QJsonObject partyObservation;
    bool cloudGame() const { return browserCapture; }
    bool rgb24CardImage() const {
        return !streamedCapture && !browserCapture && cardFrameFormat == PixelFormat::BGR24;
    }
    bool nativeRgbImage() const { return rgb24CardImage() || (streamedCapture && localDesktopGame); }
    bool streamedImage() const {
        return ((streamedCapture && !localDesktopGame) || cloudGame()) && profile.value("Cloud Game", "Compressed Image Tolerance", true).toBool();
    }
    QJsonObject taskOverrides;
    std::function<void(QString, QString)> info;
    std::function<void(QJsonObject)> progress;
    void reportProgress(QString stage, double current = -1, double total = -1, QString unit = {},
                        QString detail = {});
    void beginWorkflow(QJsonArray steps, QString timingPath = {});
    void workflowStep(const QString &id, const QString &state, const QString &detail = {});
    std::function<uint64_t()> sourceSequence;
    std::function<i64()> sourceCapturedAt;
    std::function<std::optional<PixelFormat>()> sourceCardFormat;
    std::function<bool()> sourceRecovering;
    std::function<void(QJsonObject)> combatInfo;
    std::function<bool()> recognitionMonitorEnabled;
    std::function<void(QJsonObject)> recognitionSample;
    std::function<void(QString, QString, bool)> notify;
    std::function<void(QString, QJsonObject)> diagnostic;
    std::function<bool()> physicalFDown;
    std::function<QDateTime()> wallTime = [] { return QDateTime::currentDateTime(); };
    std::shared_ptr<TaskState> state = std::make_shared<TaskState>();
    TaskContext(Execution &execution, Input &input, Templates &templates, Profile &profile,
                FrameSource source, TextReader textReader);
    void refresh();
    void sleep(double seconds);
    bool wait(const std::function<bool()> &predicate, double seconds, double interval = .05);
    std::optional<Match> find(const QString &name, MatchOptions options = {});
    std::optional<Match> findAny(const QStringList &names, MatchOptions options = {});
    QVector<TextLine> text(QRect area, double threshold = .8);
    QVector<TextLine> text(QRect area, double threshold, Filter filter);
    QVector<TextLine> textScaled(QRect area, double threshold = .8, double scale = 3);
    QVector<TextLine> text(double x, double y, double right, double bottom, double threshold = .8);
    QJsonValue setting(const QString &key, QJsonValue fallback = {}) const;
    void click(QPointF point, double after = 0);
    void click(const Match &match, double after = 0) { click(match.center(), after); }
    void click(const TextLine &text, double after = 0) { click(text.center(), after); }
    void clickRelative(double x, double y, double after = 0, bool hcenter = false);
    void key(const QString &key, double after = 0, double hold = .02);
    QString hotkey(const QString &setting, const QString &fallback) const;
    bool inTeam();
    bool canBackToWorld();
    PartyHud party();
    bool monthlyCard();
    void monthlyWindow();
    bool login();
    bool skipConfirm();
    bool travelButton();
    bool fastTravel();
    bool autoPick();
    bool autoDialog();
};
class TaskScope {
    TaskContext &context_;
    QString previous_;
    QJsonObject overrides_;

  public:
    TaskScope(TaskContext &context, QString id, QJsonObject overrides = {})
        : context_(context), previous_(context.task), overrides_(context.taskOverrides) {
        context_.task = std::move(id);
        context_.taskOverrides = std::move(overrides);
    }
    ~TaskScope() {
        context_.task = std::move(previous_);
        context_.taskOverrides = std::move(overrides_);
    }
    TaskScope(const TaskScope &) = delete;
    TaskScope &operator=(const TaskScope &) = delete;
};
struct TaskDefinition {
    QString id;
    bool trigger = true;
    double interval = .1;
    std::function<bool(TaskContext &)> step;
};
QVector<TaskDefinition> builtinTasks();
std::optional<TextLine> matchingText(const QVector<TextLine> &lines, const QString &pattern);
bool monthlyTextConfirmed(const QVector<TextLine> &lines);
QString monthlyWindowKey(QDateTime now, int hour);
bool rewardTextConfirmed(const QVector<TextLine> &lines);
bool hasContinueMarker(const cv::Mat &frame);
} // namespace okww::runtime
