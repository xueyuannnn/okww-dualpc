#include "window.hpp"
#include "review_boundary.hpp"
#ifdef OKWW_NATIVE_ONLY
#include "runtime/workshop.hpp"
#include <array>
#include <QDesktopServices>
#include <QUrlQuery>
namespace okww {
namespace {
class PartyPortrait final : public QWidget {
    QPixmap image_;
    QString name_;
  public:
    explicit PartyPortrait(QWidget *parent = nullptr) : QWidget(parent) { setFixedSize(72, 96); }
    void setMember(const QString &root, const QString &id, const QString &name) {
        image_ = classic::characterPortrait(root, id);
        name_ = name;
        setAccessibleName(name);
        setToolTip(image_.isNull() ? name + " · 暂无头像" : name);
        update();
    }
  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        classic::paintPortrait(painter, QRectF(0, 0, 72, 72), image_, name_, palette());
        auto font = painter.font(); font.setPixelSize(12); painter.setFont(font);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRect(0, 78, 72, 18), Qt::AlignCenter,
            QFontMetrics(font).elidedText(name_, Qt::ElideRight, 72));
    }
};
class WorkshopDelegate final : public QStyledItemDelegate {
    QString root_;
  public:
    WorkshopDelegate(QString root, QObject *parent) : QStyledItemDelegate(parent), root_(std::move(root)) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {530, 106}; }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const auto entry = index.data(Qt::UserRole + 1).toJsonObject();
        const auto roles = entry["team"].toString().split(',', Qt::SkipEmptyParts);
        const auto names = entry["team_display"].toString().split(" / ");
        const bool dark = qApp->palette().color(QPalette::Window).lightness() < 128;
        const QColor accent(dark ? "#8caeff" : "#3269e8");
        p->save(); p->setRenderHint(QPainter::Antialiasing);
        const QRect rect = option.rect.adjusted(3, 4, -3, -4);
        auto fill = qApp->palette().color(QPalette::Base);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        if (selected || option.state.testFlag(QStyle::State_MouseOver)) {
            const double amount = selected ? .06 : .025;
            fill.setRgbF(fill.redF()*(1-amount)+accent.redF()*amount,
                         fill.greenF()*(1-amount)+accent.greenF()*amount,
                         fill.blueF()*(1-amount)+accent.blueF()*amount);
        }
        QColor border = selected ? accent : option.palette.color(QPalette::Mid);
        border.setAlpha(selected ? 160 : 30);
        p->setPen(QPen(border, 1)); p->setBrush(fill); p->drawRoundedRect(rect, 10, 10);
        for (int i = 0; i < std::min(3, int(roles.size())); ++i) {
            const QRectF imageRect(rect.left() + 14 + i * 52, rect.top() + 24, 46, 46);
            const auto name = i < names.size() ? names[i] : roles[i].trimmed();
            classic::paintPortrait(*p, imageRect, classic::characterPortrait(root_, roles[i]), name, option.palette);
        }
        const int left = rect.left() + 184, width = std::max(0, rect.right() - left - 16);
        const auto description = entry["description_display"].toString(entry["description"].toString());
        auto title = description.section('\n', 0, 0).trimmed();
        if (title.isEmpty() || title.startsWith("作者暂未")) title = entry["name_display"].toString();
        auto headline = option.font; headline.setPixelSize(13); headline.setWeight(QFont::DemiBold);
        p->setFont(headline); p->setPen(option.palette.color(QPalette::Text));
        const auto party = entry["team_display"].toString().replace(" / ", " · ");
        p->drawText(QRect(left, rect.top()+13, width, 22), Qt::AlignVCenter,
                    QFontMetrics(headline).elidedText(party, Qt::ElideRight, width));
        auto body = option.font; body.setPixelSize(12); p->setFont(body);
        QColor muted = option.palette.color(QPalette::Text); muted.setAlpha(170); p->setPen(muted);
        p->drawText(QRect(left, rect.top()+38, width, 19), Qt::AlignVCenter,
                    QFontMetrics(body).elidedText(title, Qt::ElideRight, width));
        const bool compatible = entry["compatible"].toBool(true);
        const QString state = !compatible ? "待适配" : entry["downloaded"].toBool() ? "已缓存" : "待下载";
        const auto statusColor = compatible ? accent : QColor(dark ? "#dfb16d" : "#8e642b");
        QRect pill(rect.right()-72, rect.top()+67, 58, 20);
        QColor tint = statusColor; tint.setAlpha(20);
        p->setPen(Qt::NoPen); p->setBrush(tint); p->drawRoundedRect(pill, 6, 6);
        p->setPen(statusColor); p->drawText(pill, Qt::AlignCenter, state);
        const auto meta = entry["author"].toString() + "  ·  v" + entry["version"].toString();
        p->setPen(muted);
        p->drawText(QRect(left, rect.top()+67, std::max(0,width-70), 20), Qt::AlignVCenter,
                    QFontMetrics(body).elidedText(meta, Qt::ElideRight, std::max(0,width-70)));
        p->restore();
    }
};
} // namespace
QString Window::workshopActivityText(const QJsonObject &activity) const {
    if (!activity["busy"].toBool())
        return activity["error"].toString().isEmpty() ? activity["message"].toString() :
            "刷新未完成：" + activity["error"].toString();
    auto text = activity["message"].toString();
    if (activity["total"].toInt() > 0)
        text += QString("  %1 / %2 · 已缓存 %3 · 失败 %4")
            .arg(activity["completed"].toInt()).arg(activity["total"].toInt())
            .arg(activity["downloaded"].toInt()).arg(activity["failed"].toInt());
    text += QString("  · 已用时 %1 秒").arg(activity["elapsed_seconds"].toInt());
    if (activity["elapsed_seconds"].toInt() >= 15)
        text += "\n首次下载取决于网络，可关闭此窗口，后台会继续刷新；已缓存方案可以查看。";
    return text;
}
void Window::notifyWorkshopActivity() {
    QJsonObject activity;
    try {
        const auto path = data_ + "/workshop-library/sync-status.json";
        if (QFile::exists(path)) {
            auto status = readJson(path);
            if (status["operation_id"] == workshopOperation_)
                activity = status;
        }
    } catch (const std::exception &) { // A temporary status read must not interrupt synchronization.
    }
    activity["busy"] = true;
    activity["elapsed_seconds"] = int(workshopElapsed_.elapsed() / 1000);
    if (activity["message"].toString().isEmpty())
        activity["message"] = "正在准备工坊刷新…";
    workshopActivity_ = activity;
    emit workshopActivityChanged(activity);
}
void Window::workshopRequest(QJsonObject request, std::function<void(QJsonObject)> done) {
    const bool readOnly = request["op"] == "library";
    if (workshopBusy_ && !readOnly) {
        done({{"_error", "工坊正在同步，请稍候再试。"}});
        return;
    }
    if (!readOnly) {
        workshopBusy_ = true;
        workshopOperation_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
        request["operation_id"] = workshopOperation_;
        workshopElapsed_.restart();
        disconnect(&workshopProgressTimer_, nullptr, this, nullptr);
        connect(&workshopProgressTimer_, &QTimer::timeout, this, &Window::notifyWorkshopActivity);
        workshopProgressTimer_.start(500);
        notifyWorkshopActivity();
    }
    auto watcher = new QFutureWatcher<QJsonObject>(this);
    const auto revision = workshopRevision_;
    connect(watcher, &QFutureWatcher<QJsonObject>::finished, this, [this, watcher, done, readOnly, revision] {
        auto result = watcher->result();
        if (readOnly && revision != workshopRevision_ && !workshopCatalog_.isEmpty())
            result = workshopCatalog_;
        watcher->deleteLater();
        if (!readOnly) {
            workshopBusy_ = false;
            workshopProgressTimer_.stop();
            ++workshopRevision_;
            const auto error = result.value("_error").toString(result.value("error").toString());
            QString message = "工坊操作已完成";
            if (!error.isEmpty())
                message = "工坊刷新未完成";
            else if (result.contains("entries"))
                message = QString("工坊已更新 · 已缓存 %1 / %2 份")
                    .arg(result["downloaded"].toInt()).arg(result["total"].toInt());
            workshopActivity_ = {{"busy", false}, {"error", error},
                {"message", message},
                {"elapsed_seconds", int(workshopElapsed_.elapsed()/1000)}};
            emit workshopActivityChanged(workshopActivity_);
            if (!error.isEmpty()) log("角色工坊：" + error);
        }
        if (result.contains("entries")) {
            workshopCatalog_ = result;
            emit workshopCatalogUpdated(result);
        }
        done(result);
    });
    watcher->setFuture(QtConcurrent::run([root = root_, data = data_, request] {
        try {
            return runtime::workshopManage(root, data, request);
        } catch (const std::exception &error) {
            return QJsonObject{{"_error", errorText(error)}};
        }
    }));
}
void Window::updateWorkshop(bool startup) {
    if (closing_ || workshopBusy_ || property("workshopImportPending").toBool())
        return;
    try {
        const auto settingsPath = data_ + "/workshop-library/settings.json";
        const auto settings = QFile::exists(settingsPath) ? readJson(settingsPath) : QJsonObject{};
        if (!settings["auto_update"].toBool(true))
            return;
        const auto indexPath = data_ + "/workshop-library/index.json";
        const auto index = QFile::exists(indexPath) ? readJson(indexPath) : QJsonObject{};
        const auto hours = std::clamp(settings["interval_hours"].toInt(24), 1, 720);
        const auto wait = index["error"].toString().isEmpty() ? hours * 3600. : 300.;
        if (!startup && QDateTime::currentSecsSinceEpoch() - index["attempted_at"].toDouble() < wait)
            return;
    } catch (const std::exception &error) {
        log("角色工坊设置读取失败：" + errorText(error));
        workshopActivity_ = {{"busy", false}, {"error", "工坊设置读取失败：" + errorText(error)}};
        emit workshopActivityChanged(workshopActivity_);
        return;
    }
    if(startup)log("启动资源更新 · 正在检查工坊");
    workshopRequest({{"op", "library_refresh"}, {"due", !startup}}, [this](auto result) {
        const auto error = result.value("_error").toString(result.value("error").toString());
        if (!error.isEmpty())
            log("角色工坊：" + error);
        else if (result["auto_update"].toBool())
            log(QString("角色工坊：本地 %1 / %2 份代码，可在“角色代码 → 工坊”选择导入。")
                    .arg(result["downloaded"].toInt())
                    .arg(result["total"].toInt()));
    });
}
// The hub and the detailed workshop use exactly the same import path. The
// immutable entry ID, not the row number, survives filtering and cache updates.
void Window::importWorkshopEntry(const QJsonObject &entry, QWidget *owner,
                                 std::function<void(const QString &)> progress,
                                 std::function<void(bool, const QString &)> finished) {
    QPointer<QWidget> guard(owner);
    if (!guard) return;
    if (review::blockedAction("workshopImport")) {
        finished(false, "离线验收不导入工坊代码。");
        return;
    }
    if (property("workshopImportPending").toBool()) {
        finished(false, "正在处理另一个工坊方案，请稍候。");
        return;
    }
    setProperty("workshopImportPending", true);
    const auto finish = [this, guard, finished](bool ok, const QString &message) {
        setProperty("workshopImportPending", false);
        if (guard && !closing_) finished(ok, message);
    };
    const auto failImport = [this, guard, finish](const QString &message) {
        log("工坊导入失败：" + message);
        finish(false, "导入失败：" + message);
        if (guard && guard->isVisible() && !closing_)
            QMessageBox::warning(guard, "队伍未导入", message.toHtmlEscaped());
    };
    const auto available = [this, guard, finish, failImport] {
        if (!guard || !guard->isVisible() || closing_) {
            finish(false, "已取消导入，当前队伍未改变。");
            return false;
        }
        if (workshopBusy_ || teamOperation_ || busy_) {
            failImport("工坊或队伍正在处理中，请稍候再试。");
            return false;
        }
        if (automation_ || pendingStart_ || taskQueue_.running() || !taskQueue_.activeId().isEmpty()
            || taskQueue_.waitingForIdle() || !nativeEngine_ || !nativeEngine_->idle()) {
            failImport("请先暂停任务队列、自动任务和实时触发，再导入工坊版本；设备连接可以保持。");
            return false;
        }
        return true;
    };
    if (!available()) return;
    const auto id = entry["id"].toString();
    if (id.trimmed().isEmpty()) {
        failImport("请先选择一个工坊方案。");
        return;
    }
    if (!entry["compatible"].toBool(true) || !entry["unsupported_members"].toArray().isEmpty()) {
        failImport("该方案含暂未适配的角色，不能导入。");
        return;
    }
    if (!settleCodeEdits()) {
        finish(false, "未导入，请先处理未保存的队伍代码。");
        return;
    }
    if (!available()) return;
    progress("正在校验所选工坊包，请稍候…");
    workshopRequest({{"op", "library_select"}, {"entry", id}},
                    [this, guard, entry, progress, finish, failImport, available](QJsonObject result) {
        if (!available()) return;
        if (result.contains("_error")) {
            failImport(result["_error"].toString());
            return;
        }
        const auto manifest = result["manifest"].toObject();
        const auto path = result["path"].toString();
        const auto version = manifest["version"].toString();
        if (manifest["team"].toString().trimmed().isEmpty() || path.isEmpty() || version.trimmed().isEmpty()) {
            failImport("工坊包未返回完整队伍信息，请重新刷新后重试。");
            return;
        }
        const auto expected = entry["version"].toString().trimmed();
        if (!expected.isEmpty() && version.trimmed() != expected) {
            failImport("校验得到的版本与所选方案不同，请刷新工坊后重新选择。");
            return;
        }
        const auto revision = workshopRevision_;
        const auto text = QString("%1\n%2\n作者：%3 · 版本：%4\n\n导入并启用此工坊代码？相同队伍原有代码会保存一份备份。"
                                  "\n请仅导入可信作者的 Python 代码。")
                              .arg(result["team_display"].toString(manifest["team"].toString()),
                                   manifest["name"].toString(), manifest["author"].toString(), version);
        QMessageBox question(QMessageBox::Question, "导入工坊队伍", QString{},
                             QMessageBox::Yes | QMessageBox::No, guard);
        question.setTextFormat(Qt::PlainText);
        question.setText(text);
        question.setDefaultButton(QMessageBox::No);
        if (question.exec() != QMessageBox::Yes) {
            finish(false, "已取消导入，当前队伍未改变。");
            return;
        }
        // No update, task start or code edit that happened while the
        // confirmation was open may be silently overwritten.
        if (!available()) return;
        if (revision != workshopRevision_ || (code_ && code_->document()->isModified())) {
            failImport("工坊或本地代码已改变，请核对后重新导入。");
            return;
        }
        progress("正在导入并校验队伍代码，请稍候…");
        importTeamArchive(path, [this, finish](QJsonObject) {
            finish(true, "队伍已导入并启用，当前使用此版本的 Python 工坊代码。");
            if (!closing_)
                workshopRequest({{"op", "library"}}, [](QJsonObject) {});
        }, failImport);
    });
}
void Window::openWorkshop() {
    if (!settleCodeEdits())
        return;
    QDialog dialog(this);
    dialog.setObjectName("workshopDialog");
    auto layout = classic::dialogLayout(dialog, "角色代码工坊",
        "选择队伍  →  阅读方案与适用条件  →  导入使用", {1220, 820});
    QPointer<QDialog> guard(&dialog);
    auto statusCard = new QFrame;
    statusCard->setObjectName("card");
    auto statusLayout = new QVBoxLayout(statusCard);
    statusLayout->setContentsMargins(16, 12, 16, 12);
    auto statusRow = new QHBoxLayout;
    auto statusTitle = new QLabel("正在读取工坊…");
    statusTitle->setObjectName("workshopSyncTitle");
    auto statusFont = statusTitle->font(); statusFont.setBold(true); statusFont.setPixelSize(15);
    statusTitle->setFont(statusFont);
    auto guide = new QPushButton("立即刷新");
    guide->setEnabled(false);
    guide->setObjectName("workshopRefreshGuide");
    guide->setProperty("primary", true);
    statusRow->addWidget(statusTitle, 1);
    statusRow->addWidget(guide);
    statusLayout->addLayout(statusRow);
    auto hint = new QLabel("首次使用会自动联网刷新，已缓存方案可离线查看。");
    hint->setObjectName("workshopStatus");
    hint->setTextFormat(Qt::PlainText);
    hint->setWordWrap(true);
    hint->setTextInteractionFlags(Qt::TextSelectableByMouse);
    hint->setMaximumHeight(100);
    statusLayout->addWidget(hint);
    auto progress = new QProgressBar;
    progress->setObjectName("workshopSyncProgress");
    progress->setRange(0, 0);
    progress->setVisible(workshopBusy_);
    statusLayout->addWidget(progress);
    layout->addWidget(statusCard);
    auto settings = new classic::ExpandCard("联网与更新设置", "自动同步新的方案，已导入队伍保持当前版本");
    settings->setHeaderIcon("Sync");
    auto settingsLayout = new QVBoxLayout(settings->body());
    settingsLayout->setContentsMargins(18, 4, 18, 18);
    auto source = new QLineEdit;
    source->setObjectName("workshopSource");
    source->setPlaceholderText("原工坊 GitHub 仓库或 teams.json 地址");
    auto form = new QFormLayout;
    form->addRow("工坊源", source);
    settingsLayout->addLayout(form);
    auto options = new QHBoxLayout;
    auto automatic = new QCheckBox("联网自动同步");
    automatic->setObjectName("workshopAutomatic");
    auto save = new QPushButton("保存设置");
    save->setObjectName("workshopSave");
    auto refresh = new QPushButton("检查并同步");
    refresh->setObjectName("workshopRefresh");
    auto download = new QPushButton("重试未完成");
    download->setObjectName("workshopDownload");
    options->addWidget(automatic);
    auto interval = new QSpinBox;
    interval->setObjectName("workshopInterval");
    interval->setRange(1, 720);
    interval->setValue(24);
    interval->setSuffix(" 小时");
    interval->setToolTip("自动检查并下载工坊更新的间隔，1 至 720 小时；也可随时手动同步。");
    options->addWidget(new QLabel("周期"));
    options->addWidget(classic::sliderEditor(interval));
    options->addStretch();
    settings->actions->addWidget(refresh);
    settingsLayout->addLayout(options);
    auto settingActions = new QHBoxLayout;
    settingActions->addStretch();
    settingActions->addWidget(download);
    settingActions->addWidget(save);
    settingsLayout->addLayout(settingActions);
    layout->addWidget(settings);
    auto searchBar = new QHBoxLayout;
    auto search = new QLineEdit;
    search->setObjectName("workshopSearch");
    search->setPlaceholderText("搜索角色、队伍或作者…");
    search->setClearButtonEnabled(true);
    auto searchIcon = search->addAction(classic::fluentIcon("Search", palette().color(QPalette::Window).lightness() < 128), QLineEdit::LeadingPosition);
    searchIcon->setProperty("fluentIcon", "Search");
    searchBar->addWidget(search, 1);
    auto filter = new classic::ComboBox;
    filter->setObjectName("workshopFilter");
    filter->addItems({"全部方案", "已缓存方案", "当前可导入", "角色待适配"});
    searchBar->addWidget(filter);
    auto count = new QLabel;
    count->setObjectName("caption");
    searchBar->addWidget(count);
    layout->addLayout(searchBar);
    auto split = new QSplitter;
    split->setObjectName("workshopLibrarySplit");
    split->setHandleWidth(12);
    split->setStyleSheet("QSplitter#workshopLibrarySplit::handle:horizontal { width:12px; background:transparent; }");
    split->setChildrenCollapsible(false);
    auto table = new QTableWidget(0, 5);
    table->setObjectName("workshopTable");
    table->setHorizontalHeaderLabels({"队伍 / 方案", "作者", "版本", "状态", "说明"});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->hide();
    for (int column : {1, 2, 3})
        table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    for (int column = 1; column < 5; ++column) table->setColumnHidden(column, true);
    table->setShowGrid(false);
    table->setWordWrap(false);
    table->verticalHeader()->setDefaultSectionSize(106);
    table->setItemDelegateForColumn(0, new WorkshopDelegate(root_, table));
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setMouseTracking(true);
    table->setMinimumWidth(480);
    split->addWidget(table);
    auto detailCard = new QFrame;
    detailCard->setObjectName("classicCard");
    detailCard->setMinimumWidth(280);
    auto detailLayout = new QVBoxLayout(detailCard);
    detailLayout->setSizeConstraint(QLayout::SetMinAndMaxSize);
    detailLayout->setContentsMargins(20, 20, 20, 18);
    detailLayout->setSpacing(16);
    auto stage = new QLabel("方案预览");
    stage->setObjectName("caption");
    detailLayout->addWidget(stage);
    auto portraitsRow = new QHBoxLayout;
    portraitsRow->setSpacing(12);
    std::array<PartyPortrait *, 3> portraits;
    for (int slot = 0; slot < 3; ++slot) {
        portraits[slot] = new PartyPortrait;
        portraits[slot]->setObjectName("workshopPortrait-" + QString::number(slot));
        portraitsRow->addWidget(portraits[slot]);
    }
    portraitsRow->addStretch();
    auto detailTitle = new QLabel("先选择左侧方案");
    detailTitle->setObjectName("detailTitle");
    detailTitle->setWordWrap(true);
    detailTitle->setMaximumHeight(84);
    detailLayout->addWidget(detailTitle);
    detailLayout->addLayout(portraitsRow);
    auto detailMeta = new QLabel;
    detailMeta->setObjectName("workshopMeta");
    detailMeta->setProperty("caption", true);
    detailMeta->setWordWrap(true);
    detailLayout->addWidget(detailMeta);
    auto compatibility = new QWidget;
    compatibility->setObjectName("workshopCompatibility");
    auto compatibilityLayout = new QVBoxLayout(compatibility);
    compatibilityLayout->setContentsMargins(0, 0, 0, 0);
    compatibilityLayout->setSpacing(8);
    auto compatibilityHint = new QLabel("此方案所需的角色尚未适配，可提醒软件作者更新。\n反馈邮箱：" + product::supportEmail);
    compatibilityHint->setObjectName("workshopCompatibilityHint");
    compatibilityHint->setWordWrap(true);
    compatibilityHint->setProperty("caption", true);
    compatibilityLayout->addWidget(compatibilityHint);
    auto feedbackActions = new QHBoxLayout;
    auto feedback = new QPushButton("提醒作者更新");
    feedback->setObjectName("workshopFeedback");
    feedback->setProperty("primary", true);
    feedback->setToolTip("打开邮件客户端，预填邮箱和当前方案信息；查看并确认后发送。");
    classic::setFluentIcon(feedback, "Send", true);
    auto copyFeedback = new QPushButton("复制反馈信息");
    copyFeedback->setObjectName("workshopCopyFeedback");
    classic::setFluentIcon(copyFeedback, "Copy");
    feedbackActions->addWidget(feedback);
    feedbackActions->addWidget(copyFeedback);
    feedbackActions->addStretch();
    compatibilityLayout->addLayout(feedbackActions);
    compatibility->hide();
    detailLayout->addWidget(compatibility);
    auto detail = new QTextBrowser;
    detail->setObjectName("workshopDetails");
    detail->setOpenExternalLinks(false);
    detail->setProperty("readingPanel", true);
    detail->setPlaceholderText("选择左侧方案，查看适用场景、角色要求和完整说明。");
    detail->setMinimumHeight(140);
    detailLayout->addWidget(detail, 1);
    auto previewScroll = new QScrollArea;
    previewScroll->setObjectName("workshopPreviewScroll");
    previewScroll->setFrameShape(QFrame::NoFrame);
    previewScroll->setWidgetResizable(true);
    previewScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    previewScroll->setMinimumWidth(300);
    previewScroll->setWidget(detailCard);
    split->addWidget(previewScroll);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    layout->addWidget(split, 1);
    auto bottom = new QHBoxLayout;
    auto importButton = new QPushButton("导入选中版本");
    importButton->setObjectName("workshopImport");
    importButton->setProperty("primary", true);
    classic::setFluentIcon(importButton, "Download", true);
    auto close = new QPushButton("关闭");
    auto notice = new QLabel("已缓存方案可离线导入 · 原始署名与代码保留");
    notice->setObjectName("workshopImportStatus");
    notice->setWordWrap(true);
    notice->setTextFormat(Qt::PlainText);
    notice->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bottom->addWidget(notice, 1);
    bottom->addWidget(importButton);
    bottom->addWidget(close);
    layout->addLayout(bottom);
    auto current = std::make_shared<QJsonObject>();
    auto importing = std::make_shared<bool>(false);
    auto feedbackEntry = std::make_shared<QJsonObject>();
    const auto describe = [this, root = root_, current, table, detail, detailTitle, detailMeta, portraits, importButton,
                           compatibility, feedbackEntry, importing] {
        *feedbackEntry = QJsonObject{};
        compatibility->hide();
        const auto selected = table->item(table->currentRow(), 0);
        if (!selected) {
            detail->clear();
            detailTitle->setText("没有符合条件的方案");
            detailMeta->setText("换个角色名或调整筛选条件试试。");
            for (auto portrait : portraits) portrait->hide();
            importButton->setEnabled(false);
            return;
        }
        for (auto value : (*current)["entries"].toArray()) {
            const auto entry = value.toObject();
            if (entry["id"] != selected->data(Qt::UserRole).toString())
                continue;
            const auto text = [](QString value) { return value.toHtmlEscaped().replace('\n', "<br>"); };
            const auto status = entry["compatible"].toBool(true) ? "可导入" : "角色待适配";
            const auto roles = entry["team"].toString().split(',', Qt::SkipEmptyParts);
            const auto names = entry["team_display"].toString().split(" / ");
            for (int slot = 0; slot < 3; ++slot) {
                portraits[slot]->setVisible(slot < roles.size());
                if (slot < roles.size()) portraits[slot]->setMember(root, roles[slot], slot < names.size() ? names[slot] : roles[slot]);
            }
            auto description = entry["description_display"].toString(entry["description"].toString());
            if (!entry["error"].toString().isEmpty())
                description += "\n\n下载未完成：" + entry["error"].toString();
            auto title = description.section('\n', 0, 0).trimmed();
            if (title.isEmpty() || title.startsWith("作者暂未")) title = entry["name_display"].toString(entry["name"].toString());
            detailTitle->setText(entry["team_display"].toString().replace(" / ", " · "));
            detailTitle->setToolTip(entry["team_display"].toString());
            detailMeta->setText(QString("作者：%1  ·  v%2  ·  %3").arg(entry["author"].toString(), entry["version"].toString(), status));
            detail->setHtml(QString("<p style='line-height:155%;margin:0'>%1</p>").arg(text(description)));
            importButton->setEnabled(entry["compatible"].toBool(true) && !workshopBusy_ && !*importing && !teamOperation_);
            if (!entry["compatible"].toBool(true)) {
                *feedbackEntry = entry;
                compatibility->show();
            }
            break;
        }
    };
    auto render = [guard, current, table, search, filter, count, describe] {
        if (!guard)
            return;
        const auto selected = table->item(table->currentRow(), 0);
        const auto previous = selected ? selected->data(Qt::UserRole).toString() : QString{};
        QSignalBlocker blocker(table);
        table->setRowCount(0);
        int selectedRow = -1;
        for (auto value : (*current)["entries"].toArray()) {
            const auto entry = value.toObject();
            const auto description = entry["description_display"].toString(entry["description"].toString());
            const QStringList fields{entry["team_display"].toString(entry["team"].toString()) + "\n" + description.section('\n', 0, 0),
                                     entry["author"].toString(), entry["version"].toString(),
                                     !entry["compatible"].toBool(true) ? "待适配" : entry["downloaded"].toBool() ? "已缓存" : "待下载",
                                     description};
            if (!(fields.join(' ') + entry["team"].toString() + entry["name"].toString()).contains(search->text(), Qt::CaseInsensitive))
                continue;
            if ((filter->currentIndex() == 1 && !entry["downloaded"].toBool()) ||
                (filter->currentIndex() == 2 && !entry["compatible"].toBool(true)) ||
                (filter->currentIndex() == 3 && entry["compatible"].toBool(true)))
                continue;
            const int row = table->rowCount();
            table->insertRow(row);
            if (entry["id"] == previous)
                selectedRow = row;
            for (int col = 0; col < fields.size(); ++col) {
                auto item = new QTableWidgetItem(fields[col]);
                item->setToolTip(fields[col] + '\n' + entry["error"].toString());
                item->setData(Qt::UserRole, entry["id"]);
                item->setData(Qt::UserRole + 1, entry);
                table->setItem(row, col, item);
            }
        }
        if (table->rowCount())
            table->selectRow(selectedRow < 0 ? 0 : selectedRow);
        count->setText(QString("%1 份方案").arg(table->rowCount()));
        describe();
    };
    auto activity = [this, guard, statusTitle, hint, progress, guide, refresh, download, save, source, automatic, interval, importButton, describe](QJsonObject state) {
        if (!guard) return;
        const bool busy = state["busy"].toBool();
        const QList<QWidget *> controls{guide, refresh, download, save, source, automatic, interval};
        for (auto control : controls)
            control->setEnabled(!busy);
        if (busy) importButton->setEnabled(false);
        else describe();
        progress->setVisible(busy);
        const int total = state["total"].toInt();
        progress->setRange(0, total);
        progress->setValue(state["completed"].toInt());
        statusTitle->setText(busy ? "正在刷新工坊" : state["error"].toString().isEmpty() ? "角色代码工坊" : "刷新未完成");
        guide->setText(busy ? "正在刷新…" : state["error"].toString().isEmpty() ? "立即刷新" : "重新刷新");
        if (busy || !state["error"].toString().isEmpty()) {
            hint->setText(workshopActivityText(state));
            hint->setToolTip(hint->text());
        }
    };
    auto show = [this, guard, current, render, source, automatic, interval, hint, statusTitle, guide, activity](QJsonObject result) {
        if (!guard)
            return;
        if (result.contains("_error")) {
            activity({{"error", result["_error"]}});
            return;
        }
        if (!workshopBusy_) activity({});
        *current = result;
        source->setText(result["source"].toString());
        automatic->setChecked(result["auto_update"].toBool());
        interval->setValue(result["interval_hours"].toInt(24));
        const auto rawTime = result["last_checked"].toString();
        auto checked = QDateTime::fromString(rawTime, Qt::ISODate);
        if (!checked.isValid()) checked = QDateTime::fromString(rawTime, "yyyy-MM-dd HH:mm:ss");
        const auto checkedText = checked.isValid() ? checked.toLocalTime().toString("M月d日 HH:mm") : "尚未成功检查";
        hint->setText(QString("已缓存 %1 / %2 份  ·  上次检查：%3")
                          .arg(result["downloaded"].toInt())
                          .arg(result["total"].toInt())
                          .arg(checkedText) + (result["error"].toString().isEmpty() ? "" : "\n" + result["error"].toString()));
        hint->setToolTip(hint->text());
        if (result["last_checked"].toString().isEmpty() && result["error"].toString().isEmpty()) {
            statusTitle->setText("首次使用 · 刷新工坊列表");
            hint->setText("尚未联网刷新。点击“立即刷新”获取队伍方案，下载后即可离线导入。\n开启“联网自动同步”后，每次启动软件会后台检查，运行中按设置周期更新。");
        } else {
            statusTitle->setText(result["error"].toString().isEmpty() ? "工坊方案已就绪" : "刷新未完成");
        }
        guide->setText(result["error"].toString().isEmpty() ? "立即刷新" : "重新刷新");
        render();
        if (workshopBusy_ || !workshopActivity_["error"].toString().isEmpty()) activity(workshopActivity_);
    };
    connect(this, &Window::workshopActivityChanged, &dialog, activity);
    connect(this, &Window::workshopCatalogUpdated, &dialog, show);
    if (workshopBusy_) activity(workshopActivity_);
    connect(search, &QLineEdit::textChanged, &dialog, [render] { render(); });
    connect(filter, &QComboBox::currentIndexChanged, &dialog, [render] { render(); });
    connect(table, &QTableWidget::itemSelectionChanged, &dialog, describe);
    auto copyRequest = [feedbackEntry, hint] {
        if (feedbackEntry->isEmpty())
            return;
        const auto url = classic::workshopFeedbackUrl(*feedbackEntry);
        const QUrlQuery query(url);
        QApplication::clipboard()->setText("收件人：" + product::supportEmail + "\n主题：" +
            query.queryItemValue("subject", QUrl::FullyDecoded) + "\n\n" + query.queryItemValue("body", QUrl::FullyDecoded));
        hint->setText("反馈信息已复制，可发送至 " + product::supportEmail + "。");
    };
    connect(copyFeedback, &QPushButton::clicked, &dialog, copyRequest);
    connect(feedback, &QPushButton::clicked, &dialog, [feedbackEntry, hint, copyRequest] {
        if (feedbackEntry->isEmpty())
            return;
        if (QDesktopServices::openUrl(classic::workshopFeedbackUrl(*feedbackEntry)))
            hint->setText("已请求打开邮件客户端，请查看并确认反馈内容后发送。");
        else {
            copyRequest();
            hint->setText("未能打开邮件客户端，反馈信息已复制，可手动发送至 " + product::supportEmail + "。");
        }
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(save, &QPushButton::clicked, &dialog, [this, source, automatic, interval, show] {
        workshopRequest({{"op", "library_settings"},
                         {"source", source->text()},
                         {"auto_update", automatic->isChecked()},
                         {"interval_hours", interval->value()}},
                        show);
    });
    connect(refresh, &QPushButton::clicked, &dialog, [this, guard, source, automatic, interval, hint, show] {
        hint->setText("正在同步原工坊索引和全部代码包，界面可以继续操作…");
        workshopRequest({{"op", "library_settings"},
                         {"source", source->text()},
                         {"auto_update", automatic->isChecked()},
                         {"interval_hours", interval->value()}},
                        [this, show](auto result) {
                            if (result.contains("_error"))
                                show(result);
                            else
                                workshopRequest({{"op", "library_refresh"}}, show);
                        });
    });
    connect(guide, &QPushButton::clicked, refresh, &QPushButton::click);
    connect(download, &QPushButton::clicked, &dialog, [this, hint, show] {
        hint->setText("正在下载代码包，完成后可离线选择…");
        workshopRequest({{"op", "library_download"}}, show);
    });
    connect(importButton, &QPushButton::clicked, &dialog,
            [this, guard, table, hint, notice, importButton, importing, describe] {
        if (*importing || !guard) return;
        const auto item = table->item(table->currentRow(), 0);
        if (!item) return;
        const auto entry = item->data(Qt::UserRole + 1).toJsonObject();
        *importing = true;
        importButton->setEnabled(false);
        importWorkshopEntry(entry, guard,
            [guard, notice](const QString &message) {
                if (guard) notice->setText(message);
            },
            [guard, importing, describe, notice, hint](bool, const QString &message) {
                *importing = false;
                if (!guard) return;
                notice->setText(message);
                hint->setText(message);
                describe();
            });
    });
    workshopRequest({{"op", "library"}}, show);
    dialog.exec();
}
} // namespace okww
#endif
