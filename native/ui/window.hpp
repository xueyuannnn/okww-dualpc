#pragma once
#include "backend.hpp"
#include "app_info.hpp"
#include "classic_ui.hpp"
#include "device_thread_controls.hpp"
#include "update.hpp"
#include <QtConcurrent>
#include <QtWidgets>
#include <optional>
#ifdef OKWW_NATIVE_ONLY
#include "runtime/engine.hpp"
#include "runtime/task_queue.hpp"
#endif
namespace okww {
namespace art { class Archive; }
class Preview final : public QWidget {
    Q_OBJECT
    QImage image_, reduced_;
    QLabel *recognitionOverlay_ = nullptr;
    QRect imageRect() const;

  public:
    explicit Preview(QWidget *parent = nullptr) : QWidget(parent) {
        setMinimumSize(240, 135);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    void setImage(const QImage &image) {
        image_ = image;
        reduced_ = {};
        update();
    }
    QImage currentFrame() const { return image_; }
    QSize imageSize() const { return image_.size(); }
    void setRecognitionOverlay(const QString &text);
    QSize pixelSize() const {
        return {int(std::ceil(width() * devicePixelRatioF())), int(std::ceil(height() * devicePixelRatioF()))};
    }
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
  signals:
    void sampleRequested(QPointF position);
};
class NoWheel final : public QObject {
  public:
    using QObject::QObject;
    bool eventFilter(QObject *o, QEvent *e) override;
};
class Window final : public QMainWindow {
    Q_OBJECT
    friend struct WindowStartupTestAccess;
    QString root_, data_, python_;
    Config config_, deviceDraftConfig_;
#ifdef OKWW_NATIVE_ONLY
    art::Archive *roleAtlas_=nullptr;
    void openRoleAtlas(int selected=0);
    Backend backend_{false};
    std::unique_ptr<runtime::Engine> nativeEngine_;
    int nativeGeneration_ = 0;
    bool nativeRestartPending_ = false;
#else
    Backend backend_;
#endif
    QProcess engine_;
    QByteArray outputBuffer_, errorBuffer_;
    QHash<int, std::function<void(QJsonObject)>> callbacks_;
    QHash<int, std::function<void(QString)>> errorCallbacks_;
    int nextId_ = 1;
    bool engineReady_ = false, busy_ = false, loading_ = false, automation_ = false, closing_ = false;
    bool restartEngine_ = false, previewOnTop_ = false;
    bool teamOperation_ = false;
    bool devicesRunning_ = false, stopRequested_ = false, stoppingDevices_ = false, taskStopped_ = false;
    QString executionError_, retryTaskId_;
    QString engineLoadError_, teamWarningSummary_;
    QPushButton *retryExecution_ = nullptr;
    QPushButton *cancelRecovery_ = nullptr;
    QWidget *deviceSettings_ = nullptr;
    QLabel *deviceSaveStatus_ = nullptr;
    QTimer deviceSaveTimer_;
    bool deviceAutoSaveReady_ = false, deviceSettingsDirty_ = false;
    QJsonObject deviceUiState_;
    QComboBox *inferenceResolution_ = nullptr;
    QCheckBox *cropCapture_ = nullptr;
    std::array<QSpinBox *, 4> cropSpins_{};
    struct StartRequest {
        QString task;
        bool exitAfter;
        double limitSeconds;
        Config config;
        bool connected = false;
        bool waitingForEngine = false;
        QJsonObject queueSnapshot;
        quint64 realtimeTicket = 0;
    };
    std::optional<StartRequest> pendingStart_;
    std::optional<StartRequest> recoveryRequest_;
    QTimer taskRecoveryTimer_;
    QElapsedTimer recoveryRunClock_;
    int taskRecoveryAttempts_ = 0;
    bool automaticStart_ = false;
    void cancelTaskRecovery();
    bool scheduleTaskRecovery(const QJsonObject &event);
    void resumeFailedTask();
    QTimer startupTimer_, closeRetryTimer_;
#ifdef OKWW_NATIVE_ONLY
    QString unattendedTask_;
    QElapsedTimer unattendedClock_;
    int unattendedExitCode_ = 0;
    void finishUnattendedFailure(const QString &error, QJsonObject event);
#endif
    void requestExit();
    std::function<void(Backend &, const Config &)> deviceConnector_;
    std::function<QJsonArray(const Config &)> captureScanner_;
    QLabel *captureScanStatus_ = nullptr;
    QLabel *boxTestStatus_ = nullptr;
    bool minimizeToTray_ = false;
    update::Client *updateClient_ = nullptr;
    QPointer<QDialog> updateDialog_;
    QPointer<QProcess> updatePrepare_;
    QLabel *updateStatus_ = nullptr;
    QPushButton *checkUpdates_ = nullptr;
    QList<update::Release> appReleases_;
    QString pendingUpdatePlan_;
    bool manualUpdateCheck_ = false;
    QWidget *buildAppUpdates();
    void checkAppUpdates(bool manual);
    void showAppUpdates();
    void prepareAppUpdate(const update::Release &release, QDialog *dialog);
    bool launchUpdateInstaller();
    QString hotkey_ = "F9";
    QSystemTrayIcon *tray_ = nullptr;
    QJsonArray editingTeam_;
    QString editingMember_;
    QString editingSource_, editingView_, editingMode_;
    int codeRequest_ = 0;
    QJsonObject catalog_;
    int pendingFieldWrites_ = 0;
    QJsonArray modes_;
    QJsonObject uiPreferences_;
    QString currentTask_, confirmedTask_, engineLaunchTask_;
    quint64 engineLaunchSerial_=0;
    QListWidget *navigation_ = nullptr, *bottomNavigation_ = nullptr, *homeDevices_ = nullptr;
    QHash<QString, QLabel *> globalDescriptions_;
    QTableWidget *scheduleTable_ = nullptr;
    QLabel *characterPortrait_ = nullptr, *teamCompatibility_ = nullptr, *teamWarnings_ = nullptr;
    QLabel *connectionTitle_ = nullptr, *captureConnection_ = nullptr, *boxConnection_ = nullptr,
           *frameParameters_ = nullptr, *frameAge_ = nullptr, *connectionTaskStatus_ = nullptr,
           *previewRate_ = nullptr;
    QPushButton *startConnection_ = nullptr;
    QCheckBox *manualCapture_ = nullptr;
    int previewHeight_ = 405, previewFps_ = 60;
    QElapsedTimer previewRateClock_;
    int previewFrames_ = 0;
    double actualPreviewFps_ = 0;
    FramePtr previewFrame_;
    std::optional<QPointF> previewSamplePosition_;
    QMap<QString, QString> previewSamples_;
    bool previewRecognition_ = false;
    QMap<QString, QPair<QString, i64>> previewRecognitionValues_;
    void setPreviewRecognition(bool enabled);
    void refreshPreviewRecognition();
    QLabel *previewSampleLabel_ = nullptr, *floatingSampleLabel_ = nullptr;
    void samplePreview(QPointF position, bool reset);
    QString previewSampleSource() const;
    std::array<QWidget *, 3> taskInfoPanels_{};
    std::array<std::array<QLabel *, 3>, 3> taskInfoValues_{};
    qint64 taskInfoElapsedSeconds_ = 0;
    QJsonObject combatInfo_;
    QJsonObject taskProgress_;
    QList<QPointer<QWidget>> taskProgressPanels_;
    QWidget *buildExecutionProgress();
    QPointer<QDialog> runtimeErrorDialog_;
    void showExecutionError(const QString &error, QJsonObject event = {});
    void showExecutionErrorPresentation(const QString &error, const QJsonObject &event, const QString &status);
    QElapsedTimer startupErrorClock_;
    quint64 startupErrorGeneration_ = 0;
    QElapsedTimer taskRunClock_;
    QWidget *buildTaskInfo(bool trigger,bool overview=false);
    void refreshTaskInfo();
    QPushButton *manualScreenshotButton(const QString &objectName, QWidget *parent = nullptr);
    void savePreviewPreferences();
    QPushButton *teamModeButton_ = nullptr, *allTeamModesButton_ = nullptr, *saveCodeButton_ = nullptr;
    QHash<QString, int> pageIndices_;
    QHash<QString, classic::ExpandCard *> taskCards_, globalCards_;
    QHash<QString, QPushButton *> taskStarts_, taskStops_, taskPauses_;
    QHash<QString, classic::Switch *> triggerSwitches_;
    QHash<QString, QWidget *> globalPages_;
    bool navigationExpanded_ = false;
    void navigate(const QString &page);
    void applyTheme();
    void renderTaskCards(bool trigger);
    void renderGlobalCards();
    void refreshTaskActions();
    QWidget *capturePage();
    QWidget *homePage();
    QWidget *buildClassicCharacters();
    QWidget *buildClassicSettings();
    QWidget *buildClassicAbout();
    QWidget *buildClassicPreview();
    void updateCharacterPortrait();
    QString characterName(const QString &id) const;
    bool settleCodeEdits();
    void saveCurrentCode();
    void switchTeamCode(QJsonObject request);
    void importTeamArchive(const QString &path, std::function<void(QJsonObject)> done,
                           std::function<void(QString)> failed);
    void requestTeamCode(const QString &source = {});
    void restoreCodeSelection();
    void refreshScheduleTable();
    QWidget *globalGroupPage(const QString &id, const QString &title);
    QWidget *aboutPage();
#ifdef OKWW_NATIVE_ONLY
    QWidget *axisPage();
    QWidget *endgamePage();
    QWidget *queuePage();
    QWidget *triggerBattleChoices(QWidget *parent);
    QWidget *queueDock();
    QWidget *dailyPage();
    QWidget *dungeonIndexPage();
    void importF2Guide();
    void applyDailySettings(QString id,QList<QPair<QString,QJsonValue>> changes,int index=0);
    void readF2Order(const QString &category);
    bool dailySaving_=false;
    QWidget *dualWorkspace(QWidget *devices);
    QWidget *teamWorkspace();
    void mountTeamEditors(bool home);
    QWidget *teamEditorLeft_=nullptr,*teamEditorRight_=nullptr;
    QWidget *teamEditorDetailLeft_=nullptr,*teamEditorDetailRight_=nullptr;
    QWidget *teamEditorHomeLeft_=nullptr,*teamEditorHomeRight_=nullptr;
    QWidget *guideHeader(QString title,QString subtitle,QString section={});
    void showDaily(const QString &id);
    void updateDockVisibility();
    void resizeEvent(QResizeEvent *event) override;
    void captureReview(const QString &report);
    std::function<void()> refreshDock_, refreshDaily_, refreshDailyRun_, refreshTriggerBattle_, refreshTeamHub_;
    std::function<void(QString)> setDailyTarget_;
    QWidget *dockPanel_=nullptr;
    QToolButton *dockToggle_=nullptr;
    QString workspaceId_;
    static constexpr int dockBreakpoint_=845;
    bool dockCollapsed_=false;
    QJsonObject taskById(const QString &id) const;
    std::function<void()> refreshEndgame_, refreshEndgameRun_;
    QString endgameStoppingTask_;
    std::function<void()> refreshQueue_,refreshSavedPlans_;
    std::function<bool()> saveQueue_;
    runtime::TaskQueue taskQueue_;
    bool queueDispatching_ = false;
    QJsonObject queueDispatchSnapshot_;
    QJsonObject queueProgress_;
    QString queueSkipPending_;
    QTimer queueRecoveryTimer_;
    bool queueRecoveryFailure(const QString &error, const QJsonObject &event);
    bool enqueueTask(const QString &id, int matrixProtocol = -1);
    void advanceQueue();
    void queueTaskFinished(const QString &task);
    void queueEngineStatus(const QJsonObject &status);
    void queueFailure(const QString &error);
    QWidget *schedulePage();
    QWidget *templatesPage();
    std::function<void()> refreshTemplates_;
    QWidget *scriptsPage();
    void openWorkshop();
    void importWorkshopEntry(const QJsonObject &entry, QWidget *owner,
                             std::function<void(const QString &)> progress,
                             std::function<void(bool, const QString &)> finished);
    Q_INVOKABLE void updateWorkshop(bool startup = false);
    void notifyWorkshopActivity();
    QString workshopActivityText(const QJsonObject &activity) const;
    void workshopRequest(QJsonObject request, std::function<void(QJsonObject)> done);
    bool workshopBusy_ = false;
    QTimer workshopTimer_;
    QTimer workshopProgressTimer_;
    QElapsedTimer workshopElapsed_;
    QString workshopOperation_;
    QJsonObject workshopActivity_, workshopCatalog_;
    quint64 workshopRevision_ = 0;
    void refreshScripts();
    void showScript(const QString &id);
    void withSavedScript(std::function<void()> action);
    void saveScript(std::function<void()> done = {});
    void scriptAction(QJsonObject command, std::function<void(QJsonObject)> done = {});
    void recordScript();
    QComboBox *scriptChoice_ = nullptr;
    QListWidget *scriptSnippets_ = nullptr;
    QPlainTextEdit *scriptEditor_ = nullptr;
    QLabel *scriptMessage_ = nullptr;
    QSpinBox *scriptRepeat_ = nullptr;
    QCheckBox *scriptContinuous_ = nullptr;
    QString editingScript_;
    bool scriptOperation_ = false;
    bool recording_ = false;
    QFileSystemWatcher *scriptWatcher_ = nullptr;
#endif
    QStackedWidget *pages_ = nullptr;
    QLabel *banner_ = nullptr, *deviceStatus_ = nullptr, *engineStatus_ = nullptr, *taskStatus_ = nullptr;
    QLabel *teamStatus_ = nullptr;
    QPushButton *start_ = nullptr;
    QPlainTextEdit *logs_ = nullptr, *code_ = nullptr;
    QListWidget *taskList_ = nullptr, *triggerList_ = nullptr, *globalList_ = nullptr, *teamList_ = nullptr;
    QWidget *taskForm_ = nullptr, *triggerForm_ = nullptr, *globalForm_ = nullptr;
    QComboBox *backendChoice_ = nullptr, *deviceChoice_ = nullptr, *resolution_ = nullptr, *format_ = nullptr,
              *fps_ = nullptr, *protocol_ = nullptr, *member_ = nullptr;
    QComboBox *codeSource_ = nullptr, *codeView_ = nullptr;
    QStackedWidget *boxForms_ = nullptr;
    QStackedWidget *captureForms_ = nullptr;
    QComboBox *cloudBrowser_ = nullptr;
    QPushButton *openCloudBrowser_ = nullptr;
    QString openedCloudBrowserPreference_;
    void openCloudBrowser();
    void showCloudGameHint(const QString &text);
    QComboBox *captureSource_ = nullptr, *localCaptureTarget_ = nullptr,
              *dxgiMonitor_ = nullptr, *dxgiCaptureFps_ = nullptr, *localInputTarget_ = nullptr;
    QComboBox *originalCapture_ = nullptr, *originalInput_ = nullptr, *originalResolution_ = nullptr;
    QComboBox *ocrThreadsCard_ = nullptr, *ocrThreadsDxgiRemote_ = nullptr,
              *ocrThreadsBrowser_ = nullptr, *ocrThreadsOriginal_ = nullptr;
    QLabel *dxgiRefresh_ = nullptr;
    void scanDesktopTargets();
    QHash<QString, QWidget *> settings_;
    Preview *preview_ = nullptr, *floatingPreview_ = nullptr, *overviewPreview_ = nullptr, *devicePreview_ = nullptr;
    QWidget *floating_ = nullptr;
    QTimer previewTimer_, statusTimer_, recognitionTimer_;
    uint64_t previewSequence_ = 0;
    QSize previewTarget_;
    void updatePreview();
    void buildUi();
    void buildClassicUi();
    QWidget *devicePage();
    QWidget *tasksPage(bool trigger);
    QWidget *charactersPage();
    QWidget *globalPage();
    void startEngine();
    void readEngine();
    Q_SLOT void handleEngineMessage(const QJsonObject &message);
    void setCatalog(const QJsonObject &catalog);
    void showTask(bool trigger);
    void showGlobal();
    void showTeam();
    void loadCode();
    void buildFields(QWidget *target, const QJsonArray &fields,
                     std::function<void(QString, QJsonValue)> changed);
    void flushFieldSaves();
    void editAccountProfiles(QJsonArray profiles, std::function<void(QJsonValue)> changed);
    void send(QJsonObject cmd, std::function<void(QJsonObject)> callback = {},
              std::function<void(QString)> failed = {});
    void runAsync(std::function<QJsonObject()> work, std::function<void(QJsonObject)> done = {});
    void scanDevices();
    void selectCaptureDevice();
    void filterModes();
    void collectSettings();
    Config deviceConfiguration(bool requireSelection) const;
    void queueDeviceSave();
    void saveDeviceSettings();
    void connectDevices();
    void stopDevices();
    void toggleDevices();
    quint64 realtimeStartSerial_ = 0;
    bool consumeRealtimeStart(quint64 ticket);
    device_ui::ThreadState deviceThreadState() const;
    QPushButton *deviceThreadButton(QWidget *parent);
    void prepareConnection(const Config &config);
    void continueStart();
    void failStartup(const QString &error);
    void updateStartControl();
    void pauseExecution();
    void stopTask();
    void pause();
    void startTask(QString id = {}, bool exitAfter = false, double limitSeconds = 0, bool automatic = false);
#ifdef OKWW_NATIVE_ONLY
    void editSchedules(const QString &task = {}, const QString &label = {}, QJsonObject existing = {});
#endif
    void updateStatus();
    void log(QString message);
    QJsonObject selectedTask(bool trigger) const;
    QJsonObject selectedTeam() const;

  protected:
    void closeEvent(QCloseEvent *e) override;
    int borderDrag_=0;
    QPoint borderStart_;
    QRect borderGeometry_;
    qreal borderScale_=1.;
    bool nativeEvent(const QByteArray &, void *, qintptr *) override;

  public:
    Window(QString root, QString data, QString python,
           std::function<void(Backend &, const Config &)> connector = {},
           std::function<QJsonArray(const Config &)> captureScanner = {});
    ~Window() override;
    void smoke(const QString &report, bool integration);
#ifdef OKWW_NATIVE_ONLY
    bool scheduledStart(QString task, bool exitAfter, double limitSeconds);
    void startUnattendedTask(const QString &task, double limitSeconds);
    int unattendedExitCode() const { return unattendedExitCode_; }
#endif
  signals:
    void workshopActivityChanged(const QJsonObject &activity);
    void workshopCatalogUpdated(const QJsonObject &catalog);
    void exitAccepted();
    void taskStartAccepted(const QString &task);
    void startupFailed(const QString &error);
};
} // namespace okww
