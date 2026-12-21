#include "kmbox_timing_limits.hpp"
#include "review_boundary.hpp"
#include "window.hpp"
#include "startup_error_timing.hpp"
#include "windows_compat.hpp"
#include "browser_cloud.hpp"
#include <QDesktopServices>
#include <QUrlQuery>
#include <QCursor>
#include <QScreen>
#ifdef OKWW_NATIVE_ONLY
#include "runtime/diagnostics.hpp"
#include "runtime/endgame_plan.hpp"
#include "runtime/raid_revival_policy.hpp"
#include "role_archive.hpp"
#include "seasonal/seasonal_catalog_sync.hpp"
#endif
namespace okww {
QRect Preview::imageRect() const {
    auto size = image_.size();
    size.scale(this->size(), Qt::KeepAspectRatio);
    return {QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size};
}
void Preview::mousePressEvent(QMouseEvent *event) {
    const auto imageArea = QRectF(imageRect());
    if (event->button() != Qt::LeftButton || image_.isNull() || !imageArea.contains(event->position())) {
        QWidget::mousePressEvent(event);
        return;
    }
    const auto point = event->position() - imageArea.topLeft();
    emit sampleRequested({point.x() / imageArea.width(), point.y() / imageArea.height()});
    event->accept();
}
void Preview::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(rect(), QColor("#111827"));
    if (image_.isNull()) {
        p.setRenderHint(QPainter::Antialiasing);
        QRadialGradient halo(rect().center(),qreal(std::max(width(),height()))*.62);
        halo.setColorAt(0,QColor("#222641"));halo.setColorAt(1,QColor("#0b101c"));p.fillRect(rect(),halo);
        p.setPen(QColor(113,129,170,20));
        for(int x=width()/2%32;x<width();x+=32)p.drawLine(x,0,x,height());
        for(int y=height()/2%32;y<height();y+=32)p.drawLine(0,y,width(),y);
        p.setPen(QPen(QColor("#68668c"),1.5));
        auto c=rect().center(); c.ry()-=14;
        p.drawRoundedRect(QRect(c.x()-18,c.y()-13,36,24),4,4);
        p.drawLine(c.x()-7,c.y()+16,c.x()+7,c.y()+16);
        p.setPen(QColor("#afb8d8"));
        p.drawText(rect().translated(0,24),Qt::AlignCenter, "连接后显示实时画面");
        return;
    }
    const auto dst = imageRect();
    const auto size = dst.size();
    const QSize pixels(int(std::ceil(size.width() * devicePixelRatioF())),
                       int(std::ceil(size.height() * devicePixelRatioF())));
    if (image_.width() > pixels.width() || image_.height() > pixels.height()) {
        // A smaller second window needs area reduction too. Cache it until the
        // frame or window size changes instead of filtering on every repaint.
        if (reduced_.size() != pixels)
            reduced_ = image_.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        p.drawImage(dst, reduced_);
    } else
        p.drawImage(dst, image_);
}
bool NoWheel::eventFilter(QObject *o, QEvent *e) {
    if (e->type() == QEvent::Wheel && (qobject_cast<QAbstractSpinBox *>(o) || qobject_cast<QComboBox *>(o) || qobject_cast<QSlider *>(o))) {
        e->ignore();
        return true;
    }
    return QObject::eventFilter(o, e);
}
static QWidget *scrollArea(QWidget *child) {
    auto s = new QScrollArea;
    s->setWidgetResizable(true);
    s->setFrameShape(QFrame::NoFrame);
    s->setWidget(child);
    return s;
}
class CurrentPageStack final : public QStackedWidget {
  public:
    QSize sizeHint() const override {
        return currentWidget() ? currentWidget()->sizeHint() : QStackedWidget::sizeHint();
    }
    QSize minimumSizeHint() const override {
        return currentWidget() ? currentWidget()->minimumSizeHint() : QStackedWidget::minimumSizeHint();
    }
};
static QFrame *card(const QString &name, QVBoxLayout *layout) {
    auto b = new QFrame;
    b->setObjectName("classicCard");
    auto outer = new QVBoxLayout(b);
    outer->setContentsMargins(16, 16, 16, 16);
    outer->setSpacing(6);
    outer->addWidget(new QLabel(name));
    const QString subtitle = name.startsWith("01") ? "选择采集卡或本机截图方式，展开对应参数。"
                             : name.startsWith("02") ? "选择 KMBox Net 或本机 SendInput，展开对应连接设置。"
                                                     : "修改后点击右上角的“启动线程”生效；设备调试可单独应用配置。";
    auto hint = new QLabel(subtitle);
    hint->setWordWrap(true);
    hint->setObjectName("caption");
    outer->addWidget(hint);
    outer->addSpacing(6);
    layout->setContentsMargins(2, 0, 2, 0);
    layout->setSpacing(8);
    outer->addLayout(layout);
    return b;
}
static QPushButton *button(const QString &label, std::function<void()> fn, QObject *owner) {
    auto b = new QPushButton(label);
    classic::setActionIcon(b);
    QObject::connect(b, &QPushButton::clicked, owner, std::move(fn));
    return b;
}
Window::Window(QString root, QString data, QString python,
               std::function<void(Backend &, const Config &)> connector,
               std::function<QJsonArray(const Config &)> captureScanner)
    : root_(std::move(root)), data_(std::move(data)), python_(std::move(python)),
      config_(Config::load(data_ + "/dualpc.json")), deviceDraftConfig_(config_), deviceConnector_(std::move(connector)),
      captureScanner_(std::move(captureScanner)) {
    QString draftError;
    if (QFile::exists(data_ + "/native-device-settings.json")) {
        try {
            deviceUiState_ = readJson(data_ + "/native-device-settings.json");
            const auto saved = deviceUiState_["config"].toObject();
            for (auto it = saved.begin(); it != saved.end(); ++it) {
                if (it.value().isObject()) {
                    auto section = deviceDraftConfig_.json[it.key()].toObject();
                    const auto incoming = it.value().toObject();
                    for (auto field = incoming.begin(); field != incoming.end(); ++field)
                        section[field.key()] = field.value();
                    deviceDraftConfig_.json[it.key()] = section;
                } else deviceDraftConfig_.json[it.key()] = it.value();
            }
        } catch (const std::exception &error) { draftError = errorText(error); }
    }
    // User sessions always connect the selected device. Old profiles may still
    // carry the removed practice switch; only explicit offline tests use it.
    deviceDraftConfig_.normalizeBox();
    if(deviceDraftConfig_.s("capture.source")=="desktop" && deviceDraftConfig_.s("capture.local_backend")=="WIN32") {
        deviceDraftConfig_.set("capture.local_backend","DXGI");
        deviceDraftConfig_.set("capture.dxgi_follow_refresh",false);
    }
    config_.set("kmbox.dry_run", false);
    deviceDraftConfig_.set("kmbox.dry_run", false);
    deviceSaveTimer_.setSingleShot(true);
    deviceSaveTimer_.setInterval(350);
    connect(&deviceSaveTimer_, &QTimer::timeout, this, &Window::saveDeviceSettings);
    if (!deviceConnector_)
        deviceConnector_ = [](Backend &backend, const Config &config) { backend.start(config); };
    if (!captureScanner_)
        captureScanner_ = [](const Config &config) { return captureCapabilities(config); };
    startupTimer_.setSingleShot(true);
    taskRecoveryTimer_.setSingleShot(true);
    taskRecoveryTimer_.setTimerType(Qt::PreciseTimer);
    connect(&taskRecoveryTimer_, &QTimer::timeout, this, &Window::resumeFailedTask);
    startupTimer_.setInterval(30000);
    connect(&startupTimer_, &QTimer::timeout, this, [this] {
        if (!pendingStart_) return;
        if (pendingStart_->realtimeTicket) {
            pauseExecution();
            failStartup("实时任务启动确认超时，已请求暂停。请检查任务引擎后重试。");
            return;
        }
        const auto state = backend_.snapshot();
        const bool connected = state["capture_connected"].toBool() && state["box"].toObject()["connected"].toBool();
        failStartup(connected && !engineReady_
            ? engineLoadError_.isEmpty()
                ? "任务引擎或脚本目录初始化超时；视频与键鼠已连接，请查看运行日志中的载入错误。"
                : "任务引擎载入失败：" + engineLoadError_
            : "设备连接准备超时，请检查采集来源和键鼠输入。" );
    });
    closeRetryTimer_.setInterval(100);
    connect(&closeRetryTimer_, &QTimer::timeout, this, [this] {
        if (busy_ || pendingFieldWrites_ || teamOperation_)
            return;
#ifdef OKWW_NATIVE_ONLY
        if (scriptOperation_)
            return;
#endif
        closeRetryTimer_.stop();
        close();
    });
    setWindowTitle(product::title);
    setMinimumSize(1000, 680);
#ifndef OKWW_NATIVE_ONLY
    resize(1250, 860);
#endif
    qApp->installEventFilter(new NoWheel(qApp));
    updateClient_ = new update::Client(this);
#ifdef OKWW_NATIVE_ONLY
    const bool interactive=qApp->property("interactiveRoleAtlas").toBool()&&!qApp->property("offlineReview").toBool();
    roleAtlas_=new art::Archive(interactive||qApp->property("previewRoleAtlas").toBool()?art::Archive::directory():QString{},interactive,this);
    setProperty("okww.characterArchive",QVariant::fromValue(static_cast<QObject*>(roleAtlas_)));
    if(interactive)roleAtlas_->startTimer();
#endif
    buildUi();
#ifdef OKWW_NATIVE_ONLY
    // Size the workspaces against the monitor's usable desktop in logical pixels.
    // Do not set a fixed window aspect: each page can reflow as the user resizes.
    auto *openingScreen=QGuiApplication::screenAt(QCursor::pos());
    if(!openingScreen)openingScreen=QGuiApplication::primaryScreen();
    const auto work=openingScreen?openingScreen->availableGeometry():QRect(0,0,1600,960);
    const QSize comfortable(1600,960);
    const auto target=comfortable.boundedTo(work.size()-QSize(24,24)).expandedTo(minimumSize());
    resize(target);
    move(QPoint(work.x()+qMax(0,(work.width()-width())/2),work.y()+qMax(0,(work.height()-height())/2)));
    setProperty("startupWorkArea",work);
    setProperty("startupLayoutSize",size());
#endif
    if (!draftError.isEmpty()) log("设备配置草稿读取失败，已载入上次应用的配置：" + draftError);
    QIcon icon(root_ + "/icons/icon.png");
    if (icon.isNull())
        icon = style()->standardIcon(QStyle::SP_ComputerIcon);
    setWindowIcon(icon);
    tray_ = new QSystemTrayIcon(icon, this);
    tray_->setToolTip(product::title);
    auto trayMenu = new QMenu(this);
    trayMenu->addAction("打开主窗口", this, [this] {
        showNormal();
        raise();
        activateWindow();
    });
    trayMenu->addAction("暂停任务", this, &Window::pause);
    auto exit = trayMenu->addAction("退出", this, &Window::requestExit);
    exit->setObjectName("trayExit");
    tray_->setContextMenu(trayMenu);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason == QSystemTrayIcon::DoubleClick) {
            showNormal();
            raise();
            activateWindow();
        }
    });
    if (!qApp->property("offlineReview").toBool() && QSystemTrayIcon::isSystemTrayAvailable())
        tray_->show();
    connect(&engine_, &QProcess::readyReadStandardOutput, this, &Window::readEngine);
    connect(&engine_, &QProcess::readyReadStandardError, this, [this] {
        errorBuffer_ += engine_.readAllStandardError();
        int n;
        while ((n = int(errorBuffer_.indexOf('\n'))) >= 0) {
            auto line = QString::fromUtf8(errorBuffer_.left(n));
            errorBuffer_.remove(0, n + 1);
            if (line.contains("ERROR") || line.contains("WARNING") || line.contains("Traceback"))
                log(line);
        }
        if (errorBuffer_.size() > 65536)
            errorBuffer_.clear();
    });
    connect(&engine_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        engineReady_ = false;
        automation_ = false;
        try {
            backend_.arm(false);
        } catch (...) {
        }
        callbacks_.clear();
        errorCallbacks_.clear();
        pendingFieldWrites_ = 0;
        engineStatus_->setText("兼容引擎已退出");
        if (restartEngine_ && !busy_ && !closing_) {
            QTimer::singleShot(0, this, &Window::startEngine);
            return;
        }
        if (!closing_)
            log(QString("兼容引擎退出，代码 %1。可点击“重新加载引擎”。").arg(code));
    });
    connect(&engine_, &QProcess::errorOccurred, this,
            [this](auto) { log("兼容引擎启动失败：" + engine_.errorString()); });
    connect(&previewTimer_, &QTimer::timeout, this, &Window::updatePreview);
    previewTimer_.setTimerType(Qt::PreciseTimer);
    if (previewTimer_.interval() <= 0)
        previewTimer_.setInterval(16);
    previewTimer_.start();
    previewRateClock_.start();
    connect(&statusTimer_, &QTimer::timeout, this, &Window::updateStatus);
    statusTimer_.start(500);
    recognitionTimer_.setTimerType(Qt::PreciseTimer);
    recognitionTimer_.setInterval(500);
    connect(&recognitionTimer_, &QTimer::timeout, this, &Window::refreshPreviewRecognition);
    if (previewRecognition_) recognitionTimer_.start();
    if(!qApp->property("offlineReview").toBool()) RegisterHotKey(reinterpret_cast<HWND>(winId()), 1, MOD_NOREPEAT, VK_F9);
    QTimer::singleShot(0, this, &Window::startEngine);
#ifdef OKWW_NATIVE_ONLY
    if (!qApp->property("offlineReview").toBool() && qEnvironmentVariable("QT_QPA_PLATFORM") != "offscreen") {
        // One startup scheduler; opening a view only reads the shared cache.
        QTimer::singleShot(600, this, [this] {
            if(closing_)return;
            updateWorkshop(true);
        });
        const auto startResource=[this](seasonal::Challenge mode,const QString &name,int delay){
            QTimer::singleShot(delay,this,[this,mode,name]{
                using namespace seasonal;
                if(closing_||CatalogSync::offlineOnly())return;
                auto *sync=CatalogSync::shared(mode,data_);
                const auto observer=std::make_shared<QMetaObject::Connection>();
                *observer=connect(sync,&CatalogSync::changed,this,[this,sync,name,observer]{
                    if(sync->busy())return;
                    QObject::disconnect(*observer);
                    const auto &current=sync->catalog();
                    const auto status=sync->message();
                    log(QString("启动资源更新 · %1：%2").arg(name,
                        status.isEmpty()?(current.valid()?QString("已校验第 %1 期").arg(current.cycle):QString("未确认当期")):status));
                });
                sync->refreshAtLaunch();
            });
        };
        startResource(seasonal::Challenge::Tower,"深塔敌情",800);
        startResource(seasonal::Challenge::Sea,"海墟敌情与信物",3000);
        startResource(seasonal::Challenge::Matrix,"矩阵敌情与增幅",5200);
        workshopTimer_.setInterval(60000);
        connect(&workshopTimer_, &QTimer::timeout, this, [this] { updateWorkshop(); });
        workshopTimer_.start();
    }
#endif
    if (!qApp->property("offlineReview").toBool() && qEnvironmentVariable("QT_QPA_PLATFORM") != "offscreen") {
        QTimer::singleShot(8000, this, [this] { checkAppUpdates(false); });
        auto timer = new QTimer(this);
        timer->setInterval(6*60*60*1000);
        connect(timer, &QTimer::timeout, this, [this] { checkAppUpdates(false); });
        timer->start();
    }
}
Window::~Window() {
    updateClient_->cancel();
    if (updatePrepare_ && updatePrepare_->state() != QProcess::NotRunning) {
        updatePrepare_->kill();
        updatePrepare_->waitForFinished(2000);
    }
    closing_ = true;
    deviceAutoSaveReady_ = false;
    deviceSaveTimer_.stop();
    for (auto object : deviceSettings_->findChildren<QObject *>())
        disconnect(object, nullptr, this, nullptr);
    // Focus can change while QWidget destroys its children, after our members are gone.
    for (auto timer : findChildren<QTimer *>())
        if (timer->property("fieldAutoSave").toBool()) {
            timer->stop();
            disconnect(qApp, nullptr, timer->parent(), nullptr);
        }
    previewTimer_.stop();
    statusTimer_.stop();
    recognitionTimer_.stop();
    UnregisterHotKey(reinterpret_cast<HWND>(winId()), 1);
#ifdef OKWW_NATIVE_ONLY
    nativeEngine_.reset();
#endif
    if (engine_.state() != QProcess::NotRunning) {
        engine_.write("{\"op\":\"shutdown\"}\n");
        if (!engine_.waitForFinished(4000)) {
            engine_.kill();
            engine_.waitForFinished(2000);
        }
    }
    backend_.stop();
    if (floating_)
        delete floating_;
}
bool Window::nativeEvent(const QByteArray &, void *message, qintptr *result) {
    auto m = static_cast<MSG *>(message);
    const auto hwnd=m->hwnd;
    const auto edgeCode=[](int hit){return hit>=HTLEFT&&hit<=HTBOTTOMRIGHT;};
    if(m->message==WM_NCLBUTTONDOWN&&edgeCode(int(m->wParam))&&!isMaximized()&&!isFullScreen()){
        POINT screen{};GetCursorPos(&screen);
        borderStart_=QPoint(int(screen.x),int(screen.y));borderGeometry_=geometry();borderScale_=devicePixelRatioF();
        borderDrag_=int(m->wParam);SetCapture(hwnd);*result=0;return true;
    }
    if(borderDrag_&&m->message==WM_MOUSEMOVE){
        POINT screen{};GetCursorPos(&screen);
        const int dx=qRound((screen.x-borderStart_.x())/borderScale_);
        const int dy=qRound((screen.y-borderStart_.y())/borderScale_);
        const auto old=borderGeometry_;
        const bool left=borderDrag_==HTLEFT||borderDrag_==HTTOPLEFT||borderDrag_==HTBOTTOMLEFT;
        const bool right=borderDrag_==HTRIGHT||borderDrag_==HTTOPRIGHT||borderDrag_==HTBOTTOMRIGHT;
        const bool top=borderDrag_==HTTOP||borderDrag_==HTTOPLEFT||borderDrag_==HTTOPRIGHT;
        const bool bottom=borderDrag_==HTBOTTOM||borderDrag_==HTBOTTOMLEFT||borderDrag_==HTBOTTOMRIGHT;
        const int w=qBound(minimumWidth(),old.width()+(right?dx:left?-dx:0),maximumWidth());
        const int h=qBound(minimumHeight(),old.height()+(bottom?dy:top?-dy:0),maximumHeight());
        setGeometry(old.x()+(left?old.width()-w:0),old.y()+(top?old.height()-h:0),w,h);
        *result=0;return true;
    }
    if(borderDrag_&&(m->message==WM_LBUTTONUP||m->message==WM_NCLBUTTONUP||
                     m->message==WM_CAPTURECHANGED||m->message==WM_CANCELMODE)){
        borderDrag_=0;if(GetCapture()==hwnd)ReleaseCapture();
    }
    if(m->message==WM_SETCURSOR&&edgeCode(LOWORD(m->lParam))){
        const int hit=LOWORD(m->lParam);
        const auto cursor=hit==HTLEFT||hit==HTRIGHT?IDC_SIZEWE:hit==HTTOP||hit==HTBOTTOM?IDC_SIZENS:
            hit==HTTOPLEFT||hit==HTBOTTOMRIGHT?IDC_SIZENWSE:IDC_SIZENESW;
        SetCursor(LoadCursorW(nullptr,cursor));*result=TRUE;return true;
    }
    if (m->message == WM_NCHITTEST && !isMaximized() && !isFullScreen()) {
        RECT r{};
        const POINT point{short(LOWORD(m->lParam)),short(HIWORD(m->lParam))};
        if(!GetWindowRect(hwnd,&r)||!PtInRect(&r,point))return false;
        const int edge = std::max(7, int(wincompat::dpiForWindow(hwnd) * 8 / 96));
        const bool left = point.x < r.left + edge, right = point.x >= r.right - edge,
                   top = point.y < r.top + edge, bottom = point.y >= r.bottom - edge;
        if (top || bottom || left || right) {
            *result = top      ? (left    ? HTTOPLEFT
                                  : right ? HTTOPRIGHT
                                          : HTTOP)
                      : bottom ? (left    ? HTBOTTOMLEFT
                                  : right ? HTBOTTOMRIGHT
                                          : HTBOTTOM)
                      : left   ? HTLEFT
                               : HTRIGHT;
            return true;
        }
    }
    if (m->message == WM_HOTKEY && m->wParam == 1) {
        if (!backend_.physicalHotkey(HIWORD(m->lParam))) { *result = 0; return true; }
#ifdef OKWW_NATIVE_ONLY
        if (recording_) {
            backend_.arm(false);
            *result = 0;
            return true;
        }
#endif
        (automation_ || pendingStart_) ? pause() : startTask();
        *result = 0;
        return true;
    }
    return false;
}
void Window::requestExit() {
    cancelTaskRecovery();
    closing_ = true;
    close();
}
void Window::closeEvent(QCloseEvent *e) {
    saveDeviceSettings();
    flushFieldSaves();
    if (pendingStart_) {
        if (closing_)
            stopDevices();
        else
            pause();
    }
    if (busy_) {
        log("正在结束设备操作，完成后将自动退出。");
        closing_ = true;
        closeRetryTimer_.start();
        e->ignore();
        return;
    }
    if (minimizeToTray_ && !closing_ && tray_ && tray_->isVisible()) {
        hide();
        e->ignore();
        return;
    }
    if (pendingFieldWrites_) {
        log("正在保存实时触发配置，完成后将自动退出。");
        closing_ = true;
        closeRetryTimer_.start();
        e->ignore();
        return;
    }
    if (teamOperation_) {
        log("正在切换队伍代码，完成后将自动退出。");
        closing_ = true;
        closeRetryTimer_.start();
        e->ignore();
        return;
    }
#ifdef OKWW_NATIVE_ONLY
    if (scriptOperation_) {
        log("正在保存脚本，完成后将自动退出。");
        closing_ = true;
        closeRetryTimer_.start();
        e->ignore();
        return;
    }
    if (scriptEditor_ && !editingScript_.isEmpty() && scriptEditor_->document()->isModified()) {
        e->ignore();
        const bool explicitExit = closing_;
        // Cancel keeps the application usable; Save resumes once its async write completes.
        closing_ = false;
        withSavedScript([this, explicitExit] {
            closing_ = explicitExit;
            QTimer::singleShot(0, this, &QWidget::close);
        });
        return;
    }
#endif
    if (!pendingUpdatePlan_.isEmpty() && !launchUpdateInstaller()) {
        closing_ = false;
        e->ignore();
        return;
    }
    closing_ = true;
    closeRetryTimer_.stop();
    pause();
    if (tray_)
        tray_->hide();
    if (floating_)
        floating_->hide();
    e->accept();
    // Closing an already hidden QWidget does not emit lastWindowClosed.
    emit exitAccepted();
}
void Window::log(QString msg) {
    auto bar=logs_->verticalScrollBar();
    const int position=bar->value();
    const bool frozen=logs_->property("freezeScroll").toBool();
    logs_->appendPlainText(QTime::currentTime().toString("HH:mm:ss  ") + msg);
    if(frozen)bar->setValue(position);
    banner_->setText(msg);
    if (msg.contains("失败") || msg.contains("错误") || msg.startsWith("请") || msg.contains("已保存")) {
        banner_->show();
        QTimer::singleShot(5000, this, [this, msg] {
            if (banner_->text() == msg)
                banner_->hide();
        });
    }
#ifdef OKWW_NATIVE_ONLY
    const auto folder = data_ + "/logs";
    QDir().mkpath(folder);
    const auto path = folder + "/native.log";
    if (QFileInfo(path).size() > 5 * 1024 * 1024) {
        QFile::remove(path + ".2");
        QFile::rename(path + ".1", path + ".2");
        QFile::rename(path, path + ".1");
    }
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append))
        file.write((QDateTime::currentDateTime().toString(Qt::ISODateWithMs) + "  " + msg + '\n').toUtf8());
#endif
}
void Window::buildUi() { buildClassicUi(); }
QWidget *Window::devicePage() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    auto pageHeader = new QHBoxLayout;
    auto title = new QLabel("双机设置");
    title->setObjectName("pageTitle");
    pageHeader->addWidget(title);
    pageHeader->addStretch();
    auto refresh = button("检测设备与参数", [this] { scanDevices(); }, this);
    refresh->setObjectName("refreshDevices");
    classic::setFluentIcon(refresh, "Sync");
    deviceSaveStatus_ = new QLabel("参数修改后自动保存");
    deviceSaveStatus_->setObjectName("deviceSaveStatus");
    deviceSaveStatus_->setProperty("caption", true);
    deviceSaveStatus_->setWordWrap(true);
    deviceSaveStatus_->setFixedHeight(34);
    deviceSaveStatus_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    deviceSaveStatus_->setMinimumWidth(90);
    deviceSaveStatus_->setMaximumWidth(300);
    deviceSaveStatus_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    pageHeader->addWidget(deviceSaveStatus_, 8);
    retryExecution_ = button("重试任务", [this] { startTask(retryTaskId_); }, this);
    retryExecution_->setObjectName("retryExecution");
    device_ui::reserve(retryExecution_, 116);
    retryExecution_->hide();
    pageHeader->addWidget(retryExecution_);
    cancelRecovery_ = button("取消自动重试", [this] {
        cancelTaskRecovery();
        updateStartControl();
        banner_->setText("已取消自动重试 · " + executionError_);
    }, this);
    device_ui::reserve(cancelRecovery_, 124);
    cancelRecovery_->hide();
    pageHeader->addWidget(cancelRecovery_);
    start_ = button("启动线程", [this] { toggleDevices(); }, this);
    start_->setObjectName("deviceThreadStart");
    start_->setProperty("primary", true);
    start_->setProperty("automationControl", true);
    device_ui::reserve(start_, 132);
    pageHeader->addWidget(start_);
    layout->addLayout(pageHeader);
    auto pageLayout = layout;
    deviceSettings_ = new QWidget;
    deviceSettings_->setObjectName("deviceSettings");
    layout = new QVBoxLayout(deviceSettings_);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto deviceScroll = qobject_cast<QScrollArea *>(scrollArea(deviceSettings_));
    pageLayout->addWidget(deviceScroll, 1);
    auto pageNote = new QLabel("右上角的“启动线程”连接设备并运行实时任务；“停止”释放设备。F9 仅暂停或继续自动任务。");
    pageNote->setObjectName("caption");
    pageNote->setWordWrap(true);
    layout->addWidget(pageNote);
    auto connection = new QFrame;
    connection->setObjectName("classicCard");
    auto connectionLayout = new QVBoxLayout(connection);
    connectionLayout->setContentsMargins(16, 14, 16, 14);
    auto controls = new QHBoxLayout;
    connectionTitle_ = new QLabel("设备状态 · 未连接");
    connectionTitle_->setObjectName("cardTitle");
    controls->addWidget(connectionTitle_);
    controls->addStretch();
    auto phase = new QLabel;
    phase->setObjectName("deviceThreadStatus");
    phase->setProperty("caption", true);
    phase->setFixedSize(168, 34);
    phase->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    controls->addWidget(phase);
    phase->setText(deviceThreadState().description());
    connectionLayout->addLayout(controls);
    auto diagnostics = new classic::ExpandCard("设备调试（可选）", "仅预览、校准或测试设备时展开，不运行自动任务。");
    diagnostics->setObjectName("deviceDiagnostics");
    diagnostics->setHeaderIcon("Setting");
    diagnostics->setExpanded(false);
    auto debugControls = new QHBoxLayout(diagnostics->body());
    debugControls->setContentsMargins(16, 8, 16, 12);
    auto startThread = button("仅连接预览", [this] { connectDevices(); }, this);
    startConnection_ = startThread;
    startThread->setObjectName("previewConnection");
    device_ui::reserve(startThread, 150);
    debugControls->addWidget(startThread);
    auto stopThread = button(
        "断开设备",
        [this] { stopDevices(); },
        this);
    stopThread->setObjectName("stopThread");
    device_ui::reserve(stopThread, 125);
    debugControls->addWidget(stopThread);
    debugControls->addStretch();
    auto moveTest = button(
        "测试移动 ↘ 40 px",
        [this] {
            if (busy_ || pendingStart_ || closing_ || stoppingDevices_ || stopRequested_)
                return;
            if (review::blockedAction("device/testMove")) return;
            boxTestStatus_->setText("正在测试移动…");
            boxTestStatus_->show();
            runAsync(
                [this] {
                    try {
                        return backend_.testMove();
                    } catch (const std::exception &error) {
                        return QJsonObject{{"test_error", errorText(error)}};
                    }
                },
                [this](auto result) {
                    const auto error = result["test_error"].toString();
                    const auto message = !error.isEmpty() ? "测试失败：" + error
                        : result["dry_run"].toBool() ? QString("离线测试完成：已记录向右、向下各 40 px，不向实物发送。")
                        : QString("测试指令已发送：向右、向下各 40 px。任务保持当前运行状态。");
                    boxTestStatus_->setText(message);
                    log(message);
                });
        },
        this);
    moveTest->setObjectName("boxTest");
    moveTest->setEnabled(false);
    moveTest->setToolTip("任务运行中也可测试，保留当前按键和鼠标按住状态；位移可能被脚本的后续移动覆盖。");
    auto statuses = new QHBoxLayout;
    const auto status = [&](QString heading, QLabel *&value) {
        auto column = new QVBoxLayout;
        auto caption = new QLabel(heading);
        caption->setObjectName("metricCaption");
        column->addWidget(caption);
        value = new QLabel("—");
        value->setObjectName("metricValue");
        value->setFixedHeight(std::max(44, 2 * value->fontMetrics().lineSpacing() + 6));
        value->setWordWrap(true);
        column->addWidget(value);
        statuses->addLayout(column, 1);
    };
    status("视频采集", captureConnection_);
    status("键鼠控制", boxConnection_);
    status("实际画面", frameParameters_);
    status("软件帧龄", frameAge_);
    connectionLayout->addLayout(statuses);
    deviceStatus_ = new QLabel("点击右上角的“启动线程”自动连接设备并运行任务。");
    deviceStatus_->setObjectName("caption");
    deviceStatus_->setWordWrap(false);
    deviceStatus_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    deviceStatus_->setFixedHeight(22);
    connectionLayout->addWidget(deviceStatus_);
    connectionTaskStatus_ =
        new QLabel("副本等任务可在任务页直接开始，设备会自动连接。");
    connectionTaskStatus_->setObjectName("caption");
    connectionTaskStatus_->setWordWrap(true);
    connectionTaskStatus_->setFixedHeight(std::max(38, 2 * connectionTaskStatus_->fontMetrics().lineSpacing() + 4));
    connectionLayout->addWidget(connectionTaskStatus_);
    // A previously saved value must remain editable, not be silently clamped
    // or overwritten by an unrelated change (including a source switch).
    auto fixTiming = new QPushButton("修正无效时长 · 恢复默认");
    fixTiming->setObjectName("deviceTimingRepair");
    fixTiming->setToolTip("仅修正不在校验范围内的定位等待或界面点击按住时长，保存草稿，不连接设备。");
    device_ui::reserve(fixTiming, 158);
    fixTiming->hide();
    controls->insertWidget(2, fixTiming);
    layout->addWidget(connection);
    layout->addWidget(diagnostics);
    auto captureLayout = new QVBoxLayout;
    auto sourceRow = new QHBoxLayout;
    auto sourceLabel = new QLabel("采集方式");
    sourceLabel->setFixedWidth(116);
    captureSource_ = new classic::ComboBox;
    captureSource_->setObjectName("captureSource");
    captureSource_->addItem("采集卡采集", "card");
    captureSource_->addItem("原版单机", "DXGI_LOCAL");
    captureSource_->addItem("DXGI 远程模式", "DXGI_REMOTE");
    captureSource_->addItem("网页云游戏", "browser");
    const auto source = deviceDraftConfig_.browserCloud() ? QString("browser") :
        deviceDraftConfig_.s("capture.source") == "desktop"
            ? (deviceDraftConfig_.s("capture.recognition_mode")=="remote" ? "DXGI_REMOTE" : "DXGI_LOCAL") : "card";
    captureSource_->setCurrentIndex(std::max(0, captureSource_->findData(source)));
    sourceRow->addWidget(sourceLabel); sourceRow->addWidget(captureSource_,1);
    captureLayout->addLayout(sourceRow);
    captureForms_ = new CurrentPageStack;
    captureForms_->setObjectName("captureSourceForms");
    captureForms_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Maximum);
    auto cardCapture = new QWidget;
    auto cap = new QVBoxLayout(cardCapture);
    cap->setContentsMargins(0,10,0,0);
    auto row = new QHBoxLayout;
    backendChoice_ = new classic::ComboBox;
    backendChoice_->setObjectName("captureBackend");
    backendChoice_->addItem("DirectShow", "DSHOW");
    backendChoice_->addItem("Media Foundation", "MSMF");
    backendChoice_->setCurrentIndex(std::max(0, backendChoice_->findData(deviceDraftConfig_.s("capture.backend"))));
    deviceChoice_ = new classic::ComboBox;
    deviceChoice_->setObjectName("captureDevice");
    deviceChoice_->setProperty("captureBackend", backendChoice_->currentData());
    deviceChoice_->setMinimumWidth(150);
    deviceChoice_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    deviceChoice_->setMinimumContentsLength(16);
    deviceChoice_->addItem(deviceDraftConfig_.s("capture.device_name").isEmpty() ? "请选择采集卡"
                                                                      : deviceDraftConfig_.s("capture.device_name"),
                           QJsonObject{{"name", deviceDraftConfig_.s("capture.device_name")},
                                       {"path", deviceDraftConfig_.s("capture.device_path")},
                                       {"index", deviceDraftConfig_.n("capture.device_index")}}
                               .toVariantMap());
    auto deviceLabel = new QLabel("采集设备");
    deviceLabel->setFixedWidth(116);
    row->addWidget(deviceLabel);
    row->addWidget(deviceChoice_, 1);
    row->addWidget(refresh);
    cap->addLayout(row);
    captureScanStatus_ = new QLabel("点击“检测设备与参数”，一次读取各设备支持的 NV12 和 RGB24 参数。");
    captureScanStatus_->setObjectName("captureScanStatus");
    captureScanStatus_->setProperty("caption", true);
    captureScanStatus_->setWordWrap(true);
    cap->addWidget(captureScanStatus_);
    resolution_ = new classic::ComboBox;
    resolution_->setObjectName("captureResolution");
    resolution_->setPlaceholderText("暂无可用分辨率");
    resolution_->addItem(QString("%1 × %2").arg(deviceDraftConfig_.n("capture.width")).arg(deviceDraftConfig_.n("capture.height")),
                         QVariantList{deviceDraftConfig_.n("capture.width"), deviceDraftConfig_.n("capture.height")});
    resolution_->setCurrentIndex(0);
    format_ = new classic::ComboBox;
    format_->setObjectName("captureFormat");
    format_->addItem("NV12", "NV12");
    format_->addItem("RGB24", "RGB3");
    format_->setCurrentIndex(std::max(0, format_->findData(deviceDraftConfig_.s("capture.fourcc"))));
    fps_ = new classic::ComboBox;
    fps_->setObjectName("captureFps");
    fps_->setPlaceholderText("暂无可用帧率");
    fps_->addItem(QString::number(deviceDraftConfig_.d("capture.fps")), deviceDraftConfig_.d("capture.fps"));
    fps_->setCurrentIndex(0);
    auto parameters = new QGridLayout;
    parameters->setObjectName("classicVideoParameters");
    parameters->setContentsMargins(0,0,0,0);
    parameters->setHorizontalSpacing(12);
    int column=0;
    for(auto [title,control]:QList<QPair<QString,QComboBox*>>{{"图像格式",format_},{"分辨率",resolution_},{"帧率",fps_}}){
        auto *caption=new QLabel(title);caption->setObjectName("caption");caption->setBuddy(control);
        parameters->addWidget(caption,0,column);
        parameters->addWidget(control,1,column);
        parameters->setColumnStretch(column++,1);
    }
    cap->addLayout(parameters);
    const int hwThreads = std::max(1, QThread::idealThreadCount());
    const int maxOcrThreads = std::clamp(hwThreads, 1, 16);
    auto makeOcrThreadsBox = [&](const char *objectName, const char *configKey, int fallback) {
        auto box = new classic::ComboBox;
        box->setObjectName(objectName);
        const int cappedFallback = std::min(fallback, maxOcrThreads);
        for (int n : {1, 2, 3, 4, 6, 8, 12, 16}) {
            if (n <= maxOcrThreads) box->addItem(QString("%1 线程").arg(n), n);
        }
        if (box->count() == 0) box->addItem("1 线程", 1);
        const auto raw = deviceDraftConfig_.get(configKey);
        const int saved = std::clamp(
            raw.isDouble() && raw.toInt(0) > 0 ? raw.toInt(cappedFallback) : cappedFallback,
            1, maxOcrThreads);
        int idx = box->findData(saved);
        if (idx < 0) {
            box->addItem(QString("%1 线程").arg(saved), saved);
            idx = box->findData(saved);
        }
        box->setCurrentIndex(std::max(0, idx));
        box->setToolTip(QString("检测到本机 CPU 共 %1 个逻辑核心，上限已自动限制为 %2 线程。").arg(hwThreads).arg(maxOcrThreads));
        return box;
    };
    auto cardOcrRow = new QFormLayout;
    ocrThreadsCard_ = makeOcrThreadsBox("ocrThreadsCard", "capture.ocr_threads_card", 4);
    cardOcrRow->addRow("文字识别线程", ocrThreadsCard_);
    cap->addLayout(cardOcrRow);
    auto note = new QLabel("按所选格式显示驱动支持的分辨率和帧率。RGB24 使用独立的战斗颜色识别配置。");
    note->setWordWrap(true);
    cap->addWidget(note);
    captureForms_->addWidget(cardCapture);
    auto dxgiPanel=new QWidget;
    auto dxgiForm=new QFormLayout(dxgiPanel);
    dxgiForm->setContentsMargins(0,10,0,0);
    dxgiMonitor_=new classic::ComboBox;
    dxgiMonitor_->setObjectName("dxgiMonitor");
    dxgiMonitor_->addItem("主显示器 · 自动选择",QString{});
    auto dxgiTargetSettings=new QWidget;
    dxgiTargetSettings->setObjectName("dxgiTargetSettings");
    auto dxgiTargetForm=new QFormLayout(dxgiTargetSettings);
    dxgiTargetForm->setContentsMargins(0,0,0,0);
    auto dxgiTargetRow=new QHBoxLayout;
    dxgiTargetRow->addWidget(dxgiMonitor_,1);
    auto refreshDxgi=button("刷新显示器",[this]{scanDesktopTargets();},this);
    refreshDxgi->setObjectName("refreshDxgiDisplays");
    dxgiTargetRow->addWidget(refreshDxgi);
    dxgiTargetForm->addRow("DXGI 采集显示器",dxgiTargetRow);
    dxgiCaptureFps_=new classic::ComboBox;
    dxgiCaptureFps_->setObjectName("dxgiCaptureFps");
    dxgiCaptureFps_->setEditable(true);
    dxgiCaptureFps_->addItem("跟随显示器刷新率");
    for (int fps : {30,60,120,144,165,240}) dxgiCaptureFps_->addItem(QString::number(fps));
    dxgiCaptureFps_->lineEdit()->setValidator(new QRegularExpressionValidator(
        QRegularExpression("跟随显示器刷新率|[1-9][0-9]{0,2}|1000"),dxgiCaptureFps_));
    if (!deviceDraftConfig_.b("capture.dxgi_follow_refresh"))
        dxgiCaptureFps_->setCurrentText(QString::number(deviceDraftConfig_.n("capture.local_fps")));
    dxgiRefresh_=new QLabel("连接时读取显示器刷新率");
    dxgiRefresh_->setObjectName("dxgiRefreshRate");
    dxgiRefresh_->setProperty("caption",true);
    dxgiForm->addRow("采集帧率",dxgiCaptureFps_);
    ocrThreadsDxgiRemote_ = makeOcrThreadsBox("ocrThreadsDxgiRemote", "capture.ocr_threads_dxgi_remote", 4);
    dxgiForm->addRow("文字识别线程", ocrThreadsDxgiRemote_);
    dxgiForm->addRow(dxgiRefresh_);
    captureForms_->addWidget(dxgiPanel);
    auto cloudPanel = new QWidget;
    auto cloudLayout = new QVBoxLayout(cloudPanel);
    cloudLayout->setContentsMargins(0, 8, 0, 0);
    auto cloudBrowserRow = new QFormLayout;
    cloudBrowser_ = new classic::ComboBox;
    cloudBrowser_->setObjectName("cloudBrowserChoice");
    cloudBrowser_->addItem("跟随系统默认", "auto");
    cloudBrowser_->addItem("Google Chrome", "chrome");
    cloudBrowser_->addItem("Microsoft Edge", "edge");
    cloudBrowser_->setCurrentIndex(std::max(0, cloudBrowser_->findData(deviceDraftConfig_.s("capture.cloud_browser"))));
    auto cloudActions = new QHBoxLayout;
    cloudActions->addWidget(cloudBrowser_, 1);
    openCloudBrowser_ = button("打开云游戏浏览器", [this] { openCloudBrowser(); }, this);
    openCloudBrowser_->setObjectName("openBrowserCloud");
    cloudActions->addWidget(openCloudBrowser_);
    cloudBrowserRow->addRow("云游戏浏览器", cloudActions);
    ocrThreadsBrowser_ = makeOcrThreadsBox("ocrThreadsBrowser", "capture.ocr_threads_browser", 2);
    cloudBrowserRow->addRow("文字识别线程", ocrThreadsBrowser_);
    cloudLayout->addLayout(cloudBrowserRow);
    auto cloudHint = new QLabel("先打开云游戏浏览器并登录，再点右上角的“启动线程”。开始只连接现有专用窗口；登录状态会保留。");
    cloudHint->setWordWrap(true);
    cloudLayout->addWidget(cloudHint);
    captureForms_->addWidget(cloudPanel);
    auto originalPanel = new QWidget;
    auto originalForm = new QFormLayout(originalPanel);
    originalForm->setContentsMargins(0, 10, 0, 0);
    originalCapture_ = new classic::ComboBox;
    originalCapture_->setObjectName("originalCapture");
    originalCapture_->addItem("Windows Graphics Capture（推荐）", "WGC");
    originalCapture_->addItem("Windows Graphics Capture HDR", "WGC_HDR");
    originalCapture_->addItem("BitBlt · 完整窗口", "BitBlt_RenderFull");
    originalCapture_->setCurrentIndex(std::max(0, originalCapture_->findData(deviceDraftConfig_.s("original_pc.capture"))));
    originalForm->addRow("截图方式", originalCapture_);
    originalResolution_ = new classic::ComboBox;
    originalResolution_->setObjectName("originalResolution");
    for (auto size : {QSize(1280, 720), QSize(1600, 900), QSize(1920, 1080), QSize(2560, 1440)}) {
        originalResolution_->addItem(QString("%1 × %2").arg(size.width()).arg(size.height()), size);
    }
    originalResolution_->setCurrentIndex(std::max(0, originalResolution_->findData(QSize(
        deviceDraftConfig_.n("original_pc.recognition_width"), deviceDraftConfig_.n("original_pc.recognition_height")))));
    originalForm->addRow("任务识别分辨率", originalResolution_);
    ocrThreadsOriginal_ = makeOcrThreadsBox("ocrThreadsOriginal", "capture.ocr_threads_original", 2);
    originalForm->addRow("文字识别线程", ocrThreadsOriginal_);
    auto originalCaptureHint = new QLabel("自动定位鸣潮窗口。游戏画面保持 16:9，建议使用 720p 或更高分辨率。HDR 方式适用于 Windows 自动 HDR。");
    originalCaptureHint->setWordWrap(true);
    originalForm->addRow(originalCaptureHint);
    captureForms_->addWidget(originalPanel);
    auto targetRow = new QHBoxLayout;
    localCaptureTarget_ = new classic::ComboBox;
    localCaptureTarget_->setObjectName("localCaptureTarget");
    localCaptureTarget_->setMinimumWidth(180);
    localCaptureTarget_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    localCaptureTarget_->setMinimumContentsLength(24);
    const auto savedTarget = deviceDraftConfig_.get("capture.local_target").toObject();
    localCaptureTarget_->addItem(savedTarget.isEmpty() ? "按显示器采集（默认）" : savedTarget["label"].toString(), savedTarget.toVariantMap());
    targetRow->addWidget(localCaptureTarget_,1);
    auto refreshLocal = button("刷新窗口列表", [this]{scanDesktopTargets();}, this);
    refreshLocal->setObjectName("refreshLocalCapture");
    targetRow->addWidget(refreshLocal);
    dxgiTargetForm->addRow("采集窗口（可选）",targetRow);
    captureLayout->addWidget(captureForms_);
    auto overlayHint = new QLabel("建议关闭 NVIDIA 帧率统计及其他性能悬浮层，避免遮挡体力、队伍和技能信息，影响识别。");
    overlayHint->setObjectName("captureOverlayHint");
    overlayHint->setWordWrap(true);
    overlayHint->setProperty("caption", true);
    captureLayout->addWidget(overlayHint);
    auto remoteFullscreenHint=new QLabel("若使用远程软件，建议开启全屏模式；也可在高级设置选择可见窗口，确保窗口内游戏画面完整且为 16:9。");
    remoteFullscreenHint->setObjectName("remoteFullscreenHint");
    remoteFullscreenHint->setWordWrap(true);
    captureLayout->addWidget(remoteFullscreenHint);
    auto deviceColumns = new QVBoxLayout;
    deviceColumns->setSpacing(12);
    auto captureCard = card("01  视频采集", captureLayout);
    captureCard->setObjectName("deviceCaptureCard");
    captureCard->setProperty("classicCard", true);
    deviceColumns->addWidget(captureCard);
    connect(resolution_, &QComboBox::currentIndexChanged, this, [this] { filterModes(); });
    connect(format_, &QComboBox::currentIndexChanged, this, [this] {
        const auto device = QJsonObject::fromVariantMap(deviceChoice_->currentData().toMap());
        if (!device.isEmpty() && !device.contains("modes")) {
            const QSignalBlocker resolutionBlock(resolution_), fpsBlock(fps_);
            resolution_->clear();
            fps_->clear();
            captureScanStatus_->setText("请检测设备与参数，或在高级设置手动填写采集参数。");
            return;
        }
        selectCaptureDevice();
    });
    connect(deviceChoice_, &QComboBox::currentIndexChanged, this, [this] { selectCaptureDevice(); });
    connect(backendChoice_, &QComboBox::currentIndexChanged, this, [this] {
        if (busy_ || backend_.snapshot()["running"].toBool()) {
            const QSignalBlocker blocker(backendChoice_);
            backendChoice_->setCurrentIndex(backendChoice_->findData(deviceChoice_->property("captureBackend")));
            log("请先停止设备连接，再切换采集后端。");
            return;
        }
        scanDevices();
    });
    auto box = new QVBoxLayout;
    protocol_ = new classic::ComboBox;
    protocol_->setObjectName("boxProtocol");
    protocol_->addItem("KMBox Net · 网络", "kmbox_net");
    protocol_->addItem("SendInput · 本机键鼠", "sendinput");
    protocol_->setCurrentIndex(std::max(0, protocol_->findData(deviceDraftConfig_.s("kmbox.protocol"))));
    auto protocolRow = new QHBoxLayout;
    auto protocolLabel = new QLabel("输入方式");
    protocolLabel->setFixedWidth(116);
    protocolRow->addWidget(protocolLabel);
    protocolRow->addWidget(protocol_, 1);
    box->addLayout(protocolRow);
    boxForms_ = new CurrentPageStack;
    boxForms_->setObjectName("boxConnectionForms");
    boxForms_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    auto addField = [this](QFormLayout *f, QString label, QString key, bool integer = false, double low = 0,
                           double high = 65535) {
        QWidget *w;
        if (integer) {
            auto s = new QSpinBox;
            s->setRange(int(low), int(high));
            s->setValue(deviceDraftConfig_.n(key));
            w = s;
        } else {
            auto s = new QLineEdit(deviceDraftConfig_.s(key));
            w = s;
        }
        f->addRow(label, w);
        w->setObjectName(key);
        w->setAccessibleName(label);
        settings_[key] = w;
        return w;
    };
    auto addDecimal = [this](QFormLayout *f, const QString &label, const QString &key, double low,
                             double high) {
        auto spin = new QDoubleSpinBox;
        spin->setDecimals(4);
        const bool timing = key == "kmbox.position_settle" || key == "kmbox.ui_click_hold";
        // Config::get uses local-mode effective constants. The form edits the
        // persisted network settings, even when that form is currently hidden.
        const auto value = timing ? deviceDraftConfig_.json["kmbox"].toObject().value(key.section('.', 1)).toDouble(
                                      Config::defaults().json["kmbox"].toObject().value(key.section('.', 1)).toDouble())
                                  : deviceDraftConfig_.d(key);
        spin->setRange(timing && std::isfinite(value) ? std::min(low, value) : low,
                       timing && std::isfinite(value) ? std::max(high, value) : high);
        spin->setValue(value);
        settings_[key] = spin;
        spin->setObjectName(key);
        spin->setAccessibleName(label);
        f->addRow(label, classic::sliderEditor(spin));
    };
    auto captureAdvanced = new QWidget;
    captureAdvanced->setObjectName("captureAdvancedFields");
    auto caf = new QFormLayout(captureAdvanced);
    caf->addRow(dxgiTargetSettings);
    caf->addRow("采集后端", backendChoice_);
    auto inference = new classic::ComboBox;
    inferenceResolution_ = inference;
    inference->setObjectName("inferenceResolution");
    for (auto size :
         {QSize(1280, 720), QSize(1600, 900), QSize(1920, 1080), QSize(2560, 1440), QSize(3840, 2160)}) {
        inference->addItem(QString("%1 × %2").arg(size.width()).arg(size.height()), size);
        const auto storedCapture = deviceDraftConfig_.json["capture"].toObject();
        if (size == QSize(storedCapture["output_width"].toInt(), storedCapture["output_height"].toInt()))
            inference->setCurrentIndex(inference->count() - 1);
    }
    caf->addRow("任务识别分辨率", inference);
    addDecimal(caf, "图像过期时间（秒）", "capture.stale_after", .01, 5);
    manualCapture_ = new QCheckBox("手动输入采集参数");
    manualCapture_->setObjectName("manualCapture");
    caf->addRow(manualCapture_);
    auto manual = new QWidget;
    auto manualForm = new QFormLayout(manual);
    manualForm->setContentsMargins(0, 0, 0, 0);
    addField(manualForm, "设备名称", "capture.device_name");
    addField(manualForm, "设备编号", "capture.device_index", true, 0, 255);
    addField(manualForm, "宽度", "capture.width", true, 1, 16384);
    addField(manualForm, "高度", "capture.height", true, 1, 16384);
    addDecimal(manualForm, "请求帧率", "capture.fps", 1, 1000);
    for (const auto &key : {"capture.device_name", "capture.device_index", "capture.width", "capture.height",
                            "capture.fps"})
        settings_[key]->setProperty("manualCaptureField", true);
    auto manualHint = new QLabel("手动模式使用视频采集区选中的格式；以驱动协商结果为准。");
    manualHint->setWordWrap(true);
    manualHint->setObjectName("caption");
    manualForm->addRow(manualHint);
    caf->addRow(manual);
    manual->hide();
    connect(manualCapture_, &QCheckBox::toggled, this, [this, manual](bool enabled) {
        manual->setVisible(enabled);
        for (auto choice : {deviceChoice_, resolution_, fps_})
            choice->setEnabled(!enabled);
    });
    auto cropToggle = new QCheckBox("裁剪采集画面");
    cropCapture_ = cropToggle;
    cropToggle->setObjectName("captureCrop");
    const auto savedCrop = deviceDraftConfig_.json["capture"].toObject()["crop"];
    cropToggle->setChecked(savedCrop.isArray());
    caf->addRow(cropToggle);
    auto cropFields = new QWidget;
    auto cf = new QFormLayout(cropFields);
    std::array<QSpinBox *, 4> cropSpins;
    auto crop = savedCrop.toArray();
    if (deviceUiState_["crop_values"].toArray().size() == 4)
        crop = deviceUiState_["crop_values"].toArray();
    for (int i = 0; i < 4; ++i) {
        cropSpins[i] = new QSpinBox;
        cropSpins_[i] = cropSpins[i];
        cropSpins[i]->setObjectName(QString("captureCrop-%1").arg(i));
        cropSpins[i]->setRange(i < 2 ? 0 : 1, 8192);
        cropSpins[i]->setValue(crop.size() == 4 ? crop[i].toInt()
                               : i == 2         ? deviceDraftConfig_.n("capture.width")
                               : i == 3         ? deviceDraftConfig_.n("capture.height")
                                                : 0);
        cf->addRow(QStringList{"左侧起点", "顶部起点", "裁剪宽度", "裁剪高度"}[i], cropSpins[i]);
    }
    cropFields->setVisible(cropToggle->isChecked());
    caf->addRow(cropFields);
    connect(cropToggle, &QCheckBox::toggled, cropFields, &QWidget::setVisible);
    auto expandCapture = new QPushButton("高级设置");
    expandCapture->setObjectName("captureAdvancedToggle");
    classic::setDisclosureButton(expandCapture);
    captureLayout->addWidget(expandCapture);
    captureLayout->addWidget(captureAdvanced);
    captureAdvanced->hide();
    connect(expandCapture, &QPushButton::toggled, captureAdvanced, &QWidget::setVisible);
    auto net = new QWidget;
    auto networkForm = new QFormLayout(net);
    networkForm->setContentsMargins(0, 0, 0, 0);
    networkForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addField(networkForm, "IP 地址", "kmbox.host");
    addField(networkForm, "端口", "kmbox.port", true, 0, 65535);
    addField(networkForm, "UUID · 8 位十六进制", "kmbox.uuid");
    qobject_cast<QLineEdit *>(settings_["kmbox.host"])->setPlaceholderText("例如 192.168.2.188");
    qobject_cast<QLineEdit *>(settings_["kmbox.uuid"])->setPlaceholderText("盒子屏幕上的 UUID");
    qobject_cast<QSpinBox *>(settings_["kmbox.port"])->setSpecialValueText("未填写");
    boxForms_->addWidget(net);
    auto localInput = new QWidget;
    auto localInputForm = new QFormLayout(localInput);
    localInputForm->setContentsMargins(0,8,0,0);
    auto inputHint = new QLabel("默认跟随当前前台窗口，无需配置。需要指定窗口时展开“高级设置”；运行时保持游戏或远程窗口在前台。远程软件是否转发输入取决于其自身设置。");
    inputHint->setObjectName("sendInputForegroundHint");
    inputHint->setWordWrap(true); inputHint->setObjectName("caption");
    localInputForm->addRow(inputHint);
    auto localInputAdvanced=new QWidget;
    localInputAdvanced->setObjectName("sendInputAdvanced");
    auto localInputAdvancedForm=new QFormLayout(localInputAdvanced);
    localInputAdvancedForm->setContentsMargins(0,0,0,0);
    auto inputTargetRow=new QHBoxLayout;
    localInputTarget_=new classic::ComboBox;
    localInputTarget_->setObjectName("localInputTarget");
    localInputTarget_->setMinimumContentsLength(24);
    localInputTarget_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    const auto savedInput=deviceDraftConfig_.b("kmbox.target_enabled") ? deviceDraftConfig_.get("kmbox.target").toObject() : QJsonObject{};
    localInputTarget_->addItem(savedInput.isEmpty() ? "当前前台窗口（默认）" : savedInput["label"].toString(),savedInput.toVariantMap());
    inputTargetRow->addWidget(localInputTarget_,1);
    auto inputRefresh=button("刷新窗口",[this]{scanDesktopTargets();},this);
    inputRefresh->setObjectName("refreshLocalInput");
    inputTargetRow->addWidget(inputRefresh);
    localInputAdvancedForm->addRow("SendInput 窗口",inputTargetRow);
    auto inputTargetHint=new QLabel("通常保持默认即可。指定窗口后，该窗口需保持前台；失去焦点时暂停输入。切回默认可继续跟随当前操作的窗口。");
    inputTargetHint->setWordWrap(true); inputTargetHint->setObjectName("caption");
    localInputAdvancedForm->addRow(inputTargetHint);
    boxForms_->addWidget(localInput);
    box->addWidget(boxForms_);
    auto testBar = new QHBoxLayout;
    testBar->addStretch();
    testBar->addWidget(moveTest);
    box->addLayout(testBar);
    boxTestStatus_ = new QLabel;
    boxTestStatus_->setObjectName("boxTestStatus");
    boxTestStatus_->setProperty("caption", true);
    boxTestStatus_->setWordWrap(true);
    boxTestStatus_->setFixedHeight(38);
    auto testPolicy = boxTestStatus_->sizePolicy();
    testPolicy.setRetainSizeWhenHidden(true);
    boxTestStatus_->setSizePolicy(testPolicy);
    boxTestStatus_->hide();
    box->addWidget(boxTestStatus_);
    auto moveHint = new QLabel("连接盒子后可测试鼠标向右、向下各移动 40 px。实际移动距离受游戏机鼠标速度、指针加速和移动倍率影响。");
    moveHint->setObjectName("boxMoveHint");
    moveHint->setProperty("caption", true);
    moveHint->setWordWrap(true);
    box->addWidget(moveHint);
    auto expand = new QPushButton("高级设置");
    expand->setObjectName("inputAdvancedToggle");
    classic::setDisclosureButton(expand);
    box->addWidget(expand);
    auto advanced = new QWidget;
    advanced->setObjectName("inputAdvancedFields");
    auto af = new QFormLayout(advanced);
    addField(af, "游戏机桌面宽度", "kmbox.desktop_width", true, 1, 16384);
    addField(af, "游戏机桌面高度", "kmbox.desktop_height", true, 1, 16384);
    addField(af, "回到角落的移动量", "kmbox.home_counts", true, 1, 32767);
    addField(af, "每次最大移动量", "kmbox.move_chunk", true, 1, 32767);
    settings_["kmbox.move_chunk"]->setToolTip("回到角落和移动到目标位置时都按此上限分段发送。");
    addDecimal(af, "回到角落后等待（秒）", "kmbox.home_wait", 0, 1);
    using namespace kmbox_timing;
    addDecimal(af, "移动间隔（秒）", "kmbox.move_interval", moveInterval.low, moveInterval.high);
    addDecimal(af, "定位后等待（秒）", "kmbox.position_settle", positionSettle.low, positionSettle.high);
    settings_["kmbox.position_settle"]->setToolTip("项目默认 0.07 秒，可设 0.05 至 2 秒。定位完成后再点击或滚轮；已经等过的时间不重复等待。");
    addDecimal(af, "界面点击按住（秒）", "kmbox.ui_click_hold", uiClickHold.low, uiClickHold.high);
    settings_["kmbox.ui_click_hold"]->setToolTip("项目默认 0.12 秒；普通界面点击仍受执行端 0.06 秒上限约束，明确指定的角色操作按自身参数执行。");
    addDecimal(af, "应答超时（秒）", "kmbox.timeout", responseTimeout.low, responseTimeout.high);
    settings_["kmbox.timeout"]->setToolTip("项目默认 0.30 秒，可设 0.01 至 10 秒。");
    const auto settle = qobject_cast<QDoubleSpinBox *>(settings_["kmbox.position_settle"]);
    const auto hold = qobject_cast<QDoubleSpinBox *>(settings_["kmbox.ui_click_hold"]);
    const auto checkTiming = [this, settle, hold, fixTiming] {
        const auto mode = captureSource_->currentData().toString();
        const bool relevant = mode == "card" || mode == "DXGI_REMOTE";
        fixTiming->setVisible(relevant && (!positionSettle.contains(settle->value()) || !uiClickHold.contains(hold->value())));
    };
    connect(settle, &QDoubleSpinBox::valueChanged, this, checkTiming);
    connect(hold, &QDoubleSpinBox::valueChanged, this, checkTiming);
    connect(captureSource_, &QComboBox::currentIndexChanged, this, checkTiming);
    connect(fixTiming, &QPushButton::clicked, this, [settle, hold] {
        const bool resetSettle = !positionSettle.contains(settle->value());
        const bool resetHold = !uiClickHold.contains(hold->value());
        const auto defaults=Config::defaults().json["kmbox"].toObject();
        if(resetSettle)settle->setValue(defaults["position_settle"].toDouble());
        if(resetHold)hold->setValue(defaults["ui_click_hold"].toDouble());
        settle->setRange(positionSettle.low,positionSettle.high);
        hold->setRange(uiClickHold.low,uiClickHold.high);
    });
    checkTiming();
    for (auto pair : {std::pair{"横向移动倍率", "kmbox.counts_per_pixel_x"},
                      std::pair{"纵向移动倍率", "kmbox.counts_per_pixel_y"}}) {
        auto n = new QDoubleSpinBox;
        n->setDecimals(4);
        n->setRange(.0001, 100);
        n->setValue(deviceDraftConfig_.d(pair.second));
        settings_[pair.second] = n;
        n->setObjectName(pair.second);
        n->setAccessibleName(pair.first);
        af->addRow(pair.first, classic::sliderEditor(n, true));
    }
    box->addWidget(advanced);
    box->addWidget(localInputAdvanced);
    auto originalInputPanel = new QWidget;
    auto originalInputForm = new QFormLayout(originalInputPanel);
    originalInputForm->setContentsMargins(0, 0, 0, 0);
    originalInput_ = new classic::ComboBox;
    originalInput_->setObjectName("originalInput");
    originalInput_->addItem("PostMessage · 后台窗口输入", "PostMessage");
    originalInput_->addItem("Pynput · 前台键鼠", "Pynput");
    originalInput_->setCurrentIndex(std::max(0, originalInput_->findData(deviceDraftConfig_.s("original_pc.input"))));
    originalInputForm->addRow("输入方式", originalInput_);
    box->addWidget(originalInputPanel);
    localInputAdvanced->hide();
    advanced->setVisible(false);
    const auto updateInputForm = [this,expand,advanced,localInputAdvanced,moveHint,protocolLabel,originalInputPanel] {
        const auto source = captureSource_->currentData().toString();
        const bool cloud = source == "browser";
        const bool local = protocol_->currentData().toString() == "sendinput";
        const bool original = source == "DXGI_LOCAL";
        const bool generic = !cloud && !original;
        protocol_->setVisible(generic);
        protocolLabel->setVisible(generic);
        boxForms_->setVisible(generic);
        expand->setVisible(generic);
        originalInputPanel->setVisible(original);
        boxForms_->setCurrentIndex(local ? 1 : 0);
        advanced->setVisible(generic && !local && expand->isChecked());
        localInputAdvanced->setVisible(generic && local && expand->isChecked());
        moveHint->setText(original ? "PostMessage 将动作发给鸣潮窗口。Pynput 需将游戏置于前台。" :
                          cloud ? "云游戏会自动配置键鼠。" : local ? "连接后可测试本机鼠标向右、向下移动，移动距离受 Windows 指针速度影响。" : "连接盒子后可测试鼠标向右、向下各移动 40 px。实际移动距离受游戏机鼠标速度、指针加速和移动倍率影响。");
    };
    connect(protocol_, &QComboBox::currentIndexChanged, this, updateInputForm);
    connect(captureSource_, &QComboBox::currentIndexChanged, this, updateInputForm);
    connect(expand,&QPushButton::toggled,this,updateInputForm);
    updateInputForm();
    const auto updateCaptureForm = [this,caf,manual,dxgiTargetSettings,remoteFullscreenHint,overlayHint,expandCapture,captureAdvanced] {
        const auto source = captureSource_->currentData().toString();
        const bool cardMode = source == "card";
        const bool cloud = source == "browser";
        const bool original = source == "DXGI_LOCAL";
        captureForms_->setCurrentIndex(cardMode ? 0 : cloud ? 2 : original ? 3 : 1);
        expandCapture->setVisible(!original);
        captureAdvanced->setVisible(!original && expandCapture->isChecked());
        overlayHint->setVisible(!cloud);
        remoteFullscreenHint->setVisible(captureSource_->currentData().toString()=="DXGI_REMOTE");
        caf->setRowVisible(backendChoice_,cardMode);
        caf->setRowVisible(manualCapture_,cardMode);
        caf->setRowVisible(manual,cardMode && manualCapture_->isChecked());
        caf->setRowVisible(dxgiTargetSettings,!cardMode && !cloud && !original);
    };
    connect(captureSource_, &QComboBox::currentIndexChanged, this, updateCaptureForm);
    connect(manualCapture_, &QCheckBox::toggled, this, updateCaptureForm);
    updateCaptureForm();
    auto inputCard = card("02  键鼠控制", box);
    inputCard->setObjectName("deviceInputCard");
    inputCard->setProperty("classicCard", true);
    deviceColumns->addWidget(inputCard);
    layout->addLayout(deviceColumns);
    layout->addWidget(buildClassicPreview());
    layout->addStretch();
    const auto manualValues = deviceUiState_["manual_values"].toObject();
    for (auto it = settings_.begin(); it != settings_.end(); ++it) {
        auto control = it.value();
        if (control->property("manualCaptureField").toBool() && manualValues.contains(it.key())) {
            const auto value = manualValues[it.key()];
            if (auto field = qobject_cast<QLineEdit *>(control)) field->setText(value.toString());
            else if (auto field = qobject_cast<QSpinBox *>(control)) field->setValue(value.toInt());
            else if (auto field = qobject_cast<QDoubleSpinBox *>(control)) field->setValue(value.toDouble());
        }
        if (auto field = qobject_cast<QLineEdit *>(control))
            connect(field, &QLineEdit::textChanged, this, &Window::queueDeviceSave);
        else if (auto field = qobject_cast<QSpinBox *>(control))
            connect(field, &QSpinBox::valueChanged, this, &Window::queueDeviceSave);
        else if (auto field = qobject_cast<QDoubleSpinBox *>(control))
            connect(field, &QDoubleSpinBox::valueChanged, this, &Window::queueDeviceSave);
        else if (auto field = qobject_cast<QCheckBox *>(control))
            connect(field, &QCheckBox::toggled, this, &Window::queueDeviceSave);
    }
    manualCapture_->setChecked(deviceUiState_["manual_capture"].toBool());
    updateCaptureForm();
    connect(captureSource_, &QComboBox::currentIndexChanged, this, [this] {
        const auto source = captureSource_->currentData().toString();
        if (source.startsWith("DXGI")) scanDesktopTargets();
    });
    for (auto choice : {backendChoice_, deviceChoice_, resolution_, format_, fps_, protocol_, inferenceResolution_, captureSource_, cloudBrowser_, localCaptureTarget_, dxgiMonitor_, localInputTarget_, originalCapture_, originalInput_, originalResolution_})
        connect(choice, &QComboBox::currentIndexChanged, this, &Window::queueDeviceSave);
    // Changing only the OCR count must also persist the inactive modes' values.
    for (auto choice : {ocrThreadsCard_, ocrThreadsDxgiRemote_, ocrThreadsBrowser_, ocrThreadsOriginal_})
        connect(choice, &QComboBox::currentIndexChanged, this, &Window::queueDeviceSave);
    connect(dxgiCaptureFps_, &QComboBox::currentTextChanged, this, &Window::queueDeviceSave);
    connect(manualCapture_, &QCheckBox::toggled, this, &Window::queueDeviceSave);
    connect(cropToggle, &QCheckBox::toggled, this, &Window::queueDeviceSave);
    for (auto spin : cropSpins)
        connect(spin, &QSpinBox::valueChanged, this, &Window::queueDeviceSave);
    connect(dxgiMonitor_,&QComboBox::currentIndexChanged,this,[this] {
        const auto rate=dxgiMonitor_->currentData(Qt::UserRole+1).toDouble();
        dxgiRefresh_->setText(rate>0 ? QString("显示器刷新率 · %1 Hz").arg(rate,0,'f',2) : "连接时读取显示器刷新率");
    });
    if(!qApp->property("offlineReview").toBool()) scanDesktopTargets();
    deviceAutoSaveReady_ = true;
    return page;
}
QWidget *Window::tasksPage(bool trigger) {
    auto page = new QWidget;
    auto row = new QVBoxLayout(page);
    row->setContentsMargins(16, 16, 16, 16);
    row->setSpacing(12);
    auto title = new QLabel(trigger ? "实时触发" : "任务");
    title->setObjectName("pageTitle");
    auto titleRow = new QHBoxLayout;
    titleRow->addWidget(title);
    if (!trigger) {
        auto count = new QLabel;
        count->setObjectName("taskCount");
        count->setProperty("caption", true);
        titleRow->addWidget(count);
        titleRow->addStretch();
        auto search = new QLineEdit;
        search->setObjectName("taskSearch");
        search->setAccessibleName("搜索任务");
        search->setPlaceholderText("搜索任务名称或说明");
        search->setClearButtonEnabled(true);
        search->setFixedWidth(260);
        auto icon = search->addAction(classic::fluentIcon("Search"), QLineEdit::LeadingPosition);
        icon->setProperty("fluentIcon", "Search");
        titleRow->addWidget(search);
        connect(search, &QLineEdit::textChanged, this, [this] { renderTaskCards(false); });
    }
    row->addLayout(titleRow);
    auto guide = new QLabel(trigger ? "开关和参数修改后自动保存；打开需要的功能，再在双机设置点击开始。"
                                    : "点击开始，设备自动连接；设置可调整参数，日历可安排定时。" );
    guide->setObjectName("caption");
    guide->setWordWrap(true);
    row->addWidget(guide);
    auto columns = new QHBoxLayout;
    columns->setSpacing(14);
    row->addLayout(columns, 1);
    auto taskColumn = new QWidget;
    auto taskColumnLayout = new QVBoxLayout(taskColumn);
    taskColumnLayout->setContentsMargins(0,0,0,0);
    taskColumnLayout->setSpacing(8);
    columns->addWidget(taskColumn, 3);
    auto sideColumn = new QWidget;
    auto sideLayout = new QVBoxLayout(sideColumn);
    sideLayout->setContentsMargins(0,0,0,0); sideLayout->setSpacing(10);
    sideColumn->setMinimumWidth(330); sideColumn->setMaximumWidth(440);
    sideLayout->addWidget(buildTaskInfo(trigger));
#ifdef OKWW_NATIVE_ONLY
    if(!trigger){
    auto shortcuts = new QFrame; shortcuts->setObjectName("classicCard");
    auto shortcutLayout = new QVBoxLayout(shortcuts);
    auto shortcutTitle = new QLabel("快捷操作"); shortcutTitle->setObjectName("detailTitle");
    shortcutLayout->addWidget(shortcutTitle);
    auto queueShortcut = new QPushButton("打开任务队列");
    auto endgameShortcut = new QPushButton("打开高难副本配置");
    shortcutLayout->addWidget(queueShortcut); shortcutLayout->addWidget(endgameShortcut);
    connect(queueShortcut, &QPushButton::clicked, this, [this] { navigate("queue"); });
    connect(endgameShortcut, &QPushButton::clicked, this, [this] { navigate("endgame"); });
    sideLayout->addWidget(shortcuts);
    }
#endif
    sideLayout->addStretch();
    columns->addWidget(sideColumn, 2);
    if (!trigger) {
        auto empty = new QLabel("没有找到匹配的任务，换个关键词试试。");
        empty->setObjectName("tasksEmpty");
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        empty->hide();
        taskColumnLayout->addWidget(empty);
    }
    auto list = new QListWidget(page);
    list->hide();
    auto form = new QWidget;
    auto cards = new QVBoxLayout(form);
    cards->setContentsMargins(0, 0, 0, 0);
    cards->setSpacing(10);
    cards->addStretch();
    taskColumnLayout->addWidget(form);
    taskColumnLayout->addStretch();
    if (trigger) {
        triggerList_ = list;
        triggerForm_ = form;
    } else {
        taskList_ = list;
        taskForm_ = form;
    }
    return scrollArea(page);
}
QWidget *Window::globalPage() { return buildClassicSettings(); }
QWidget *Window::charactersPage() { return buildClassicCharacters(); }
void Window::runAsync(std::function<QJsonObject()> work, std::function<void(QJsonObject)> done) {
    if (busy_) {
        log("正在处理设备操作，请稍候。");
        return;
    }
    busy_ = true;
    updateStartControl();
    auto watcher = new QFutureWatcher<QJsonObject>(this);
    connect(watcher, &QFutureWatcher<QJsonObject>::finished, this, [this, watcher, done] {
        busy_ = false;
        auto result = watcher->result();
        watcher->deleteLater();
        if (stopRequested_ && !stoppingDevices_) {
            if (result.contains("_error"))
                log(result["_error"].toString());
            stopDevices();
            return;
        }
        if (result.contains("_error")) {
            stoppingDevices_ = false;
            if (pendingStart_)
                failStartup(result["_error"].toString());
            else
                showExecutionError(result["_error"].toString(), {{"phase", "device_operation"}});
            if (restartEngine_ && engine_.state() == QProcess::NotRunning && !closing_)
                startEngine();
            updateStatus();
            return;
        }
        if (done)
            done(result);
        updateStatus();
        updateStartControl();
        QTimer::singleShot(0, this, &Window::continueStart);
    });
    watcher->setFuture(QtConcurrent::run([work] {
        try {
            return work();
        } catch (const std::exception &e) {
            return QJsonObject{{"_error", errorText(e)}};
        }
    }));
}
void Window::scanDesktopTargets() {
    // Offline review must never enumerate the owner's actual desktop windows.
    const auto targets=qApp->property("offlineReview").toBool()?QJsonArray{}:desktopTargets();
    const auto update = [&](QComboBox *choice, bool windowsOnly) {
        const QSignalBlocker blocker(choice);
        const auto previous = QJsonObject::fromVariantMap(choice->currentData().toMap());
        choice->clear();
        choice->addItem(windowsOnly ? "当前前台窗口（默认）" : "主显示器（默认）", QVariantMap{});
        int selected = 0, bestRank = 0;
        for (auto value : targets) {
            const auto target = value.toObject();
            if (windowsOnly && target["kind"].toString() != "window") continue;
            choice->addItem(target["label"].toString(),target.toVariantMap());
            const bool sameMonitor = target["kind"].toString() == "monitor" && target["id"] == previous["id"];
            const bool sameWindow = target["kind"].toString() == "window" && target["exe"] == previous["exe"] &&
                target["title"] == previous["title"] && target["class"] == previous["class"];
            const int rank = sameMonitor ? 3 : sameWindow ?
                (target["hwnd"] == previous["hwnd"] && target["pid"] == previous["pid"] ? 3 : 1) : 0;
            if (rank > bestRank) {selected = choice->count()-1; bestRank = rank;}
        }
        if (!previous.isEmpty() && !selected) {
            choice->addItem("未找到 · " + previous["label"].toString(),previous.toVariantMap());
            selected = choice->count()-1;
        }
        choice->setCurrentIndex(selected);
    };
    update(localCaptureTarget_,true);
    localCaptureTarget_->setItemText(0,"按显示器采集（默认）");
    update(localInputTarget_,true);
    const QSignalBlocker blocker(dxgiMonitor_);
    const auto selected=dxgiMonitor_->count()>1 ? dxgiMonitor_->currentData().toString() : deviceDraftConfig_.s("capture.dxgi_monitor");
    dxgiMonitor_->clear(); dxgiMonitor_->addItem("主显示器 · 自动选择",QString{});
    int selectedIndex=0;
    for (auto value:targets) {
        const auto display=value.toObject();
        if (display["kind"].toString()!="monitor") continue;
        const double rate=display["refresh_hz"].toDouble();
        dxgiMonitor_->addItem(display["label"].toString(),display["id"].toString());
        dxgiMonitor_->setItemData(dxgiMonitor_->count()-1,rate,Qt::UserRole+1);
        if (display["primary"].toBool()) dxgiMonitor_->setItemData(0,rate,Qt::UserRole+1);
        if (display["id"].toString()==selected) selectedIndex=dxgiMonitor_->count()-1;
    }
    dxgiMonitor_->setCurrentIndex(selectedIndex);
    const double rate=dxgiMonitor_->currentData(Qt::UserRole+1).toDouble();
    dxgiRefresh_->setText(rate>0 ? QString("显示器刷新率 · %1 Hz").arg(rate,0,'f',2) : "连接时读取显示器刷新率");
    queueDeviceSave();
}
void Window::scanDevices() {
    if (review::blockedAction("device/scan")) return;
    if (busy_)
        return;
    if (backend_.snapshot()["running"].toBool()) {
        log("请先停止设备连接，再检测采集设备与参数。");
        return;
    }
    auto config = deviceDraftConfig_;
    config.set("capture.backend", backendChoice_->currentData().toString());
    const auto previous = QJsonObject::fromVariantMap(deviceChoice_->currentData().toMap());
    if (deviceChoice_->property("captureBackend").toString() != config.s("capture.backend")) {
        const QSignalBlocker blocker(deviceChoice_);
        deviceChoice_->clear();
        selectCaptureDevice();
    }
    deviceChoice_->setProperty("captureBackend", config.s("capture.backend"));
    captureScanStatus_->setText("正在后台检测设备并读取所有设备的支持参数…");
    runAsync(
        [config, scanner = captureScanner_] {
            try {
                return QJsonObject{{"devices", scanner(config)}};
            } catch (const std::exception &error) {
                return QJsonObject{{"scan_error", errorText(error)}};
            }
        },
        [this, previous](auto result) {
            if (result.contains("scan_error")) {
                captureScanStatus_->setText("检测失败：" + result["scan_error"].toString());
                log(captureScanStatus_->text());
                return;
            }
            QSignalBlocker blocker(deviceChoice_);
            deviceChoice_->clear();
            int selected = -1, total = 0, failed = 0;
            for (auto value : result["devices"].toArray()) {
                const auto device = value.toObject();
                deviceChoice_->addItem(device["name"].toString(), device.toVariantMap());
                total += device["modes"].toArray().size();
                if ((!previous["path"].toString().isEmpty() && previous["path"] == device["path"]) ||
                    (previous["path"].toString().isEmpty() && previous["name"] == device["name"] &&
                     previous["index"] == device["index"]))
                    selected = deviceChoice_->count() - 1;
                if (!device["error"].toString().isEmpty()) {
                    ++failed;
                    log(device["name"].toString() + " 参数读取失败：" + device["error"].toString());
                }
            }
            deviceChoice_->setCurrentIndex(selected < 0 && deviceChoice_->count() ? 0 : selected);
            selectCaptureDevice();
            queueDeviceSave();
            log(QString("已检测 %1 个视频设备，读取 %2 组驱动参数。%3")
                    .arg(deviceChoice_->count()).arg(total)
                    .arg(failed ? QString("其中 %1 个设备读取失败，其余设备可正常选择。").arg(failed) : QString{}));
        });
}
void Window::selectCaptureDevice() {
    const auto device = QJsonObject::fromVariantMap(deviceChoice_->currentData().toMap());
    modes_ = {};
    const auto format = format_->currentData().toString();
    for (const auto &mode : device["modes"].toArray())
        if (mode.toObject()["fourcc"].toString() == format) modes_.append(mode);
    // A saved, not-yet-scanned selection keeps its current manual parameters.
    if (!device.isEmpty() && !device.contains("modes"))
        return;
    QSignalBlocker block(resolution_);
    const auto saved = resolution_->currentData();
    resolution_->clear();
    if (modes_.isEmpty()) {
        const QSignalBlocker fpsBlock(fps_);
        fps_->clear();
        captureScanStatus_->setText(device.isEmpty() ? "未检测到视频设备，请检查连接和驱动后重试。"
            : device["error"].toString().isEmpty() ? QString("此设备未报告 %1 参数，可切换格式或手动填写参数。").arg(format_->currentText())
                                                  : "此设备参数读取失败：" + device["error"].toString());
        return;
    }
    QSet<QString> seen;
    for (const auto &value : modes_) {
        const auto mode = value.toObject();
        const auto label = QString("%1 × %2").arg(mode["width"].toInt()).arg(mode["height"].toInt());
        if (!seen.contains(label)) {
            seen.insert(label);
            resolution_->addItem(label, QVariantList{mode["width"].toInt(), mode["height"].toInt()});
        }
    }
    resolution_->setCurrentIndex(std::max(0, resolution_->findData(saved)));
    filterModes();
    captureScanStatus_->setText(QString("已检测 %1 个设备 · 当前设备 %2 组 %3 参数 · 切换格式无需再次检测")
                                   .arg(deviceChoice_->count()).arg(modes_.size()).arg(format_->currentText()));
}
void Window::filterModes() {
    if (modes_.isEmpty())
        return;
    const QSignalBlocker pb(fps_);
    auto size = resolution_->currentData().toList();
    if (size.size() != 2)
        return;
    auto oldFps = fps_->currentData();
    fps_->clear();
    for (auto v : modes_) {
        auto m = v.toObject();
        if (m["width"].toInt() == size[0].toInt() && m["height"].toInt() == size[1].toInt() &&
            fps_->findData(m["fps"].toDouble()) < 0)
            fps_->addItem(QString::number(m["fps"].toDouble(), 'g', 8), m["fps"].toDouble());
    }
    fps_->setCurrentIndex(std::max(0, fps_->findData(oldFps)));
}
Config Window::deviceConfiguration(bool requireSelection) const {
    auto current = deviceDraftConfig_;
    const auto source = captureSource_->currentData().toString();
    const bool cloud = source == "browser";
    const bool local = source.startsWith("DXGI");
    current.set("original_pc.capture", originalCapture_->currentData().toString());
    current.set("original_pc.input", originalInput_->currentData().toString());
    const auto originalSize = originalResolution_->currentData().toSize();
    current.set("original_pc.recognition_width", originalSize.width());
    current.set("original_pc.recognition_height", originalSize.height());
    current.set("capture.recognition_mode", source == "DXGI_REMOTE" ? "remote" : "local");
    current.set("kmbox.dry_run", false);
    const int maxOcrThreads = std::clamp(std::max(1, QThread::idealThreadCount()), 1, 16);
    auto saveOcrThreads = [&](const char *key, QComboBox *box, int fallback) {
        const int val = box->currentData().toInt();
        const int cappedFallback = std::min(fallback, maxOcrThreads);
        if (val != cappedFallback || current.get(key).isDouble()) {
            current.set(key, val);
        }
    };
    saveOcrThreads("capture.ocr_threads_card", ocrThreadsCard_, 4);
    saveOcrThreads("capture.ocr_threads_dxgi_remote", ocrThreadsDxgiRemote_, 4);
    saveOcrThreads("capture.ocr_threads_browser", ocrThreadsBrowser_, 2);
    saveOcrThreads("capture.ocr_threads_original", ocrThreadsOriginal_, 2);
    current.set("capture.source", cloud ? "browser" : local ? "desktop" : "card");
    if (cloud || !current.s("capture.cloud_browser").isEmpty())
        current.set("capture.cloud_browser", cloudBrowser_->currentData().toString());
    if (local) current.set("capture.local_backend","DXGI");
    current.set("capture.local_target",QJsonObject::fromVariantMap(localCaptureTarget_->currentData().toMap()));
    current.set("capture.dxgi_follow_refresh",dxgiCaptureFps_->currentText()==dxgiCaptureFps_->itemText(0));
    // The save timer may fire after a source switch. Keep a valid custom DXGI
    // rate even when the editor has since moved to a different source.
    if (!current.b("capture.dxgi_follow_refresh") &&
        (source == "DXGI_REMOTE" || dxgiCaptureFps_->lineEdit()->hasAcceptableInput()))
        current.set("capture.local_fps",dxgiCaptureFps_->currentText().toInt());
    current.set("capture.dxgi_monitor",dxgiMonitor_->currentData().toString());
    const auto inputTarget=QJsonObject::fromVariantMap(localInputTarget_->currentData().toMap());
    current.set("kmbox.target",inputTarget);
    current.set("kmbox.target_enabled",!inputTarget.isEmpty());
    auto d = QJsonObject::fromVariantMap(deviceChoice_->currentData().toMap());
    current.set("capture.backend", backendChoice_->currentData().toString());
    current.set("capture.device_name", d["name"].toString());
    current.set("capture.device_path", d["path"].toString());
    current.set("capture.device_index", d["index"].toInt());
    auto size = resolution_->currentData().toList();
    const bool complete = size.size() == 2 && fps_->currentData().isValid() && format_->currentIndex() >= 0;
    if (!cloud && !local && !manualCapture_->isChecked() && !complete && requireSelection)
        fail("请选择采集设备及所选格式的分辨率和帧率，或使用手动参数");
    if (!manualCapture_->isChecked() && complete) {
        current.set("capture.width", size[0].toInt());
        current.set("capture.height", size[1].toInt());
        current.set("capture.fps", fps_->currentData().toDouble());
    }
    current.set("kmbox.protocol", protocol_->currentData().toString());
    if (manualCapture_->isChecked())
        current.set("capture.device_path", "");
    for (auto it = settings_.begin(); it != settings_.end(); ++it) {
        if (it.value()->property("manualCaptureField").toBool() && !manualCapture_->isChecked())
            continue;
        if (auto w = qobject_cast<QLineEdit *>(it.value()))
            current.set(it.key(), w->text().trimmed());
        else if (auto w = qobject_cast<QSpinBox *>(it.value()))
            current.set(it.key(), w->value());
        else if (auto w = qobject_cast<QDoubleSpinBox *>(it.value()))
            current.set(it.key(), w->value());
        else if (auto w = qobject_cast<QCheckBox *>(it.value()))
            current.set(it.key(), w->isChecked());
    }
    current.set("capture.fourcc", format_->currentData().toString());
    const auto inference = inferenceResolution_->currentData().toSize();
    current.set("capture.output_width", inference.width());
    current.set("capture.output_height", inference.height());
    QJsonArray crop;
    for (auto spin : cropSpins_) crop.append(spin->value());
    current.set("capture.crop", cropCapture_->isChecked() ? QJsonValue(crop) : QJsonValue());
    return current;
}
void Window::queueDeviceSave() {
    if (!deviceAutoSaveReady_) return;
    deviceSettingsDirty_ = true;
    deviceSaveStatus_->setText("正在自动保存…");
    deviceSaveTimer_.start();
}
void Window::saveDeviceSettings() {
    if (!deviceAutoSaveReady_ || !deviceSettingsDirty_) return;
    if (busy_) { deviceSaveTimer_.start(); return; }
    deviceSaveTimer_.stop();
    try {
        const auto current = deviceConfiguration(false);
        QJsonObject manual;
        for (auto it = settings_.begin(); it != settings_.end(); ++it) {
            if (!it.value()->property("manualCaptureField").toBool()) continue;
            if (auto field = qobject_cast<QLineEdit *>(it.value())) manual[it.key()] = field->text();
            else if (auto field = qobject_cast<QSpinBox *>(it.value())) manual[it.key()] = field->value();
            else if (auto field = qobject_cast<QDoubleSpinBox *>(it.value())) manual[it.key()] = field->value();
        }
        QJsonArray crop;
        for (auto spin : cropSpins_) crop.append(spin->value());
        QJsonObject saved{{"config", current.json}, {"manual_capture", manualCapture_->isChecked()},
                          {"manual_values", manual}, {"crop_values", crop}};
        // Save even incomplete input as a draft. The running backend and Python
        // workers keep the last validated configuration until the next apply.
        writeJson(data_ + "/native-device-settings.json", saved);
        deviceDraftConfig_ = current;
        deviceUiState_ = saved;
        deviceSettingsDirty_ = false;
        deviceSaveStatus_->setText("参数已自动保存 · 连接时应用");
        deviceSaveStatus_->setToolTip("参数已保留，点击“开始”或“仅应用设备配置”时校验并连接设备。");
        try {
            const auto candidate = deviceConfiguration(true);
            candidate.validateCapture();
            candidate.validateBox();
        } catch (const std::exception &error) {
            deviceSaveStatus_->setText("草稿已自动保存 · 连接参数待完善");
            deviceSaveStatus_->setToolTip(errorText(error));
        }
    } catch (const std::exception &error) {
        deviceSaveStatus_->setText("自动保存失败，请检查配置目录");
        deviceSaveStatus_->setToolTip(errorText(error));
        log("设备参数自动保存失败：" + errorText(error));
    }
}
void Window::collectSettings() {
    if (pendingStart_)
        fail("正在准备任务，请先取消启动，再修改并应用设备配置。");
    saveDeviceSettings();
    const auto current = deviceConfiguration(true);
    current.save(data_ + "/dualpc.json");
    config_ = current;
    deviceDraftConfig_ = current;
}
void Window::connectDevices() {
    if(review::blockedAction("connect"))return;
    if (busy_ || pendingStart_ || stoppingDevices_ || stopRequested_ || closing_)
        return;
    pendingStart_.reset();
    startupTimer_.stop();
    try {
        collectSettings();
    } catch (const std::exception &e) {
        log(errorText(e));
        updateStartControl();
        return;
    }
    pauseExecution();
    prepareConnection(config_);
}
void Window::openCloudBrowser() {
    if (review::blockedAction("device/browser")) return;
    if(busy_ || pendingStart_ || stoppingDevices_ || automation_) return;
    saveDeviceSettings();
    const auto preference=cloudBrowser_->currentData().toString();
    log("正在打开云游戏浏览器，已有专用窗口会复用…");
    runAsync([preference] {
        CloudBrowser browser;
        browser.prepare(preference,true);
        return QJsonObject{};
    },[this,preference](const QJsonObject &) {
        openedCloudBrowserPreference_=preference;
        log("请在专用浏览器完成登录，再点击“开始”；当前尚未连接采集，也未启动自动任务。");
    });
}
void Window::showCloudGameHint(const QString &text) {
    log(text);
    if(auto existing=findChild<QMessageBox *>("cloudBrowserRequired")) {
        existing->setText(text);existing->show();return;
    }
    auto dialog=new QMessageBox(QMessageBox::Information,"云游戏启动提示",text,QMessageBox::Ok,this);
    dialog->setObjectName("cloudBrowserRequired");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->button(QMessageBox::Ok)->setText("知道了");
    dialog->open();
}
void Window::prepareConnection(const Config &config) {
#ifndef OKWW_NATIVE_ONLY
    restartEngine_ = true;
    engineReady_ = false;
    if (engine_.state() != QProcess::NotRunning)
        engine_.write("{\"op\":\"shutdown\"}\n");
#endif
    log(config.browserCloud() ? "正在连接已打开的云游戏浏览器…" : "正在后台连接视频采集与键鼠控制…");
    runAsync(
        [this, config] {
            QElapsedTimer elapsed;
            elapsed.start();
            deviceConnector_(backend_, config);
            auto state = backend_.snapshot();
            state["connection_ms"] = elapsed.elapsed();
            return state;
        },
        [this](auto state) {
            log(QString("设备连接完成，用时 %1 ms。").arg(state["connection_ms"].toInteger()));
            if (closing_) return;
            log(pendingStart_ ? "设备已连接，正在准备任务…" : "预览设备已连接，可测试设备；自动任务保持暂停。");
#ifdef OKWW_NATIVE_ONLY
            if (!nativeEngine_)
#else
            if (engine_.state() == QProcess::NotRunning)
#endif
                startEngine();
        });
}
device_ui::ThreadState Window::deviceThreadState() const {
    bool queueOwned = false;
#ifdef OKWW_NATIVE_ONLY
    queueOwned = taskQueue_.running() || !taskQueue_.activeId().isEmpty() || taskQueue_.waitingForIdle();
#endif
    return {closing_, stopRequested_ || stoppingDevices_, bool(pendingStart_),
            pendingStart_ && pendingStart_->realtimeTicket != 0,
            busy_, teamOperation_, taskRecoveryTimer_.isActive(), automation_, devicesRunning_, queueOwned};
}
bool Window::consumeRealtimeStart(quint64 ticket) {
    // A cancelled command must not be allowed to complete a later launch.
    if (!ticket || !pendingStart_ || pendingStart_->realtimeTicket != ticket) return false;
    pendingStart_.reset();
    startupTimer_.stop();
    return !closing_ && !stopRequested_ && !stoppingDevices_;
}
QPushButton *Window::deviceThreadButton(QWidget *parent) {
    auto action = new QPushButton("启动线程", parent);
    action->setObjectName("deviceThreadStart");
    action->setAccessibleName("启动已启用的实时任务线程");
    device_ui::reserve(action, 128);
    classic::setFluentIcon(action, "Play");
    connect(action, &QPushButton::clicked, this, [this] {
        // Window::startTask({}) owns validation, connection reuse/creation, and
        // the one engine. This entry is never a toggle or a queue/task start.
        if (deviceThreadState().canLaunch()) startTask();
    });
    device_ui::reflect(action, deviceThreadState());
    return action;
}
void Window::toggleDevices() {
    if (pendingStart_ || devicesRunning_ || automation_)
        stopDevices();
    else if (!busy_ && !stoppingDevices_ && !stopRequested_)
        startTask();
}
void Window::stopDevices() {
    ++engineLaunchSerial_;engineLaunchTask_.clear();confirmedTask_.clear();
#ifdef OKWW_NATIVE_ONLY
    if (!taskQueue_.activeId().isEmpty()) {
        taskQueue_.interrupted(taskQueue_.activeId(), "设备已停止；重新排队会从任务入口开始");
        queueSkipPending_.clear(); if (refreshQueue_) refreshQueue_();
    } else if (taskQueue_.running()) taskQueue_.stopWhenIdle();
    queueRecoveryTimer_.stop();
#endif
    cancelTaskRecovery();
    pendingStart_.reset();
    startupTimer_.stop();
    automation_ = false;
    if (stoppingDevices_)
        return;
    // The connector holds the backend mutex. Queue its cleanup instead of
    // blocking the UI or letting a cancelled connection remain active.
    if (busy_) {
        stopRequested_ = true;
        log("正在停止，当前设备操作结束后会自动断开连接。");
        updateStartControl();
        return;
    }
    stopRequested_ = false;
    stoppingDevices_ = true;
    pauseExecution();
    runAsync(
        [this] {
            backend_.stop();
            return QJsonObject{};
        },
        [this](auto) {
            stoppingDevices_ = false;
            devicesRunning_ = false;
            executionError_.clear();
            log("已停止自动任务并断开采集卡与盒子连接。");
            if (taskStatus_)
                taskStatus_->setText("已停止 · 设备已断开");
        });
}
void Window::updateStartControl() {
    if (!start_)
        return;
    const auto worker = deviceThreadState();
    for (const auto *name : {"deviceThreadStart", "hubThreadStart"})
        if (auto action = findChild<QPushButton *>(name); action && action != start_) device_ui::reflect(action, worker);
    for (const auto *name : {"deviceThreadStatus", "hubThreadStatus"}) {
        if (auto status = findChild<QLabel *>(name)) {
            status->setText(worker.description());
            status->setToolTip(worker.hint());
        }
    }
    if (auto preview = findChild<QPushButton *>("hubPreviewConnection"))
        preview->setEnabled(worker.canLaunch());
    if (auto disconnect = findChild<QPushButton *>("hubDisconnect"))
        disconnect->setEnabled(!worker.stopping && (worker.connected || worker.preparing || worker.active));
    start_->setProperty("startupPending", bool(pendingStart_));
    start_->setProperty("startupStage", pendingStart_ && pendingStart_->waitingForEngine ? "engine" : "devices");
    start_->setProperty("deviceBusy", busy_);
    start_->setProperty("devicesRunning", devicesRunning_);
    const bool stopping = stopRequested_ || stoppingDevices_;
    if (cancelRecovery_) cancelRecovery_->setVisible(taskRecoveryTimer_.isActive() && !stopping);
    if (retryExecution_) {
        retryExecution_->setVisible(!executionError_.isEmpty());
        retryExecution_->setText(retryTaskId_.isEmpty() ? "恢复实时触发" : "重试任务");
        retryExecution_->setEnabled(!stopping && !busy_ && !pendingStart_);
        retryExecution_->setToolTip("设备正常时复用现有连接，重新执行上次任务；无需先终止线程。");
    }
    if (auto test = findChild<QPushButton *>("boxTest"))
        test->setEnabled(!busy_ && !pendingStart_ && !stopping && devicesRunning_ &&
                         test->property("boxConnected").toBool());
    if (auto action = findChild<QPushButton *>("refreshDevices"))
        action->setEnabled(!busy_ && !pendingStart_ && !stopping && !devicesRunning_);
    if(openCloudBrowser_) openCloudBrowser_->setEnabled(!busy_ && !pendingStart_ && !stopping && !automation_);
    start_->setText(stopping ? "正在停止…" : pendingStart_ ? "取消启动"
                             : devicesRunning_ && !executionError_.isEmpty() ? "终止线程"
                             : devicesRunning_ || automation_ ? "停止" : "启动线程");
    classic::setFluentIcon(start_, pendingStart_ ? "Cancel" : devicesRunning_ || automation_ ? "Stop" : "Play", true);
    start_->setEnabled(!stopping && (bool(pendingStart_) || !busy_));
    start_->setToolTip(pendingStart_ ? "正在准备设备；再次点击或按快捷键取消，不会在取消后启动任务。"
                         : devicesRunning_ ? "停止自动任务并断开采集卡和盒子；F9 仅暂停或继续自动任务。"
                                           : "自动连接采集卡和盒子，再启动已启用的实时任务。");
    if (pendingStart_) {
        const auto text = pendingStart_->realtimeTicket ? "已发送实时任务启动请求，正在等待任务引擎确认…" : pendingStart_->waitingForEngine
            ? "设备已连接，正在载入任务引擎与脚本… 可取消"
            : "正在连接视频与键鼠… 可取消";
        connectionTaskStatus_->setText(text);
        if (taskStatus_) taskStatus_->setText(text);
    }
    if (startConnection_)
        startConnection_->setEnabled(!busy_ && !pendingStart_ && !stopping);
    refreshTaskActions();
}
void Window::failStartup(const QString &error) {
    const auto attempted=pendingStart_?pendingStart_->task:engineLaunchTask_;
    ++engineLaunchSerial_;engineLaunchTask_.clear();confirmedTask_.clear();
    const auto stage = pendingStart_ && pendingStart_->waitingForEngine ? "engine" : "devices";
    pendingStart_.reset();
    startupTimer_.stop();
    showExecutionError(error, {{"phase", "startup"}, {"task", attempted}, {"startup_stage", stage}, {"device_operation_busy", busy_},
                              {"engine_ready", engineReady_}, {"engine_error", engineLoadError_}});
    updateStartControl();
    emit startupFailed(error);
}
#ifdef OKWW_NATIVE_ONLY
void Window::finishUnattendedFailure(const QString &error, QJsonObject event) {
    if (unattendedExitCode_ != 0)
        return;
    unattendedExitCode_ = 1;
    closing_ = true;
    log(error);
    const bool engineRecordsResult = event["selected_task"].toString() == unattendedTask_
        && event.contains("selected_task");
    if (!engineRecordsResult) {
        try {
            event["event"] = "error";
            event["error"] = error;
            event["task"] = unattendedTask_;
            event["elapsed_seconds"] = unattendedClock_.elapsed() / 1000.;
            if (!busy_)
                event["devices"] = backend_.snapshot();
            if (event["diagnostic_report"].toString().isEmpty())
                event = runtime::saveDiagnostic(data_, event);
            writeJson(data_ + "/native-last-run.json",
                      {{"task", unattendedTask_}, {"success", false}, {"error", error},
                       {"finished", QDateTime::currentDateTime().toString(Qt::ISODate)},
                       {"diagnostic_report", event["diagnostic_report"]},
                       {"seconds", event["elapsed_seconds"]}});
        } catch (const std::exception &exception) {
            log("运行结果保存失败：" + errorText(exception));
        }
    }
    // The shutdown path joins the engine worker before dropping its capture.
    // An engine error can be delivered just before the worker writes its last result.
    QTimer::singleShot(0, this, &Window::requestExit);
}
#endif
void Window::cancelTaskRecovery() {
    taskRecoveryTimer_.stop();
    recoveryRequest_.reset();
    taskRecoveryAttempts_ = 0;
    automaticStart_ = false;
}
bool Window::scheduleTaskRecovery(const QJsonObject &event) {
#ifdef OKWW_NATIVE_ONLY
    if (taskQueue_.running() || !taskQueue_.activeId().isEmpty() || taskQueue_.waitingForIdle() ||
        runtime::raid::needsManualRaidAction(event["traceback"].toString()))
        return false;
#endif
    if (closing_ || !recoveryRequest_ || event["stamina_confirmation_pending"].toBool())
        return false;
    const auto phase = event["phase"].toString();
    if (phase == "task" ? event["selected_task"] != recoveryRequest_->task : phase != "startup" || !automaticStart_)
        return false;

    bool enabled = true;
    int limit = 5, delay = 10;
    for (const auto &value : catalog_["globals"].toArray()) {
        const auto group = value.toObject();
        if (group["id"] != "Task Recovery") continue;
        for (const auto &item : group["fields"].toArray()) {
            const auto field = item.toObject();
            if (field["key"] == "Restart Failed Tasks") enabled = field["value"].toBool(true);
            if (field["key"] == "Failure Restart Limit") limit = std::clamp(field["value"].toInt(5), 0, 100);
            if (field["key"] == "Failure Restart Delay") delay = std::clamp(field["value"].toInt(10), 1, 3600);
        }
        break;
    }
    if (!enabled || (limit && taskRecoveryAttempts_ >= limit) ||
        (recoveryRequest_->limitSeconds > 0 && recoveryRunClock_.elapsed() / 1000. + delay >= recoveryRequest_->limitSeconds))
        return false;
    if (!taskRecoveryTimer_.isActive()) {
        taskRecoveryTimer_.start(delay * 1000);
        log(QString("任务异常，%1 秒后自动重试第 %2 次。可点击停止取消。").arg(delay).arg(taskRecoveryAttempts_ + 1));
    }
    return true;
}
void Window::resumeFailedTask() {
    if (!recoveryRequest_ || closing_ || stoppingDevices_ || stopRequested_ || automation_)
        return;
    if (busy_ || teamOperation_ || pendingStart_) {
        taskRecoveryTimer_.start(250);
        return;
    }
    const auto request = *recoveryRequest_;
    const double remaining = request.limitSeconds > 0 ? request.limitSeconds - recoveryRunClock_.elapsed() / 1000. : 0;
    if (request.limitSeconds > 0 && remaining <= 0) {
        cancelTaskRecovery();
        showExecutionError("任务达到设定的最长执行时间。", {{"phase", "task"}, {"selected_task", request.task}});
        return;
    }
    ++taskRecoveryAttempts_;
    startTask(request.task, request.exitAfter, remaining, true);
}
void Window::showExecutionError(const QString &error, QJsonObject event) {
#ifdef OKWW_NATIVE_ONLY
    const bool queueOwned = !taskQueue_.activeId().isEmpty() || taskQueue_.waitingForIdle();
    const bool queuePolicyHandled = queueOwned && !runtime::raid::needsManualRaidAction(event["traceback"].toString()) &&
                                    queueRecoveryFailure(error,event);
    if (!queuePolicyHandled) queueFailure(error);
    if (queueOwned) {
        pendingStart_.reset(); startupTimer_.stop(); cancelTaskRecovery();
        pauseExecution(); executionError_ = error; retryTaskId_.clear();
        log("任务队列执行失败：" + error);
        const auto generation=startupErrorGeneration_;
        const auto reportQueue = [this, generation, error] {
            if (closing_ || generation != startupErrorGeneration_ || executionError_ != error || !banner_) return;
            banner_->setText(queueRecoveryTimer_.isActive()?"等待重试 · "+error:"任务队列执行失败："+error);
            banner_->show();
        };
        const int delay=startup_error_timing::remainingMs(startupErrorClock_.isValid()?startupErrorClock_.elapsed():-1);
        if(delay) QTimer::singleShot(delay, Qt::PreciseTimer, this, reportQueue);
        else reportQueue();
        if (refreshQueue_) refreshQueue_();
        return;
    }
#endif
    pendingStart_.reset();
    startupTimer_.stop();
    const bool retryScheduled = scheduleTaskRecovery(event);
#ifdef OKWW_NATIVE_ONLY
    if (unattendedClock_.isValid() && !retryScheduled) {
        finishUnattendedFailure(error, std::move(event));
        return;
    }
#endif
    pauseExecution();
    executionError_ = error;
    retryTaskId_ = event["task"].toString(currentTask_);
    if (retryScheduled && recoveryRequest_) retryTaskId_ = recoveryRequest_->task;
    const QString status = retryScheduled
        ? QString("异常已暂停 · %1 秒后自动重试").arg((taskRecoveryTimer_.remainingTime() + 999) / 1000)
        : "异常已暂停 · 可重试任务";
    if (taskStatus_) taskStatus_->setText(status);
    updateStartControl();
    refreshTaskInfo();
    log(error);
    if (closing_) return;
#ifdef OKWW_NATIVE_ONLY
    if (event["diagnostic_report"].toString().isEmpty()) {
        event["event"] = "error";
        event["error"] = error;
        event["task"] = currentTask_;
        event["combat"] = combatInfo_;
        event["devices"] = backend_.snapshot();
        event = runtime::saveDiagnostic(data_, event);
    }
#endif
    if (!retryScheduled) cancelTaskRecovery();
    const auto generation=startupErrorGeneration_;
    const int delay=startup_error_timing::remainingMs(startupErrorClock_.isValid()?startupErrorClock_.elapsed():-1);
    const auto report=[this, generation, error, event, status] {
        if (closing_ || generation != startupErrorGeneration_ || executionError_ != error) return;
        showExecutionErrorPresentation(error,event,status);
    };
    if(delay) QTimer::singleShot(delay, Qt::PreciseTimer, this, report);
    else report();
}
void Window::showExecutionErrorPresentation(const QString &error, const QJsonObject &event, const QString &statusAtFailure) {
    const bool retryScheduled = recoveryRequest_.has_value() && taskRecoveryTimer_.isActive();
    const auto status = retryScheduled
        ? QString("异常已暂停 · %1 秒后自动重试").arg((taskRecoveryTimer_.remainingTime() + 999) / 1000)
        : statusAtFailure.startsWith("异常已暂停 ·") ? QStringLiteral("异常已暂停 · 可重试任务") : statusAtFailure;
    if(banner_) {
        banner_->setText(status + "\n" + error);
        banner_->show();
    }
    // A scheduled retry must not hide the fault or block the rest of the app.
    if (runtimeErrorDialog_) runtimeErrorDialog_->close();
    const auto details = QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Indented));
    auto dialog = new QDialog(this);
    runtimeErrorDialog_ = dialog;
    dialog->setObjectName("runtimeErrorDialog");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::finished, this, [this, dialog] {
        if (runtimeErrorDialog_ == dialog)
            runtimeErrorDialog_.clear();
    });
    auto layout = classic::dialogLayout(*dialog, "任务异常暂停", {}, {620, 400});
    dialog->setWindowTitle("任务异常暂停");
    dialog->setWindowModality(Qt::NonModal);
    auto addText = [&](const QString &text, const QString &name) {
        auto label = new QLabel(text, dialog);
        label->setObjectName(name);
        label->setTextFormat(Qt::PlainText);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setWordWrap(true);
        layout->addWidget(label);
        return label;
    };
    addText(error.left(500), "runtimeErrorSummary");
    QString nextStep;
    if(error.contains("解锁信物"))
        nextStep="若还停在「解锁信物」，点击底部空白处关闭；等本期海墟地图出现后再重试。";
    else if(error.contains("上期回顾"))
        nextStep="在游戏中确认「上期回顾」底部的「确定」，等本期海墟地图显示后再重试。";
    else if(error.contains("未确认海墟地图"))
        nextStep="在游戏中确认当前是冥歌海墟本期地图；如仍停在「上期回顾」，先点「确定」。";
    else if(retryTaskId_=="WastesTask"&&error.contains("从游戏内队伍界面"))
        nextStep="若游戏停在海墟「上期回顾」，先点底部「确定」；否则关闭菜单，回到能看到角色队伍的大世界画面再重试。";
    else if(error.contains("从游戏内队伍界面"))
        nextStep="关闭游戏菜单，回到能看到角色队伍的大世界画面，再点击重试。";
    else if(error.contains("地图")||error.contains("画面")||error.contains("未确认")||error.contains("未识别"))
        nextStep="检查预览是否显示正确的游戏页面，关闭挡住画面的弹窗后再重试。";
    else nextStep="处理上面的失败原因后可重试；如果仍失败，可查看错误详情和诊断截图。";
    addText(nextStep,"runtimeErrorNextStep");
    auto retryStatus=addText(status,"runtimeErrorRetryStatus");
    const auto archive = event["diagnostic_archive"].toString();
    const auto folder = event["diagnostic_directory"].toString();
    const bool hasArchive = !archive.isEmpty() && QFileInfo(archive).isFile();
    const bool hasFolder = !folder.isEmpty() && QFileInfo(folder + "/report.json").isFile();
    const auto saveError = event["diagnostic_write_error"].toString();
    QString instructions;
    if (hasArchive) {
        instructions = "诊断包已就绪 · " + QFileInfo(archive).fileName()
            + "\n把 ZIP 作为附件发给 " + product::supportEmail
            + "，并简述出错前的操作。发送前可检查包内的截图和窗口标题。";
    } else if (hasFolder) {
        instructions = "诊断包生成失败。可打开诊断文件夹，将其中的报告、日志和截图发给 "
            + product::supportEmail + "。";
    } else {
        instructions = "可展开并复制错误详情，发送给 " + product::supportEmail + "。";
        if (!saveError.isEmpty()) instructions += "\n保存诊断失败 · " + saveError;
    }
    auto guidance = addText(instructions, "runtimeErrorGuidance");
    auto feedback = new QHBoxLayout;
    layout->addLayout(feedback);
    if (hasArchive || hasFolder) {
        auto open = new QPushButton(hasArchive ? "打开诊断包位置" : "打开诊断文件夹", dialog);
        open->setObjectName("openDiagnostic");
        open->setProperty("primary", true);
        classic::setFluentIcon(open, "Folder", true);
        feedback->addWidget(open);
        connect(open, &QPushButton::clicked, dialog, [archive, folder, hasArchive, guidance] {
            const auto destination = hasArchive ? QFileInfo(archive).absolutePath() : folder;
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(destination)))
                guidance->setText("无法打开文件夹。诊断文件位置\n" + QDir::toNativeSeparators(hasArchive ? archive : folder));
        });
    }
    auto mail = new QPushButton("联系开发者", dialog);
    mail->setObjectName("contactDeveloper");
    classic::setFluentIcon(mail, "Mail");
    feedback->addWidget(mail);
    feedback->addStretch();
    connect(mail, &QPushButton::clicked, dialog, [event, archive, hasArchive, guidance] {
        QUrl url;
        url.setScheme("mailto");
        url.setPath(product::supportEmail);
        QUrlQuery query;
        query.addQueryItem("subject", "OK-WW 双机版故障反馈 · " + product::releaseVersion);
        const auto attachment = hasArchive ? "\r\n请手动附上 " + QFileInfo(archive).fileName() : QString{};
        query.addQueryItem("body", "出错前的操作：\r\n\r\n诊断编号：" + event["diagnostic_id"].toString() + attachment);
        url.setQuery(query);
        const auto copied = !QDesktopServices::openUrl(url);
        if (copied) {
            QApplication::clipboard()->setText(product::supportEmail);
            guidance->setText(guidance->text() + "\n未找到邮件客户端，已复制反馈邮箱。");
        }
    });

    auto detailsToggle = new QPushButton("查看错误详情", dialog);
    detailsToggle->setObjectName("showRuntimeErrorDetails");
    detailsToggle->setCheckable(true);
    layout->addWidget(detailsToggle, 0, Qt::AlignLeft);
    auto detailView = new QPlainTextEdit(details, dialog);
    detailView->setObjectName("runtimeErrorDetails");
    detailView->setReadOnly(true);
    detailView->hide();
    layout->addWidget(detailView, 1);
    auto copy = new QPushButton("复制详情", dialog);
    copy->hide();
    layout->addWidget(copy, 0, Qt::AlignLeft);
    connect(copy, &QPushButton::clicked, dialog, [details] { QApplication::clipboard()->setText(details); });
    connect(detailsToggle, &QPushButton::toggled, dialog, [dialog, detailView, copy, detailsToggle](bool expanded) {
        detailView->setVisible(expanded);
        copy->setVisible(expanded);
        detailsToggle->setText(expanded ? "收起错误详情" : "查看错误详情");
        const auto screen = dialog->screen()->availableGeometry().height();
        dialog->resize(dialog->width(), qMin(expanded ? 610 : 400, screen - 60));
    });
    auto actions = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    auto close = actions->button(QDialogButtonBox::Close);
    close->setText("知道了");
    close->setDefault(true);
    auto retry = actions->addButton("重试任务", QDialogButtonBox::ActionRole);
    retry->setObjectName("retryFailedTask");
    connect(actions, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(retry, &QPushButton::clicked, dialog, [this, dialog] {
        const auto id = retryTaskId_;
        dialog->accept();
        startTask(id);
    });
    auto cancelRetry=actions->addButton("取消自动重试",QDialogButtonBox::ActionRole);
    cancelRetry->setObjectName("cancelFailureRetry");
    cancelRetry->setVisible(retryScheduled);
    connect(cancelRetry,&QPushButton::clicked,dialog,[this,cancelRetry,retryStatus]{
        cancelTaskRecovery();
        retryStatus->setText("已取消自动重试，可手动重试。");
        cancelRetry->hide();
        if(taskStatus_)taskStatus_->setText("自动重试已取消");
        updateStartControl();
    });
    if(retryScheduled){
        auto tick=new QTimer(dialog);tick->setInterval(250);
        connect(tick,&QTimer::timeout,dialog,[this,retryStatus,cancelRetry,tick]{
            if(taskRecoveryTimer_.isActive()){
                retryStatus->setText(QString("异常已暂停 · %1 秒后自动重试").arg((taskRecoveryTimer_.remainingTime()+999)/1000));
            }else{
                cancelRetry->hide();
                retryStatus->setText(pendingStart_||!engineLaunchTask_.isEmpty()?"正在重新启动任务…":"当前未安排自动重试。");
                tick->stop();
            }
        });
        tick->start();
    }
    layout->addWidget(actions);
    if(!isVisible()||isMinimized())showNormal();
    dialog->show();
    dialog->raise();
}
void Window::pauseExecution() {
#ifdef OKWW_NATIVE_ONLY
    endgameStoppingTask_.clear();
#endif
    ++engineLaunchSerial_;engineLaunchTask_.clear();confirmedTask_.clear();
    automation_ = false;
    taskStopped_ = false;
    if (engineReady_)
        send({{"op", "pause"}});
    try {
        backend_.arm(false);
    } catch (const std::exception &e) {
        log(errorText(e));
    }
    updateStartControl();
}
void Window::stopTask() {
#ifdef OKWW_NATIVE_ONLY
    if (!taskQueue_.activeId().isEmpty() && queueSkipPending_.isEmpty()) {
        queueSkipPending_=taskQueue_.activeId(); taskQueue_.stopWhenIdle();
        if (refreshQueue_) refreshQueue_();
    } else if (queueRecoveryTimer_.isActive()) {
        queueRecoveryTimer_.stop();taskQueue_.stopWhenIdle();
        if(refreshQueue_)refreshQueue_();
    }
#endif
    cancelTaskRecovery();
    if (pendingStart_) {
        // Cancel the selected task, not the device session being connected.
        pendingStart_->task.clear();
        pendingStart_->exitAfter = false;
        pendingStart_->limitSeconds = 0;
    } else if (engineReady_ && (!engineLaunchTask_.isEmpty()||(automation_&&!currentTask_.isEmpty()))) {
        const auto stopped=engineLaunchTask_.isEmpty()?currentTask_:engineLaunchTask_;
        const auto serial=++engineLaunchSerial_;
        engineLaunchTask_.clear();
        send({{"op", "stop_task"}, {"task", stopped}},
             [this,serial,stopped](auto state) {
                 if(serial!=engineLaunchSerial_)return;
                 automation_ = !state["paused"].toBool(true);
#ifdef OKWW_NATIVE_ONLY
                 // A stop request is not confirmation that the worker released input.
                 if(endgameStoppingTask_==stopped&&automation_){updateStartControl();return;}
#endif
                 if(currentTask_==stopped)currentTask_.clear();
                 if(confirmedTask_==stopped)confirmedTask_.clear();
                 updateStartControl();
             }, [this,serial](const QString &error) { if(serial==engineLaunchSerial_)showExecutionError(error); });
    }
    taskStopped_ = true;
    updateStartControl();
    refreshTaskInfo();
#ifdef OKWW_NATIVE_ONLY
    if(!endgameStoppingTask_.isEmpty()){log("已请求停止高难副本，正在等待当前任务释放操作。");return;}
#endif
    log("当前任务已停止，实时触发继续运行；停止线程请到双机设置点击“停止”。");
}
void Window::pause() {
#ifdef OKWW_NATIVE_ONLY
    if (!taskQueue_.activeId().isEmpty()) {
        taskQueue_.interrupted(taskQueue_.activeId(), "全局暂停中断了任务；重新排队会从任务入口开始");
        queueSkipPending_.clear(); if (refreshQueue_) refreshQueue_();
    } else if (taskQueue_.running()) taskQueue_.stopWhenIdle();
    queueRecoveryTimer_.stop();
#endif
    cancelTaskRecovery();
    if (pendingStart_) {
        pendingStart_.reset();
        startupTimer_.stop();
        if (busy_)
            automation_ = false;
        else
            pauseExecution();
        updateStartControl();
        return;
    }
    pauseExecution();
}
void Window::startTask(QString id, bool exitAfter, double limitSeconds, bool automatic) {
#ifdef OKWW_NATIVE_ONLY
    if(runtime::raid::supported(id)){
        const auto snapshot=queueDispatching_?queueDispatchSnapshot_:runtime::raid::values(taskById(id));
        const auto issue=runtime::raid::preflight(id,runtime::raid::Directory(catalog_["characters"].toArray()),snapshot);
        if(!issue.isEmpty()){log("未启动："+issue);if(taskStatus_)taskStatus_->setText(issue);return;}
    }
#endif
    if(review::blockedAction("task/"+id))return;
#ifdef OKWW_NATIVE_ONLY
    if (!queueDispatching_ && (taskQueue_.running() || !taskQueue_.activeId().isEmpty() || taskQueue_.waitingForIdle())) {
        log("任务队列正在管理执行，请先停止队列。");
        return;
    }
#endif
#ifdef OKWW_NATIVE_ONLY
    if(!queueDispatching_&&!id.isEmpty()&&(engineLaunchTask_==id||(!pendingStart_&&automation_&&currentTask_==id)))return;
#endif
    if (!automatic) cancelTaskRecovery();
    if (teamOperation_) {
        log("正在切换队伍代码，请等待完成后启动。");
        return;
    }
    if (closing_ || pendingStart_ || stoppingDevices_ || stopRequested_)
        return;
    if (busy_) {
        log("设备正在处理操作，请稍候再开始。");
        return;
    }
    ++startupErrorGeneration_;
    startupErrorClock_.start();
    try {
        collectSettings();
    } catch (const std::exception &e) {
        failStartup(errorText(e));
        return;
    }
    if(config_.browserCloud() && openedCloudBrowserPreference_!=config_.s("capture.cloud_browser")) {
        const QString hint = "请先点击“打开云游戏浏览器”，登录并进入游戏后再启动。";
#ifdef OKWW_NATIVE_ONLY
        if (unattendedClock_.isValid()) {
            failStartup(hint);
            return;
        }
#endif
        showCloudGameHint(hint);
        return;
    }
    if(!id.isEmpty()&&automation_&&!currentTask_.isEmpty()&&currentTask_!=id)
        log("正在切换任务："+currentTask_+" → "+id+"；上一任务释放后才运行新任务。");
    pendingStart_ = StartRequest{id, exitAfter, limitSeconds, config_};
#ifdef OKWW_NATIVE_ONLY
    if (queueDispatching_) pendingStart_->queueSnapshot=queueDispatchSnapshot_;
#endif
    automaticStart_ = automatic;
    if (!automatic && !id.isEmpty()) {
        recoveryRequest_ = pendingStart_;
        recoveryRunClock_.start();
    }
#ifdef OKWW_NATIVE_ONLY
    if (!engineReady_ && !engineLoadError_.isEmpty()) startEngine();
#endif
    startupTimer_.start(30000);
    updateStartControl();
    continueStart();
}
void Window::continueStart() {
    if (!pendingStart_ || pendingStart_->realtimeTicket || busy_ || closing_)
        return;
    if (!engineReady_ && !engineLoadError_.isEmpty()) {
        pendingStart_->waitingForEngine = true;
        failStartup("任务引擎载入失败：" + engineLoadError_);
        return;
    }
    const auto state = backend_.snapshot();
    const auto box = state["box"].toObject();
    if (!backend_.configurationMatches(pendingStart_->config) ||
        !state["capture_connected"].toBool() || !box["connected"].toBool()) {
        if (pendingStart_->connected) {
            failStartup(state["error"].toString().isEmpty()
                            ? "采集画面或盒子尚未就绪，请检查设备连接。" : state["error"].toString());
            return;
        }
        pendingStart_->connected = true;
        pauseExecution();
        prepareConnection(pendingStart_->config);
        return;
    }
    if (!box["keyboard"].toBool()) {
        failStartup(box["capability"].toString("盒子没有可用键盘路由，请检查连接后重试。"));
        return;
    }
    if (!engineReady_) {
        if (!pendingStart_->waitingForEngine) {
            pendingStart_->waitingForEngine = true;
            startupTimer_.start(120000);
            log("视频与键鼠已连接，正在等待任务引擎和脚本目录载入…");
        }
#ifdef OKWW_NATIVE_ONLY
        if (!nativeEngine_ && !nativeRestartPending_)
            startEngine();
#else
        if (engine_.state() == QProcess::NotRunning)
            startEngine();
#endif
        return;
    }
    const auto request = *pendingStart_;
    if (!request.connected)
        log("复用现有设备连接，直接准备任务。");
    // Keep the same owner through the real-time engine handoff. Other entry
    // points, including the queue, already respect pendingStart_.
    quint64 ticket = 0;
    if (request.task.isEmpty()) {
        ticket = pendingStart_->realtimeTicket = ++realtimeStartSerial_;
        startupTimer_.start(30000);
    } else {
        pendingStart_.reset();
        startupTimer_.stop();
    }
#ifndef OKWW_NATIVE_ONLY
    try {
        backend_.arm(true);
    } catch (const std::exception &e) {
        failStartup(errorText(e));
        return;
    }
#endif
    // Engine::start invalidates the prior execution gate. The engine joins
    // that worker and releases its input before spawning the new one.
    const auto serial=++engineLaunchSerial_;
    engineLaunchTask_=request.task;
    send({{"op", "start"}, {"task", request.task}, {"exit_after", request.exitAfter},
          {"limit_seconds", request.limitSeconds}, {"queue_snapshot", request.queueSnapshot}},
         [this, id = request.task, ticket,serial](auto) {
             if(serial!=engineLaunchSerial_)return;
             if (ticket && !consumeRealtimeStart(ticket)) return;
             automation_ = true;
             executionError_.clear();
             retryTaskId_.clear();
             if(runtimeErrorDialog_)runtimeErrorDialog_->close();
             banner_->hide();
             taskStopped_ = false;
             taskRunClock_.restart();
             taskInfoElapsedSeconds_ = 0;
             combatInfo_ = {};
             taskProgress_ = {};
             updateStartControl();
             emit taskStartAccepted(id);
         },
         [this, ticket,serial](const QString &error) {
             if (serial==engineLaunchSerial_&&(!ticket || consumeRealtimeStart(ticket))) failStartup(error);
         });
    currentTask_ = request.task;
    updateStartControl();
}
void Window::startEngine() {
#ifdef OKWW_NATIVE_ONLY
    if (closing_)
        return;
    if (nativeEngine_ && !nativeEngine_->idle()) {
        engineReady_ = false;
        engineStatus_->setText("正在等待上一次任务释放…");
        if (!nativeRestartPending_) {
            nativeRestartPending_ = true;
            QTimer::singleShot(50, this, [this] {
                nativeRestartPending_ = false;
                startEngine();
            });
        }
        return;
    }
    try {
        engineReady_ = false;
        nativeEngine_.reset();
        engineLoadError_.clear();
        callbacks_.clear();
        errorCallbacks_.clear();
        const int generation = ++nativeGeneration_;
        nativeEngine_ = std::make_unique<runtime::Engine>(backend_, root_, data_);
        nativeEngine_->setRecognitionMonitorEnabled(previewRecognition_);
        connect(nativeEngine_.get(), &runtime::Engine::message, this, [this, generation](auto message) {
            if (generation == nativeGeneration_)
                handleEngineMessage(message);
        });
        restartEngine_ = false;
        nativeEngine_->load();
    } catch (const std::exception &error) {
        engineReady_ = false;
        engineLoadError_ = errorText(error);
        engineStatus_->setText("任务引擎载入失败：" + engineLoadError_);
        log(engineStatus_->text());
    }
#else
    if (engine_.state() != QProcess::NotRunning)
        return;
    restartEngine_ = false;
    outputBuffer_.clear();
    errorBuffer_.clear();
    engineReady_ = false;
    engineStatus_->setText("兼容引擎正在加载…");
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("OKWW_NATIVE_TOKEN", backend_.token());
    env.insert("OKWW_NATIVE_MAPPING", backend_.mappingName());
    env.insert("OKWW_NATIVE_PORT", QString::number(backend_.port()));
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    env.remove("QT_PLUGIN_PATH");
    env.remove("QT_QPA_PLATFORM_PLUGIN_PATH");
    engine_.setProcessEnvironment(env);
    engine_.setWorkingDirectory(root_);
    engine_.start(python_, {root_ + "/workshop/bridge/worker.py", "--root", root_, "--data", data_});
#endif
}
void Window::send(QJsonObject q, std::function<void(QJsonObject)> cb, std::function<void(QString)> failed) {
    if (!engineReady_) {
        log("执行器尚未准备好。");
        if (failed) failed("执行器尚未准备好，配置尚未保存。");
        return;
    }
    int id = nextId_++;
    q["id"] = id;
    if (cb)
        callbacks_[id] = cb;
    if (failed)
        errorCallbacks_[id] = failed;
#ifdef OKWW_NATIVE_ONLY
    nativeEngine_->command(q);
#else
    engine_.write(QJsonDocument(q).toJson(QJsonDocument::Compact) + '\n');
#endif
}
void Window::readEngine() {
    outputBuffer_ += engine_.readAllStandardOutput();
    if (outputBuffer_.size() > 20 * 1024 * 1024) {
        outputBuffer_.clear();
        log("兼容引擎返回数据过大。");
        return;
    }
    int n;
    while ((n = int(outputBuffer_.indexOf('\n'))) >= 0) {
        auto line = outputBuffer_.left(n);
        outputBuffer_.remove(0, n + 1);
        QJsonParseError error;
        auto doc = QJsonDocument::fromJson(line, &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject())
            continue;
        handleEngineMessage(doc.object());
    }
}
void Window::handleEngineMessage(const QJsonObject &o) {
    auto event = o["event"].toString();
    if (event == "ready") {
        engineLoadError_.clear();
        engineReady_ = true;
        setCatalog(o["data"].toObject());
#ifdef OKWW_NATIVE_ONLY
        // A fast navigation can open an editor before the asynchronous
        // catalogue arrives. Populate it now, not only on the next visit.
        if(workspaceId_=="endgame"&&refreshEndgame_)refreshEndgame_();
        if(workspaceId_=="daily"&&refreshDaily_)refreshDaily_();
        engineStatus_->setText("任务引擎已就绪 · 外部采集与硬件键鼠");
        setWindowTitle(product::title);
        banner_->setText("点击“开始”自动连接设备并启用实时任务；副本等任务可在任务页直接开始。");
#else
        engineStatus_->setText("兼容引擎就绪");
        log("原版任务和角色代码已载入。");
#endif
        updateStartControl();
        QTimer::singleShot(0, this, &Window::continueStart);
    } else if (event == "initialization_error") {
        engineReady_ = false;
        engineLoadError_ = o["error"].toString("未知的执行器载入错误");
        log("任务引擎载入失败：" + engineLoadError_);
        if (pendingStart_) {
            pendingStart_->waitingForEngine = true;
            failStartup("任务引擎载入失败：" + engineLoadError_);
        }
    } else if (event == "catalog_changed") {
        setCatalog(o["data"].toObject());
    } else if (event == "log") {
        log(o["text"].toString());
    } else if (event == "input_recovered") {
        if(executionError_.isEmpty())banner_->hide();
    } else if (event == "task_done") {
#ifdef OKWW_NATIVE_ONLY
        queueTaskFinished(o["task"].toString());
#endif
        if (recoveryRequest_ && recoveryRequest_->task == o["task"].toString()) cancelTaskRecovery();
        if(confirmedTask_==o["task"].toString())confirmedTask_.clear();
        if(engineLaunchTask_==o["task"].toString())engineLaunchTask_.clear();
        if(refreshDailyRun_)refreshDailyRun_();
        log("任务执行完毕：" + o["task"].toString());
        if (taskProgress_["task"] != o["task"]) taskProgress_ = {};
        taskProgress_["task"] = o["task"];
        taskProgress_["stage"] = "上次任务已完成";
        taskProgress_["finished"] = true;
        taskProgress_["current"] = 1;
        taskProgress_["total"] = 1;
        taskProgress_["unit"] = "项任务";
        refreshTaskInfo();
    } else if (event == "notification") {
        if (tray_)
            tray_->showMessage(o["title"].toString(), o["text"].toString(),
                               o["error"].toBool() ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information,
                               10000);
    } else if (event == "quit_requested") {
        log("已按“完成后退出”设置退出软件。双机模式不关闭游戏机上的游戏。");
        closing_ = true;
        QTimer::singleShot(0, this, &QWidget::close);
    } else if (event == "error") {
        showExecutionError(o["error"].toString(), o);
    } else if (event == "task_progress") {
        const auto progress = o["data"].toObject();
        bool matches = progress["task"] == currentTask_;
        if (currentTask_.isEmpty()) {
            matches=false;
            for (auto entry:catalog_["tasks"].toArray())
                if (entry.toObject()["id"]==progress["task"] && entry.toObject()["trigger"].toBool()) matches=true;
        }
        if (automation_ && matches && !(currentTask_.isEmpty() && taskProgress_["finished"].toBool() &&
                                       !taskProgress_["flow"].toArray().isEmpty())) {
            taskProgress_ = progress;
#ifdef OKWW_NATIVE_ONLY
            if (!taskQueue_.activeId().isEmpty()) {
                queueProgress_=progress;
                if (refreshQueue_) refreshQueue_();
            }
#endif
            refreshTaskInfo();
        }
    } else if (event == "recognition_sample") {
        if (!previewRecognition_ ||
            (!currentTask_.isEmpty() && !o["task"].toString().isEmpty() &&
             o["task"].toString() != currentTask_))
            return;
        const auto readings = o["data"].toObject();
        const auto stamp = nowNs();
        for (auto it = readings.constBegin(); it != readings.constEnd(); ++it)
            previewRecognitionValues_.insert(it.key(), {it.value().toString(), stamp});
    } else if (event == "combat_info") {
        combatInfo_ = o["data"].toObject();
        refreshTaskInfo();
    } else if (event == "party_invalidated") {
        combatInfo_ = {{"code_state", "pending"}};
        previewRecognitionValues_.clear();
        refreshTaskInfo();
    } else if (event == "status") {
        auto s = o["data"].toObject();
        automation_ = !closing_ && !stopRequested_ && !stoppingDevices_ && !s["paused"].toBool(true);
        const auto task = s["current"].toString();
        if (task != currentTask_) previewRecognitionValues_.clear();
        currentTask_=task;
        confirmedTask_=automation_?task:QString{};
#ifdef OKWW_NATIVE_ONLY
        if(!automation_||endgameStoppingTask_!=task)endgameStoppingTask_.clear();
#endif
        if(!engineLaunchTask_.isEmpty()&&confirmedTask_==engineLaunchTask_&&!s["warming"].toBool())engineLaunchTask_.clear();
#ifdef OKWW_NATIVE_ONLY
        queueEngineStatus(s);
#endif
        refreshTaskActions();
        updateStartControl();
        taskStatus_->setText(
            stopRequested_ || stoppingDevices_ ? "正在停止并断开设备…"
            : pendingStart_ ? pendingStart_->waitingForEngine ? "设备已连接，正在载入任务引擎与脚本… 可取消"
                                                                  : "正在连接视频与键鼠… 可取消"
            : taskRecoveryTimer_.isActive() ? "异常已暂停 · 等待自动重试"
            : !executionError_.isEmpty() ? "异常已暂停 · 修正问题后可直接重试任务"
            : automation_
                ? "正在运行：" + (s["current"].toString().isEmpty() ? "实时触发" : s["current"].toString())
                : devicesRunning_ && taskStopped_ ? "当前任务已停止 · 设备保持连接"
                : devicesRunning_ ? "自动任务已暂停 · 设备保持连接" : "已停止 · 设备已断开");
        if (!pendingStart_ && automation_ && s["warming"].toBool())
            taskStatus_->setText("正在准备工坊与识别资源… 可点击暂停");
    } else {
        int id = o["id"].toInt();
        auto cb = callbacks_.take(id);
        auto failed = errorCallbacks_.take(id);
        if (!o["ok"].toBool()) {
            log(o["error"].toString());
            if (failed)
                failed(o["error"].toString());
        } else if (cb)
            cb(o["data"].toObject());
    }
}
void Window::updateStatus() {
    if (busy_)
        return;
    const auto s = backend_.snapshot();
    const auto actual = s["actual"].toObject();
    const auto box = s["box"].toObject();
    const bool running = s["running"].toBool(), captured = s["capture_connected"].toBool();
    devicesRunning_ = running;
    updateStartControl();
    connectionTitle_->setText(running ? "设备状态 · 已连接" : "设备状态 · 未连接");
    startConnection_->setText(running ? "仅应用设备配置" : "仅连接预览");
    if (auto stop = findChild<QPushButton *>("stopThread"))
        stop->setEnabled(running);
    if (auto test = findChild<QPushButton *>("boxTest")) {
        test->setProperty("boxConnected", box["connected"].toBool());
        test->setEnabled(running && box["connected"].toBool() && !pendingStart_ && !stopRequested_ && !stoppingDevices_);
    }
    QString captureConnectionLabel = "已连接";
    if (actual["fallback_from"] == "DXGI")
        captureConnectionLabel = "已改用 Win32";
    else if (actual["backend"] == "WEBRTC")
        captureConnectionLabel = actual["browser_capture"] == "video" ? "WebRTC 视频流" : "浏览器页面";
    else if (QStringList{"WGC", "WGC_HDR", "BitBlt_RenderFull"}.contains(actual["backend"].toString()))
        captureConnectionLabel = actual["backend"].toString();
    captureConnection_->setText(
        captured ? QString("%1 · 实测 %2 FPS")
                       .arg(captureConnectionLabel)
                       .arg(actual["measured_fps"].toDouble(), 0, 'f', 1)
                 : "未连接");
    boxConnection_->setText(s["dry_run"].toBool()       ? "离线测试 · 未连接实物"
                            : box["connected"].toBool() ? "已连接"
                                                        : "未连接");
    if (!s["dry_run"].toBool() && box["transport_samples"].toInt() > 0) {
        const bool local = QStringList{"sendinput", "postmessage", "pynput"}.contains(box["protocol"].toString());
        boxConnection_->setText(boxConnection_->text() + (local ? QString(" · 调用 %1 ms（P95 %2 ms）") : QString(" · 应答 %1 ms（P95 %2 ms）"))
            .arg(box["transport_p50_ms"].toDouble(), 0, 'f', 1)
            .arg(box["transport_p95_ms"].toDouble(), 0, 'f', 1));
        boxConnection_->setToolTip(local ? "最近 128 次 Windows SendInput 调用耗时，不代表目标程序接收或游戏响应时间。" : "最近 128 次主机发送至协议应答的通信时间，不包含游戏处理和 USB 报告生效时间。");
    }
    frameParameters_->setText(
        captured ? QString("%1 × %2 · %3\n%4 %5 FPS")
                       .arg(actual["width"].toInt())
                       .arg(actual["height"].toInt())
                       .arg(config_.s("capture.source") == "card" && actual["fourcc"] == "RGB3"
                            ? QStringLiteral("RGB24") : actual["fourcc"].toString())
                       .arg(QStringList{"DXGI","WIN32","WEBRTC"}.contains(actual["backend"].toString()) ? "上限" : "协商")
                       .arg(actual["negotiated_fps"].toDouble(actual["requested_fps"].toDouble()))
                 : "—");
    frameAge_->setText(
        s["age_ms"].toDouble(-1) < 0 ? "—" : QString("%1 ms").arg(s["age_ms"].toDouble(), 0, 'f', 1));
    deviceStatus_->setText(!s["error"].toString().isEmpty() ? s["error"].toString()
                           : running                        ? "当前配置已应用。"
                                                            : "可点击“启动线程”连接并运行已启用的实时任务。");
    deviceStatus_->setToolTip(deviceStatus_->text());
    connectionTaskStatus_->setText(
        pendingStart_ && pendingStart_->realtimeTicket ? "已发送实时任务启动请求，正在等待任务引擎确认…"
        : pendingStart_ ? pendingStart_->waitingForEngine ? "设备已连接，正在载入任务引擎与脚本… 可取消"
                                                        : "正在连接视频与键鼠… 可取消"
        : taskRecoveryTimer_.isActive() ? "异常已暂停 · 等待自动重试。点击停止可取消。"
        : !executionError_.isEmpty() ? "异常已暂停 · 设备保持连接。修正问题后点击“重试任务”，无需终止线程。"
        : automation_ ? "自动任务正在运行。"
        : running && taskStopped_ ? "当前任务已停止，设备保持连接。可开始新任务，或点击右上角的“停止”释放设备。"
        : running ? "设备已连接。点击“启动线程”运行实时任务，或点击右上角的“停止”释放设备。"
                  : "已停止，设备已断开。点击右上角的“启动线程”可重新连接并运行任务。");
    if (homeDevices_ && homeDevices_->count())
        homeDevices_->item(0)->setText(
            QString("PC版 %1：%2 / %3 + %4  %5×%6")
                .arg(captured ? "已连接" : "已断开", config_.s("capture.device_name"),
                     config_.s("capture.backend"),
                     s["dry_run"].toBool() ? "离线测试，不输出键鼠" : protocol_->currentText())
                .arg(config_.n("capture.width"))
                .arg(config_.n("capture.height")));
    if (previewRateClock_.isValid() && previewRateClock_.elapsed() >= 1000) {
        actualPreviewFps_ = previewFrames_ * 1000.0 / previewRateClock_.elapsed();
        previewFrames_ = 0;
        previewRateClock_.restart();
    }
    if (previewRate_)
        previewRate_->setText(captured ? QString("预览 %1 FPS · 采集实测 %2 FPS")
                                             .arg(actualPreviewFps_, 0, 'f', 1)
                                             .arg(actual["measured_fps"].toDouble(), 0, 'f', 1)
                                       : "预览等待画面");
    if (!captured) {
        previewFrame_.reset();
        for(auto view:{preview_,floatingPreview_,overviewPreview_,devicePreview_})
            if(view)view->setImage({});
    }
    if (!s["error"].toString().isEmpty()) {
        banner_->setText(s["error"].toString());
        banner_->show();
    }
    refreshTaskInfo();
}
QJsonObject Window::selectedTask(bool trigger) const {
    auto l = trigger ? triggerList_ : taskList_;
    return l->currentItem() ? l->currentItem()->data(Qt::UserRole).toJsonObject() : QJsonObject{};
}
QJsonObject Window::selectedTeam() const {
    return teamList_->currentItem() ? teamList_->currentItem()->data(Qt::UserRole).toJsonObject()
                                    : QJsonObject{};
}
#ifdef OKWW_NATIVE_ONLY
void Window::openRoleAtlas(int selected){
    auto current=overviewPreview_?overviewPreview_->currentFrame():QImage{};
    if(current.isNull()&&preview_)current=preview_->currentFrame();
    art::showArchive(this,roleAtlas_,selected,current);
}
#endif
void Window::setCatalog(const QJsonObject &c) {
    catalog_ = c;
#ifdef OKWW_NATIVE_ONLY
    if(roleAtlas_)roleAtlas_->registerLocal(c.value("characters").toArray());
#endif
    QStringList warnings;
    for (const auto &entry : c.value("team_warnings").toArray()) {
        const auto warning = entry.toObject();
        warnings.append(warning["path"].toString() + "：" + warning["error"].toString());
    }
    const auto summary = warnings.join('\n');
    if (teamWarnings_) {
        teamWarnings_->setVisible(!warnings.isEmpty());
        teamWarnings_->setText(QString("%1 份队伍配置待修复，其他队伍可继续使用。\n详细文件与原因见提示和运行日志。")
                                  .arg(warnings.size()));
        teamWarnings_->setToolTip(summary);
    }
    if (summary != teamWarningSummary_) {
        teamWarningSummary_ = summary;
        if (!summary.isEmpty()) log("无效队伍配置已单独保留，未删除原文件：\n" + summary);
    }
#ifdef OKWW_NATIVE_ONLY
    refreshScripts();
#endif
    const auto prefs = c["native_preferences"].toObject();
    minimizeToTray_ = prefs["close_to_tray"].toBool();
    auto hotkey = prefs["hotkey"].toString("F9");
    if (!qApp->property("offlineReview").toBool() && hotkey != hotkey_) {
        UnregisterHotKey(reinterpret_cast<HWND>(winId()), 1);
        hotkey_ = hotkey;
        if (QStringList{"F9", "F10", "F11", "F12"}.contains(hotkey_))
            RegisterHotKey(reinterpret_cast<HWND>(winId()), 1, MOD_NOREPEAT,
                           VK_F9 + hotkey_.mid(1).toInt() - 9);
    }
    loading_ = true;
    auto fill = [&](QListWidget *list, QJsonArray values) {
        auto key = [](const QJsonObject &o) {
            return o.contains("id")
                       ? o["id"].toString()
                       : QString::fromUtf8(QJsonDocument(o["team"].toArray()).toJson(QJsonDocument::Compact));
        };
        auto old =
            list->currentItem() ? key(list->currentItem()->data(Qt::UserRole).toJsonObject()) : QString{};
        QSignalBlocker block(list);
        list->clear();
        for (auto v : values) {
            auto o = v.toObject();
            auto display = o["name"].toString();
            if (list == teamList_) {
                QStringList labels;
                for (auto member : o["team"].toArray())
                    labels << characterName(member.toString());
                display = labels.join("，");
            }
            auto item = new QListWidgetItem(display, list);
            item->setData(Qt::UserRole, o);
            item->setToolTip(display);
            if (key(o) == old)
                list->setCurrentItem(item);
        }
        if (list->currentRow() < 0 && list->count())
            list->setCurrentRow(0);
    };
    QJsonArray tasks, triggers;
    for (auto v : c["tasks"].toArray())
        (v.toObject()["trigger"].toBool() ? triggers : tasks).append(v);
    fill(taskList_, tasks);
    fill(triggerList_, triggers);
    fill(globalList_, c["globals"].toArray());
    fill(teamList_, c["teams"].toArray());
    loading_ = false;
    showTask(false);
    showTask(true);
    showGlobal();
    showTeam();
#ifdef OKWW_NATIVE_ONLY
    if (refreshQueue_) refreshQueue_();
    if(workspaceId_=="teamHub"&&refreshTeamHub_)refreshTeamHub_();
#endif
}
void Window::buildFields(QWidget *target, const QJsonArray &fields,
                         std::function<void(QString, QJsonValue)> changed) {
    const bool automatic = target->property("autoSaveFields").toBool();
    auto layout = qobject_cast<QVBoxLayout *>(target->layout());
    if (!layout)
        layout = new QVBoxLayout(target);
    layout->setContentsMargins(6, 4, 6, 8);
    layout->setSpacing(0);
    while (auto child = layout->takeAt(0)) {
        if (child->widget()) {
            for (auto object : child->widget()->findChildren<QObject *>())
                object->blockSignals(true);
            child->widget()->blockSignals(true);
            child->widget()->hide();
            child->widget()->deleteLater();
        }
        delete child;
    }
    for (auto value : fields) {
        auto f = value.toObject();
        if(f["raidInternal"].toBool())continue;
        auto key = f["key"].toString(), kind = f["kind"].toString();
        const QJsonValue val = f.value("value");
        auto group = new QWidget;
        auto timer = automatic ? new QTimer(group) : nullptr;
        if (timer) {
            timer->setSingleShot(true);
            timer->setInterval(350);
            timer->setProperty("fieldAutoSave", true);
        }
        const auto latest = std::make_shared<QJsonValue>(val);
        const auto commit = [timer, changed, key, latest] {
            timer->stop();
            changed(key, *latest);
        };
        if (timer) connect(timer, &QTimer::timeout, group, commit);
        const auto edited = [timer, target, latest](QJsonValue value) {
            *latest = value;
            if (auto status = target->findChild<QLabel *>("configSaveStatus")) status->setText("正在保存…");
            timer->start();
        };
        if (timer)
            connect(qApp, &QApplication::focusChanged, group, [group, timer, commit](QWidget *old, QWidget *next) {
                if (timer->isActive() && old && group->isAncestorOf(old) && (!next || !group->isAncestorOf(next)))
                    commit();
            });
        group->setObjectName("configRow");
        auto row = new QHBoxLayout(group);
        const bool compact=target->property("compactFields").toBool();
        row->setContentsMargins(compact?4:14,compact?3:8,compact?4:14,compact?3:8);
        row->setSpacing(compact?7:18);
        auto labels = new QWidget;
        auto labelLayout = new QVBoxLayout(labels);
        labelLayout->setContentsMargins(0, 0, 0, 0);
        labelLayout->setSpacing(3);
        auto label = new QLabel(f["label"].toString());
        if (target->property("boldLabels").toBool())
            label->setStyleSheet("font-weight:600;");
        label->setWordWrap(true);
        labelLayout->addWidget(label);
        QWidget *editor = nullptr;
        if (kind == "account_profiles") {
            auto w = new QPushButton(QString("配置账号 · %1 个").arg(val.toArray().size()));
            connect(w, &QPushButton::clicked, this, [this, val, changed, key] {
                editAccountProfiles(val.toArray(), [changed, key](QJsonValue values) { changed(key, values); });
            });
            editor = w;
        } else if (kind == "boolean") {
            auto w = new classic::Switch;
            w->setChecked(val.toBool());
            connect(w, &QAbstractButton::toggled, this, [changed, key](bool b) { changed(key, b); });
            editor = w;
        } else if (kind == "select") {
            auto w = new classic::ComboBox;
            auto opts = f["options"].toArray(), labels = f["option_labels"].toArray();
            for (int i = 0; i < opts.size(); ++i) {
                w->addItem(i < labels.size() ? labels[i].toString() : opts[i].toVariant().toString(),
                           opts[i].toVariant());
                if (opts[i] == val)
                    w->setCurrentIndex(i);
            }
            connect(w, &QComboBox::activated, this,
                    [changed, key, w] { changed(key, QJsonValue::fromVariant(w->currentData())); });
            editor = w;
        } else if (kind == "integer") {
            auto w = new QSpinBox;
            w->setRange(f["minimum"].isDouble() ? f["minimum"].toInt() : -1000000000,
                        f["maximum"].isDouble() ? f["maximum"].toInt() : 1000000000);
            w->setValue(val.toInt());
            if (automatic) connect(w, &QSpinBox::valueChanged, group, edited);
            connect(w, &QSpinBox::editingFinished, group, [changed, key, w, val, timer, commit] {
                if (timer) { if (timer->isActive()) commit(); }
                else if (w->value() != val.toInt())
                    changed(key, w->value());
            });
            w->setObjectName("field-" + key);
            w->setAccessibleName(f["label"].toString());
            editor = f["minimum"].isDouble() && f["maximum"].isDouble()
                         ? classic::sliderEditor(w) : w;
        } else if (kind == "number") {
            // Compact panels should not pad short delays with five zeroes.
            // Retain the backing precision and display every nonzero digit.
            class SecondsEditor final : public QDoubleSpinBox {
                QString textFromValue(double n) const override {
                    auto text=QDoubleSpinBox::textFromValue(n);
                    const auto decimal=text.indexOf(locale().decimalPoint());
                    while(decimal>=0&&text.size()>decimal+3&&text.endsWith('0'))text.chop(1);
                    return text;
                }
            };
            const bool seconds=compact&&(key=="F Start Delay"||key=="F Grace Timeout");
            auto w = seconds ? static_cast<QDoubleSpinBox*>(new SecondsEditor) : new QDoubleSpinBox;
            w->setDecimals(5);
            if(seconds) {w->setSuffix(" s");w->setSingleStep(.05);}
            w->setRange(f["minimum"].isDouble() ? f["minimum"].toDouble() : -1e9,
                        f["maximum"].isDouble() ? f["maximum"].toDouble() : 1e9);
            w->setValue(val.toDouble());
            if (automatic) connect(w, &QDoubleSpinBox::valueChanged, group, edited);
            connect(w, &QDoubleSpinBox::editingFinished, group, [changed, key, w, val, timer, commit] {
                if (timer) { if (timer->isActive()) commit(); }
                else if (w->value() != val.toDouble())
                    changed(key, w->value());
            });
            w->setObjectName("field-" + key);
            w->setAccessibleName(f["label"].toString());
            editor = f["minimum"].isDouble() && f["maximum"].isDouble()
                         ? classic::sliderEditor(w) : w;
        } else if (kind == "multi_selection" && !f["options"].toArray().isEmpty()) {
            auto w = new QWidget;
            auto grid = new QGridLayout(w);
            grid->setContentsMargins(0, 0, 0, 0);
            grid->setHorizontalSpacing(12);
            grid->setVerticalSpacing(6);
            const auto options = f["options"].toArray(), optionLabels = f["option_labels"].toArray();
            QVector<QCheckBox *> checks;
            for (int i = 0; i < options.size(); ++i) {
                auto check = new QCheckBox(i < optionLabels.size() ? optionLabels[i].toString()
                                                                   : options[i].toVariant().toString());
                check->setChecked(val.toArray().contains(options[i]));
                grid->addWidget(check, i / 2, i % 2);
                checks << check;
            }
            for (auto check : checks)
                connect(check, &QCheckBox::toggled, this, [changed, key, checks, options] {
                    QJsonArray values;
                    for (int i = 0; i < checks.size(); ++i)
                        if (checks[i]->isChecked())
                            values.append(options[i]);
                    changed(key, values);
                });
            editor = w;
        } else if (kind == "list") {
            auto wrap = new QWidget;
            auto vl = new QVBoxLayout(wrap);
            vl->setContentsMargins(0, 0, 0, 0);
            auto list = new QListWidget;
            list->setMaximumHeight(180);
            auto options = f["options"].toArray();
            auto labels = f["option_labels"].toArray();
            auto labelFor = [options, labels](QJsonValue v) {
                int i = -1;
                for (int n = 0; n < options.size(); ++n)
                    if (options[n] == v) {
                        i = n;
                        break;
                    }
                return i >= 0 && i < labels.size() ? labels[i].toString() : v.toVariant().toString();
            };
            for (auto value : val.toArray()) {
                auto item = new QListWidgetItem(labelFor(value), list);
                item->setData(Qt::UserRole, value.toVariant());
            }
            vl->addWidget(list);
            auto bar = new QHBoxLayout;
            auto choices = new classic::ComboBox;
            choices->setEditable(options.isEmpty());
            for (auto option : options)
                choices->addItem(labelFor(option), option.toVariant());
            bar->addWidget(choices, 1);
            auto save = [changed, key, list] {
                QJsonArray values;
                for (int i = 0; i < list->count(); ++i)
                    values.append(QJsonValue::fromVariant(list->item(i)->data(Qt::UserRole)));
                changed(key, values);
            };
            bar->addWidget(button(
                "添加",
                [this, list, choices, options, val, f, save, labelFor] {
                    QJsonValue value = options.isEmpty() ? QJsonValue(choices->currentText())
                                                         : QJsonValue::fromVariant(choices->currentData());
                    if (options.isEmpty() && !val.toArray().isEmpty() && val.toArray().first().isDouble()) {
                        bool ok = false;
                        double n = choices->currentText().toDouble(&ok);
                        if (!ok) {
                            log("请输入数值");
                            return;
                        }
                        value = n;
                    }
                    if (!f["allow_duplication"].toBool())
                        for (int i = 0; i < list->count(); ++i)
                            if (QJsonValue::fromVariant(list->item(i)->data(Qt::UserRole)) == value)
                                return;
                    auto item = new QListWidgetItem(labelFor(value), list);
                    item->setData(Qt::UserRole, value.toVariant());
                    save();
                },
                this));
            vl->addLayout(bar);
            auto order = new QHBoxLayout;
            order->addWidget(button(
                "上移",
                [list, save] {
                    int i = list->currentRow();
                    if (i > 0) {
                        list->insertItem(i - 1, list->takeItem(i));
                        list->setCurrentRow(i - 1);
                        save();
                    }
                },
                this));
            order->addWidget(button(
                "下移",
                [list, save] {
                    int i = list->currentRow();
                    if (i >= 0 && i + 1 < list->count()) {
                        list->insertItem(i + 1, list->takeItem(i));
                        list->setCurrentRow(i + 1);
                        save();
                    }
                },
                this));
            order->addWidget(button(
                "移除",
                [list, save] {
                    if (list->currentRow() >= 0) {
                        delete list->takeItem(list->currentRow());
                        save();
                    }
                },
                this));
            vl->addLayout(order);
            editor = wrap;
        } else if (kind == "json") {
            auto wrap = new QWidget;
            auto l = new QVBoxLayout(wrap);
            l->setContentsMargins(0, 0, 0, 0);
            auto input = new QPlainTextEdit;
            input->setMaximumHeight(180);
            const auto encoded = QJsonDocument(QJsonArray{val}).toJson(QJsonDocument::Compact);
            input->setPlainText(QString::fromUtf8(encoded.mid(1, encoded.size() - 2)));
            l->addWidget(input);
            const auto save = [this, changed, key, input] {
                QJsonParseError error;
                const auto document = QJsonDocument::fromJson('[' + input->toPlainText().toUtf8() + ']', &error);
                if (error.error != QJsonParseError::NoError || !document.isArray() || document.array().size() != 1) {
                    log("参数未保存：请输入有效的 JSON 值。");
                    return;
                }
                changed(key, document.array()[0]);
            };
            if (automatic) {
                connect(input, &QPlainTextEdit::textChanged, group, [target, input, timer, edited] {
                    QJsonParseError error;
                    const auto doc = QJsonDocument::fromJson('[' + input->toPlainText().toUtf8() + ']', &error);
                    if (error.error == QJsonParseError::NoError && doc.isArray() && doc.array().size() == 1) {
                        input->setProperty("autoSaveInvalid", false);
                        edited(doc.array()[0]);
                    } else {
                        input->setProperty("autoSaveInvalid", true);
                        timer->stop();
                        if (auto status = target->findChild<QLabel *>("configSaveStatus"))
                            status->setText("输入不完整，尚未保存；上一次有效配置已保留。");
                    }
                });
            } else l->addWidget(button("保存", save, this));
            editor = wrap;
        } else if (kind == "multiline") {
            auto wrap = new QWidget;
            auto l = new QVBoxLayout(wrap);
            l->setContentsMargins(0, 0, 0, 0);
            auto w = new QPlainTextEdit;
            w->setMaximumHeight(160);
            w->setPlainText(val.isArray() ? QString::fromUtf8(QJsonDocument(val.toArray()).toJson())
                                          : val.toString());
            l->addWidget(w);
            if (automatic) connect(w, &QPlainTextEdit::textChanged, group, [edited, w] { edited(w->toPlainText()); });
            else l->addWidget(button(
                "保存",
                [this, changed, key, w, kind] {
                    if (kind == "list") {
                        auto doc = QJsonDocument::fromJson(w->toPlainText().toUtf8());
                        if (!doc.isArray()) {
                            log("请输入 JSON 列表，例如 [1, 2, 3]");
                            return;
                        }
                        changed(key, doc.array());
                    } else
                        changed(key, w->toPlainText());
                },
                this));
            editor = wrap;
        } else {
            auto w = new QLineEdit(val.toVariant().toString());
            if (f["secret"].toBool())
                w->setEchoMode(QLineEdit::Password);
            if (automatic) connect(w, &QLineEdit::textEdited, group, edited);
            connect(w, &QLineEdit::editingFinished, group, [changed, key, w, val, timer, commit] {
                if (timer) { if (timer->isActive()) commit(); }
                else if (w->text() != val.toVariant().toString())
                    changed(key, w->text());
            });
            editor = w;
        }
        editor->setObjectName("field-" + key);
        editor->setAccessibleName(f["label"].toString());
        if (kind != "boolean") {
            editor->setMinimumWidth(target->property("compactFields").toBool() ? 110 : 230);
            editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        }
        row->addWidget(labels, 1);
        row->addWidget(editor, kind == "boolean" ? 0 : 1);
        if (!f["description"].toString().isEmpty() && target->property("compactFields").toBool()) {
            label->setToolTip(f["description"].toString());
            editor->setToolTip(f["description"].toString());
        } else if (!f["description"].toString().isEmpty()) {
            auto help = new QLabel(f["description"].toString());
            help->setWordWrap(true);
            help->setObjectName("caption");
            labelLayout->addWidget(help);
        }
        layout->addWidget(group);
    }
    if (automatic) {
        auto status = new QLabel("修改后自动保存");
        status->setObjectName("configSaveStatus");
        status->setProperty("caption", true);
        status->setWordWrap(true);
        layout->addWidget(status);
    }
    layout->addStretch();
}
void Window::flushFieldSaves() {
    for (auto timer : findChildren<QTimer *>())
        if (timer->property("fieldAutoSave").toBool() && timer->isActive()) {
            timer->stop();
            QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection);
        }
}
void Window::showTask(bool trigger) {
    if (!loading_)
        renderTaskCards(trigger);
}
void Window::showGlobal() {
    if (!loading_)
        renderGlobalCards();
}
void Window::showTeam() {
    if (loading_)
        return;
    if (code_->document()->isModified() && selectedTeam()["team"].toArray() != editingTeam_ &&
        !settleCodeEdits()) {
        restoreCodeSelection();
        return;
    }
    auto t = selectedTeam();
    auto mode = t["mode"].toString();
    const bool hasModule = !t["source_files"].toArray().isEmpty();
    if (teamModeButton_) {
        teamModeButton_->setText(mode == "import"       ? "切换为内置代码"
                                 : t["python"].toBool() ? "切换为工坊代码"
                                                        : "切换为导入代码");
        teamModeButton_->setEnabled(hasModule && !teamOperation_);
        auto tint = [&](QPushButton *button, const QString &target) {
            QPixmap picture = classic::fluentIcon("Sync").pixmap(32, 32);
            QPainter painter(&picture);
            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            painter.fillRect(picture.rect(), target == "import" ? QColor("#1479ca") : QColor("#df303c"));
            painter.end();
            button->setProperty("fluentIcon", QVariant{});
            button->setIcon(QIcon(picture));
        };
        tint(teamModeButton_, mode == "import" ? "builtin" : "import");
        bool allImported = true, any = false;
        for (auto v : catalog_["teams"].toArray()) {
            auto team = v.toObject();
            if (team["source_files"].toArray().isEmpty())
                continue;
            any = true;
            allImported &= team["mode"] == "import";
        }
        auto target = allImported && any ? QString("builtin") : QString("import");
        allTeamModesButton_->setProperty("targetMode", target);
        allTeamModesButton_->setText(target == "builtin" ? "切换全部队伍为内置代码"
                                                         : "切换全部队伍为导入代码");
        allTeamModesButton_->setEnabled(any && !teamOperation_);
        tint(allTeamModesButton_, target);
    }
    teamStatus_->setText(mode == "import"    ? "当前使用：导入连招"
                         : mode == "builtin" ? "当前使用：内置连招（导入副本已保留）"
                                             : "当前使用：内置连招（尚未导入）");
    if (mode == "builtin" && !hasModule)
        teamStatus_->setText("当前使用：内置连招");
    if (t["python"].toBool())
        teamStatus_->setText(mode == "import" ? "当前使用：Python 工坊连招"
                                              : "当前使用：内置 Rust 连招（工坊代码已保留）");
    if (mode == "import" && t["native"].toBool() && !t["available"].toBool())
        teamStatus_->setText(teamStatus_->text() + "\n" + t["error"].toString());
    teamStatus_->setWordWrap(true);
    for (auto control : {static_cast<QWidget *>(teamList_), static_cast<QWidget *>(member_),
                         static_cast<QWidget *>(code_), static_cast<QWidget *>(codeSource_),
                         static_cast<QWidget *>(codeView_)})
        control->setEnabled(!teamOperation_);
    if (teamOperation_) {
        teamStatus_->setText("正在切换队伍代码…");
        saveCodeButton_->setEnabled(false);
        return;
    }
    QSignalBlocker block(member_);
    auto selected = member_->currentData();
    member_->clear();
    auto members = t["team"].toArray();
    for (int i = 0; i < members.size(); ++i)
        member_->addItem(characterName(members[i].toString()), members[i].toString());
    member_->setCurrentIndex(std::max(0, member_->findData(selected)));
    if (codeView_) {
        QSignalBlocker viewBlock(codeView_);
        const auto view =
            t["team"].toArray() == editingTeam_ ? codeView_->currentData().toString() : QString("active");
        codeView_->clear();
        codeView_->addItem("当前使用的代码", "active");
        if (hasModule && mode == "builtin")
            codeView_->addItem("保留的导入代码（仅查看）", "import");
        codeView_->setCurrentIndex(std::max(0, codeView_->findData(view)));
        codeView_->setVisible(hasModule && mode == "builtin");
    }
    updateCharacterPortrait();
    loadCode();
}
void Window::loadCode() {
#ifdef OKWW_NATIVE_ONLY
    const auto same = selectedTeam()["team"].toArray() == editingTeam_ &&
                      member_->currentData().toString() == editingMember_ &&
                      codeView_->currentData().toString() == editingView_ &&
                      selectedTeam()["mode"].toString() == editingMode_;
    requestTeamCode(same ? codeSource_->currentData().toString() : QString{});
#else
    if (loading_ || !engineReady_)
        return;
    auto team = selectedTeam();
    if (team.isEmpty()) {
        code_->clear();
        return;
    }
    auto member = member_->currentData().toString();
    updateCharacterPortrait();
    const auto selected = team["team"].toArray();
    if (code_->document()->isModified()) {
        if (selected == editingTeam_ && member == editingMember_)
            return;
        if (QMessageBox::question(this, "代码尚未保存", "切换角色会丢弃未保存的编辑。是否继续？",
                                  QMessageBox::Discard | QMessageBox::Cancel,
                                  QMessageBox::Cancel) != QMessageBox::Discard) {
            QSignalBlocker guard(teamList_);
            for (int i = 0; i < teamList_->count(); ++i)
                if (teamList_->item(i)->data(Qt::UserRole).toJsonObject()["team"].toArray() == editingTeam_)
                    teamList_->setCurrentRow(i);
            QSignalBlocker block(member_);
            member_->clear();
            auto restored = selectedTeam();
            auto members = restored["team"].toArray(), labels = restored["labels"].toArray();
            if (restored["native"].toBool())
                members = labels = restored["source_files"].toArray();
            for (int i = 0; i < members.size(); ++i)
                member_->addItem(i < labels.size() ? labels[i].toString() : members[i].toString(),
                                 members[i].toString());
            member_->setCurrentIndex(member_->findData(editingMember_));
            return;
        }
    }
    editingTeam_ = selected;
    editingMember_ = member;
    send({{"op", "team_code"}, {"team", team["team"]}, {"member", member}}, [this, member, selected](auto r) {
        if (member_->currentData().toString() == member && selectedTeam()["team"].toArray() == selected) {
            code_->setPlainText(r["code"].toString());
            code_->setReadOnly(r["read_only"].toBool());
            if (saveCodeButton_)
                saveCodeButton_->setEnabled(!r["read_only"].toBool());
            code_->document()->setModified(false);
        }
    });
#endif
}
void Window::smoke(const QString &report, bool integration) {
#ifdef OKWW_NATIVE_ONLY
    if(qApp->property("offlineReview").toBool()) { captureReview(report);return; }
#endif
    auto timer = new QTimer(this);
    timer->setInterval(200);
    auto deadline = std::make_shared<QElapsedTimer>();
    deadline->start();
    connect(timer, &QTimer::timeout, this, [this, timer, deadline, report, integration] {
        if (!engineReady_ && deadline->elapsed() < 30000)
            return;
        timer->stop();
        QJsonObject result{{"engine_ready", engineReady_},
                           {"tasks", catalog_["tasks"].toArray().size()},
                           {"teams", catalog_["teams"].toArray().size()}};
        result["ui_layout"] = "v2-incremental";
        result["ui_icons"] = "original-fluent-assets";
        result["task_cards"] = taskCards_.size();
        QJsonArray navigation;
        for (int i = 0; i < navigation_->count(); ++i)
            navigation.append(navigation_->item(i)->data(Qt::UserRole + 1).toString());
        for (int i = 0; i < bottomNavigation_->count(); ++i)
            navigation.append(bottomNavigation_->item(i)->data(Qt::UserRole + 1).toString());
        result["navigation"] = navigation;
#ifdef OKWW_NATIVE_ONLY
        bool pythonLoaded = GetModuleHandleW(L"python3.dll") != nullptr;
        for (int minor = 8; minor <= 15; ++minor)
            pythonLoaded |=
                GetModuleHandleW(reinterpret_cast<LPCWSTR>(QString("python3%1.dll").arg(minor).utf16())) !=
                nullptr;
        result["execution_engine"] = "C++ in-process / Qt frontend";
        result["python_loaded"] = pythonLoaded;
        bool importsValid = true;
        QJsonArray nativeTeams;
        for (auto value : catalog_["teams"].toArray()) {
            const auto team = value.toObject();
            if (team["mode"] == "import" && !team["available"].toBool())
                importsValid = false;
            nativeTeams.append(QJsonObject{
                {"team", team["team"]}, {"mode", team["mode"]}, {"available", team["available"]}});
        }
        result["import_teams_valid"] = importsValid;
        result["native_teams"] = nativeTeams;
#endif
        try {
            auto dryRunConfig = Config::defaults();
            backend_.start(dryRunConfig, true);
            uint64_t seq = 0;
            auto image = backend_.preview(QSize(960, 540), seq);
            preview_->setImage(image);
            result["native_preview"] = !image.isNull();
            backend_.testMove();
            result["dry_run_move"] = true;
            if (integration) {
                result["note"] = "GUI metadata and native preview smoke; see native integration report for "
                                 "input bridge tests";
            }
            grab().save(QFileInfo(report).absolutePath() + "/native-ui.png");
            QJsonObject pageReports;
            const QStringList checkPages{"home",
                                         "dualpc",
                                         "tasks",
                                         "triggers",
                                         "characters",
                                         "settings",
                                         "Game Hotkey",
                                         "Monthly Card Config",
                                         "Notification",
                                         "Character Config",
                                         "Task Recovery",
                                         "axis",
                                         "queue",
                                         "endgame",
                                         "logs",
                                         "scripts",
                                         "templates",
                                         "schedule",
                                         "about"};
            for (int page = 0; page < checkPages.size(); ++page) {
                navigate(checkPages[page]);
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                const auto path =
                    QFileInfo(report).absolutePath() + QString("/native-page-%1.png").arg(page + 1);
                pageReports[checkPages[page]] = grab().save(path);
                auto safeName = checkPages[page];
                safeName.replace(' ', '_');
                grab().save(QFileInfo(report).absolutePath() + "/native-" + safeName + ".png");
            }
            navigate("characters");
            QJsonArray editorRows;
            bool editorValid = true;
            for (int teamIndex = 0; teamIndex < teamList_->count(); ++teamIndex) {
                teamList_->setCurrentRow(teamIndex);
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                const auto team = selectedTeam();
                editorValid &= member_->count() == 3;
                for (int role = 0; role < member_->count(); ++role) {
                    member_->setCurrentIndex(role);
                    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                    const auto member = member_->currentData().toString();
                    bool valid = team["team"].toArray().contains(member) &&
                                 characterPortrait_->toolTip() == characterName(member) &&
                                 !characterPortrait_->pixmap().isNull() && !code_->toPlainText().isEmpty() &&
                                 codeSource_->count() > 0 && !teamCompatibility_->text().contains("失败");
                    if (team["mode"] == "builtin")
                        valid &= code_->isReadOnly();
                    else
                        valid &=
                            team["source_files"].toArray().contains(codeSource_->currentData().toString());
                    editorValid &= valid;
                    editorRows.append(QJsonObject{{"team", team["team"]},
                                                  {"member", member},
                                                  {"source", codeSource_->currentData().toString()},
                                                  {"mode", team["mode"]},
                                                  {"valid", valid}});
                    grab().save(QFileInfo(report).absolutePath() +
                                QString("/native-team-%1-character-%2.png").arg(teamIndex + 1).arg(role + 1));
                }
            }
            result["team_editor_valid"] = editorValid;
            result["team_editor_roles"] = editorRows;
            navigate("tasks");
            if (auto daily = taskCards_.value("DailyTask2")) {
                daily->setExpanded(true);
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                grab().save(QFileInfo(report).absolutePath() + "/native-task-expanded.png");
                daily->setExpanded(false);
            }
            navigate("dualpc");
            if (auto preview = findChild<QPushButton *>("previewToggle")) {
                preview->setChecked(true);
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                grab().save(QFileInfo(report).absolutePath() + "/native-preview-expanded.png");
            }
            result["page_images"] = pageReports;
            resize(1000, 680);
            uiPreferences_["theme"] = "dark";
            applyTheme();
            navigate("tasks");
            if (auto daily = taskCards_.value("DailyTask2"))
                daily->setExpanded(true);
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            result["dark_narrow_image"] =
                grab().save(QFileInfo(report).absolutePath() + "/native-dark-narrow.png");
            writeJson(report, result);
            backend_.stop();
        } catch (const std::exception &e) {
            result["error"] = errorText(e);
            writeJson(report, result);
        }
        closing_ = true;
        QTimer::singleShot(100, this, &QWidget::close);
    });
    timer->start();
}
} // namespace okww
