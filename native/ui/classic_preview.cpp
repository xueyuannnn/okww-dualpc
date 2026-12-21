#include "window.hpp"
#include <QSaveFile>
namespace okww {
namespace {
QString sampleFormat(PixelFormat format) {
    return format == PixelFormat::BGR24 ? QStringLiteral("RGB24") : formatName(format);
}
constexpr auto sampleHint = "点击画面记录原始坐标的 RGB 值。切换格式后会在同一位置补采一个样本。";
}
void Preview::setRecognitionOverlay(const QString &text) {
    if (!recognitionOverlay_ && !text.isEmpty()) {
        recognitionOverlay_ = new QLabel(this);
        recognitionOverlay_->setObjectName("recognitionOverlay");
        recognitionOverlay_->setAttribute(Qt::WA_TransparentForMouseEvents);
        recognitionOverlay_->setTextFormat(Qt::PlainText);
        recognitionOverlay_->setStyleSheet("background: rgba(15, 23, 42, 224); color: #f8fafc;"
                                         "border: 1px solid #475569; border-radius: 8px; padding: 7px 10px;"
                                         "font-size: 12px;");
        recognitionOverlay_->move(10, 10);
    }
    if (!recognitionOverlay_) return;
    const int maxWidth = std::max(1, width() - 20);
    if (recognitionOverlay_->text() != text || recognitionOverlay_->maximumWidth() != maxWidth) {
        recognitionOverlay_->setMaximumWidth(maxWidth);
        recognitionOverlay_->setText(text);
        recognitionOverlay_->adjustSize();
    }
    recognitionOverlay_->setVisible(!text.isEmpty());
}
void Window::setPreviewRecognition(bool enabled) {
    previewRecognition_ = enabled;
    if (enabled) {
        recognitionTimer_.start();
    } else {
        recognitionTimer_.stop();
        previewRecognitionValues_.clear();
    }
#ifdef OKWW_NATIVE_ONLY
    if (nativeEngine_) nativeEngine_->setRecognitionMonitorEnabled(enabled);
#endif
    refreshPreviewRecognition();
}
void Window::refreshPreviewRecognition() {
    QStringList lines;
    if (previewRecognition_) {
        const auto now = nowNs();
        const QStringList combat{"当前角色", "队伍人数", "锁定目标", "敌人血条", "协奏", "共鸣技能 · E",
                                  "声骸技能 · Q", "共鸣解放 · R", "额外动作"};
        const QStringList task{"每日活跃度", "每日体力进度", "当前体力", "备用体力", "目标副本"};
        const auto append = [&](const QStringList &names, i64 expiry, bool requireRunning) {
            for (const auto &name : names) {
                const auto reading = previewRecognitionValues_.value(name);
                const bool fresh = (!requireRunning || automation_) && !reading.first.isEmpty() &&
                                   now - reading.second < expiry;
                lines.append(name + "  " + (fresh ? reading.first.left(32) : QStringLiteral("未识别")));
            }
        };
        append(combat, 3'000'000'000LL, true);
        append(task, 15'000'000'000LL, false);
    }
    const auto text = lines.join('\n');
    for (auto *view : {preview_, floatingPreview_, overviewPreview_, devicePreview_})
        if (view) view->setRecognitionOverlay(text);
}
QString Window::previewSampleSource() const {
    const auto source = config_.s("capture.source");
    const auto label = source == "card" ? "采集卡" : config_.browserCloud() ? "云游戏"
                           : config_.s("capture.recognition_mode") == "remote" ? "远程" : "单机";
    return QString::fromUtf8(label) + " " + sampleFormat(previewFrame_->format);
}
void Window::samplePreview(QPointF position, bool reset) {
    if (!previewFrame_) return;
    if (reset) previewSamples_.clear();
    previewSamplePosition_ = position;
    const auto &frame = *previewFrame_;
    const auto image = frameImage(frame);
    if (image.isNull()) return;
    const int x = std::clamp(int(position.x() * image.width()), 0, image.width() - 1);
    const int y = std::clamp(int(position.y() * image.height()), 0, image.height() - 1);
    const auto color = image.pixelColor(x, y);
    const auto format = previewSampleSource();
    previewSamples_[format] = QString("%1 (%2, %3) · RGB %4, %5, %6")
        .arg(format).arg(x).arg(y).arg(color.red()).arg(color.green()).arg(color.blue());
    const auto summary = QStringList(previewSamples_.values()).join("\n");
    for (auto label : {previewSampleLabel_, floatingSampleLabel_})
        if (label) label->setText(summary);
}
void Window::updatePreview() {
    if (busy_)
        return;
    QSize target;
    bool missingImage = false;
    for (auto view : {preview_, floatingPreview_, overviewPreview_, devicePreview_}) {
        if (!view || !view->isVisible() || view->window()->isMinimized())
            continue;
        target = target.expandedTo(view->pixelSize());
        missingImage |= view->imageSize().isEmpty();
    }
    if (target.isEmpty())
        return;
    // Share one conversion sized for the largest visible preview. A resize or
    // a newly opened view must also refresh when the source frame is unchanged.
    if (target != previewTarget_ || missingImage)
        previewSequence_ = 0;
    previewTarget_ = target;
    const auto image = backend_.preview(target, previewSequence_, &previewFrame_);
    if (!image.isNull()) {
        ++previewFrames_;
        preview_->setImage(image);
        if (overviewPreview_ && overviewPreview_->isVisible()) overviewPreview_->setImage(image);
        if (devicePreview_ && devicePreview_->isVisible()) devicePreview_->setImage(image);
        if (floatingPreview_)
            floatingPreview_->setImage(image);
        if (previewSamplePosition_ && previewFrame_ && !previewSamples_.contains(previewSampleSource()))
            samplePreview(*previewSamplePosition_, false);
    }
}
QPushButton *Window::manualScreenshotButton(const QString &objectName, QWidget *parent) {
    auto *button = new QPushButton("截图", parent);
    button->setObjectName(objectName);
    classic::setFluentIcon(button, "Zoom");
    button->setToolTip("保存当前采集画面的原始分辨率 PNG");
    connect(button, &QPushButton::clicked, this, [this, button] {
        QString message;
        try {
            if (busy_)
                fail("设备正在连接或断开，请稍候再截图。");
            const auto frame = backend_.latestFrame();
            if (!frame)
                fail("还没有采集画面，请先连接设备。");
            const auto folder = data_ + "/screenshots/manual";
            if (!QDir().mkpath(folder))
                fail("无法创建截图目录。");
            const auto base = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
            auto filename = base + ".png";
            for (int suffix = 1; QFile::exists(folder + '/' + filename); ++suffix)
                filename = base + '-' + QString::number(suffix) + ".png";
            const auto path = folder + '/' + filename;
            QSaveFile output(path);
            if (!output.open(QIODevice::WriteOnly) || !frameImage(*frame).save(&output, "PNG") || !output.commit())
                fail("截图保存失败。");
            log("截图已保存：" + path);
            message = "截图已保存 · " + filename;
        } catch (const std::exception &e) {
            message = errorText(e);
            log(message);
        }
        QToolTip::showText(button->mapToGlobal(QPoint(0, button->height())), message, button);
    });
    return button;
}
void Window::savePreviewPreferences() {
    try {
        QJsonObject preferences;
        if (QFile::exists(data_ + "/native-preview.json"))
            preferences = readJson(data_ + "/native-preview.json");
        preferences["fps"] = previewFps_;
        preferences["height"] = previewHeight_;
        preferences["topmost"] = previewOnTop_;
        preferences["recognition_overlay"] = previewRecognition_;
        writeJson(data_ + "/native-preview.json", preferences);
    } catch (const std::exception &e) {
        log(errorText(e));
    }
}
QWidget *Window::buildClassicPreview() {
    try {
        if (QFile::exists(data_ + "/native-preview.json")) {
            const auto prefs = readJson(data_ + "/native-preview.json");
            previewFps_ = prefs["fps"].toInt(60);
            previewHeight_ = prefs["height"].toInt(405);
            previewOnTop_ = prefs["topmost"].toBool();
            previewRecognition_ = prefs["recognition_overlay"].toBool();
        }
    } catch (...) {
    }
    auto card = new QFrame;
    card->setObjectName("classicCard");
    auto layout = new QVBoxLayout(card);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(8);
    layout->addWidget(new QLabel("03  画面预览与停止"));
    auto hint = new QLabel("修改采集卡或盒子参数后，点击上方“应用配置”即可生效，无需重启软件。");
    hint->setObjectName("caption");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto actions = new QHBoxLayout;
    auto show = new QPushButton("开启画面预览");
    show->setObjectName("previewToggle");
    show->setCheckable(true);
    classic::setFluentIcon(show, "View");
    actions->addWidget(show);
    auto floating = new QPushButton("独立预览窗口");
    floating->setObjectName("floatingPreviewToggle");
    classic::setFluentIcon(floating, "Link");
    actions->addWidget(floating);
    actions->addWidget(manualScreenshotButton("pagePreviewScreenshot", card));
    auto top = new QCheckBox("独立窗口始终置顶");
    top->setObjectName("previewTopmost");
    top->setChecked(previewOnTop_);
    auto recognition = new QCheckBox("显示识别监控");
    recognition->setObjectName("previewRecognitionToggle");
    recognition->setChecked(previewRecognition_);
    connect(floating, &QPushButton::clicked, this, [this, recognition, top] {
        if (!floating_) {
            floating_ = new QWidget(nullptr, Qt::Window);
            floating_->setWindowTitle(product::displayName + " · 画面预览");
            auto content = new QVBoxLayout(floating_);
            content->setContentsMargins(2, 2, 2, 2);
            floatingPreview_ = new Preview;
            floatingPreview_->setObjectName("floatingPreview");
            content->addWidget(floatingPreview_);
            floatingSampleLabel_ = new QLabel(previewSampleLabel_->text());
            floatingSampleLabel_->setWordWrap(true);
            floatingSampleLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
            content->addWidget(floatingSampleLabel_);
            auto monitor = new QCheckBox("显示识别监控", floating_);
            monitor->setChecked(recognition->isChecked());
            connect(monitor, &QCheckBox::toggled, recognition, &QCheckBox::setChecked);
            connect(recognition, &QCheckBox::toggled, monitor, &QCheckBox::setChecked);
            auto controls = new QHBoxLayout;
            controls->addWidget(manualScreenshotButton("floatingPreviewScreenshot", floating_));
            auto floatingTop = new QCheckBox("始终置顶", floating_);
            floatingTop->setObjectName("floatingPreviewTopmost");
            floatingTop->setChecked(top->isChecked());
            connect(floatingTop, &QCheckBox::toggled, top, &QCheckBox::setChecked);
            connect(top, &QCheckBox::toggled, floatingTop, &QCheckBox::setChecked);
            controls->addWidget(floatingTop);
            controls->addWidget(monitor);
            controls->addStretch();
            content->addLayout(controls);
            connect(floatingPreview_, &Preview::sampleRequested, this, [this](QPointF position) { samplePreview(position, true); });
            floating_->resize(960, 560);
            floating_->setWindowFlag(Qt::WindowStaysOnTopHint, previewOnTop_);
        }
        refreshPreviewRecognition();
        floating_->show();
        floating_->raise();
    });
    actions->addStretch();
    auto stop = new QPushButton("紧急停止键鼠");
    classic::setFluentIcon(stop, "Cancel");
    stop->setToolTip("紧急暂停当前任务与全部实时触发并释放按键，采集预览保持连接。");
    connect(stop, &QPushButton::clicked, this, [this] { pause(); });
    actions->addWidget(stop);
    layout->addLayout(actions);
    auto columns = new QHBoxLayout;
    columns->setSpacing(14);
    const auto column = [&](QString text, QWidget *control) {
        auto box = new QVBoxLayout;
        auto label = new QLabel(text);
        label->setObjectName("caption");
        box->addWidget(label);
        box->addWidget(control);
        columns->addLayout(box, 1);
    };
    auto fps = new classic::ComboBox;
    for (int value : {30, 60, 120, 144, 165, 240, 0})
        fps->addItem(value ? QString::number(value) : "无限制", value);
    fps->setCurrentIndex(std::max(0, fps->findData(previewFps_)));
    previewFps_ = fps->currentData().toInt();
    previewTimer_.setInterval(previewFps_ ? std::max(1, int(1000.0 / previewFps_)) : 1);
    column("预览帧率（FPS）", fps);
    auto size = new classic::ComboBox;
    for (auto entry : {qMakePair(QString("小 · 高 270"), 270), qMakePair(QString("中 · 高 405"), 405),
                       qMakePair(QString("大 · 高 540"), 540), qMakePair(QString("特大 · 高 720"), 720)})
        size->addItem(entry.first, entry.second);
    size->setCurrentIndex(std::max(0, size->findData(previewHeight_)));
    previewHeight_ = size->currentData().toInt();
    column("页面预览大小", size);
    column("窗口显示", top);
    layout->addLayout(columns);
    layout->addWidget(recognition);
    connect(recognition, &QCheckBox::toggled, this, [this](bool enabled) {
        setPreviewRecognition(enabled);
        savePreviewPreferences();
    });
    auto explanation = new QLabel("按窗口大小和屏幕缩放显示清晰画面，最高保留采集原始分辨率。预览帧率独立设置，独立窗口可缩放、置顶。");
    explanation->setObjectName("caption");
    explanation->setWordWrap(true);
    layout->addWidget(explanation);
    preview_ = new Preview;
    preview_->setObjectName("embeddedPreview");
    preview_->setFixedHeight(previewHeight_);
    layout->addWidget(preview_);
    preview_->hide();
    previewRate_ = new QLabel("预览等待画面");
    previewRate_->setObjectName("caption");
    layout->addWidget(previewRate_);
    previewRate_->hide();
    previewSampleLabel_ = new QLabel(sampleHint);
    previewSampleLabel_->setObjectName("previewRgbSample");
    previewSampleLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    previewSampleLabel_->setWordWrap(true);
    layout->addWidget(previewSampleLabel_);
    previewSampleLabel_->hide();
    connect(preview_, &Preview::sampleRequested, this, [this](QPointF position) { samplePreview(position, true); });
    connect(show, &QPushButton::toggled, this, [this, show](bool on) {
        preview_->setVisible(on);
        previewRate_->setVisible(on);
        previewSampleLabel_->setVisible(on);
        show->setText(on ? "关闭画面预览" : "开启画面预览");
    });
    connect(fps, &QComboBox::activated, this, [this, fps] {
        previewFps_ = fps->currentData().toInt();
        previewTimer_.setInterval(previewFps_ ? std::max(1, int(1000.0 / previewFps_)) : 1);
        savePreviewPreferences();
    });
    connect(size, &QComboBox::activated, this, [this, size] {
        previewHeight_ = size->currentData().toInt();
        preview_->setFixedHeight(previewHeight_);
        savePreviewPreferences();
    });
    connect(top, &QCheckBox::toggled, this, [this](bool on) {
        previewOnTop_ = on;
        if (floating_) {
            const bool visible = floating_->isVisible();
            const auto geometry = floating_->geometry();
            const auto state = floating_->windowState();
            floating_->setWindowFlag(Qt::WindowStaysOnTopHint, on);
            floating_->setGeometry(geometry);
            floating_->setWindowState(state);
            if (visible) floating_->show();
        }
        savePreviewPreferences();
    });
    refreshPreviewRecognition();
    return card;
}
} // namespace okww
