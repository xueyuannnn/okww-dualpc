#include "review_boundary.hpp"
#include "light_tone.hpp"
#include "aurora.hpp"
#include "nebula_content.hpp"
#include <QDesktopServices>
#include <QClipboard>
#include <roapi.h>
#include <winrt/Windows.UI.ViewManagement.h>
#ifdef OKWW_NATIVE_ONLY
#include "runtime/scheduler.hpp"
#include "seasonal/seasonal_catalog_sync.hpp"
#endif
namespace okww {
namespace {
#ifdef OKWW_NATIVE_ONLY
// Keep the icon and label columns aligned on both lists, including after a theme switch.
class NavigationDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {160, 40}; }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        // The list viewport is transparent, so its own palette can be black in light mode.
        const bool dark = qApp->palette().window().color().lightness() < 128;
        const auto &day = controls::day();
        const auto row = option.rect.adjusted(1, 2, -1, -2);
        const auto center = row.top() + row.height() / 2;
        const bool active = option.state.testFlag(QStyle::State_Selected);
        const QColor accent(dark ? "#b79aff" : day.accent);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if (active || option.state.testFlag(QStyle::State_MouseOver)) {
            p->setBrush(QColor(active ? (dark ? "#322c50" : day.tint) : (dark ? "#1e2539" : day.hover)));
            p->drawRoundedRect(row, 8, 8);
        }
        if (active) {
            p->setBrush(accent);
            p->drawRoundedRect(QRect(row.left() + 4, center - 9, 3, 18), 1.5, 1.5);
        }
        if (option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange)) {
            p->setBrush(Qt::NoBrush);
            p->setPen(accent);
            p->drawRoundedRect(row.adjusted(1, 1, -1, -1), 7, 7);
        }
        qvariant_cast<QIcon>(index.data(Qt::DecorationRole)).paint(p, QRect(row.left() + 16, center - 8, 16, 16));
        auto font = option.font;
        font.setPixelSize(14);
        if (active) font.setWeight(QFont::DemiBold);
        p->setFont(font);
        p->setPen(QColor(active ? (dark ? "#e6ddff" : day.onTint) : (dark ? "#cdd3e5" : day.ink)));
        p->drawText(row.adjusted(44, 0, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, index.data().toString());
        p->restore();
    }
};
#endif
QPushButton *action(QString title, QObject *owner, std::function<void()> run, bool primary = false) {
    auto b = new QPushButton(title);
    if (primary)
        b->setObjectName("primary");
    classic::setActionIcon(b);
    QObject::connect(b, &QPushButton::clicked, owner, std::move(run));
    return b;
}
QLabel *heading(QString text) {
    auto label = new QLabel(text);
    label->setObjectName("pageTitle");
    return label;
}
QWidget *scrolled(QWidget *content) {
    auto area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setWidget(content);
    area->setFrameShape(QFrame::NoFrame);
    return area;
}
} // namespace
void Window::navigate(const QString &id) {
    if (!pageIndices_.contains(id))
        return;
#ifdef OKWW_NATIVE_ONLY
    if(id=="teamHub" || id=="characters")mountTeamEditors(id=="teamHub");
    if (id!="daily" && id!="endgame")
        setProperty("queueEditingTask",QVariant{});
#endif
    pages_->setCurrentIndex(pageIndices_[id]);
    auto activeId=id;
#ifdef OKWW_NATIVE_ONLY
    workspaceId_=id;
    if (auto shell=centralWidget()) {shell->setProperty("scene",id); shell->update();}
    aurora::fitPage(pages_->currentWidget(),width(),height());
    if(id=="logs") activeId="settings";
    if(id=="axis" || id=="characters") activeId="teamHub";
    if(id=="daily") activeId="endgame";
    if(id=="deviceHub") activeId="dualpc";
    if(id=="daily" && refreshDaily_) refreshDaily_();
    if(id=="triggers" && refreshTriggerBattle_) refreshTriggerBattle_();
    if(id=="teamHub" && refreshTeamHub_) refreshTeamHub_();
    updateDockVisibility();
#endif
    for (auto button : findChildren<QToolButton *>())
        if (button->property("topPage").isValid())
            button->setChecked(button->property("topPage").toString() == activeId);
#ifdef OKWW_NATIVE_ONLY
    if (id == "endgame" && refreshEndgame_)
        refreshEndgame_();
    if (id == "queue" && refreshQueue_)
        refreshQueue_();
    if (id == "schedule")
        refreshScheduleTable();
    if (id == "templates" && refreshTemplates_)
        refreshTemplates_();
    if (id == "scripts" && (catalog_["script_templates"].toArray().isEmpty() ||
        !catalog_["script_templates"].toArray().first().toObject().contains("display_name")) && !scriptOperation_ && engineReady_)
        scriptAction({{"op", "script_catalog"}});
#endif
    for (auto list : {navigation_, bottomNavigation_}) {
        if (!list)
            continue;
        QSignalBlocker blocker(list);
        list->setCurrentRow(-1);
        for (int i = 0; i < list->count(); ++i)
            if (!list->item(i)->isHidden()&&list->item(i)->data(Qt::UserRole) == activeId)
                list->setCurrentRow(i);
    }
}
void Window::applyTheme() {
    const auto selected = uiPreferences_["theme"].toString("dark");
    QSettings system("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     QSettings::NativeFormat);
    const bool dark =
        selected == "dark" || (selected == "system" && !system.value("AppsUseLightTheme", 1).toBool());
    controls::selectDay(uiPreferences_["light_tone"].toString());
    const auto &day=controls::day();
    const QColor accent(dark ? "#7351c9" : day.accent);
    QPalette palette;
    palette.setColor(QPalette::Window, dark ? QColor("#0e111b") : QColor(day.bg));
    palette.setColor(QPalette::WindowText, dark ? QColor("#ebedf4") : QColor(day.ink));
    palette.setColor(QPalette::Text, palette.color(QPalette::WindowText));
    palette.setColor(QPalette::ButtonText, palette.color(QPalette::WindowText));
    palette.setColor(QPalette::Base, dark ? QColor("#1b1f30") : Qt::white);
    palette.setColor(QPalette::Button, palette.color(QPalette::Base));
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText,Qt::white);
    palette.setColor(QPalette::Link,dark?QColor("#afcaff"):QColor(day.onTint));
    palette.setColor(QPalette::LinkVisited,dark?QColor("#d4c2ff"):QColor(day.onTint));
    palette.setColor(QPalette::Midlight,dark?QColor("#525d78"):QColor(day.indicator));
    palette.setColor(QPalette::Mid, dark ? QColor("#626c80") : QColor(day.outline));
    palette.setColor(QPalette::PlaceholderText, dark ? QColor("#8c97aa") : QColor(day.muted));
    palette.setColor(QPalette::Disabled, QPalette::Text, dark ? QColor("#8e98a8") : QColor(day.disabledInk));
    if(!dark){
        palette.setColor(QPalette::AlternateBase,QColor(day.surface));
        palette.setColor(QPalette::ToolTipBase,QColor(day.field));
        palette.setColor(QPalette::ToolTipText,QColor(day.ink));
    }
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, dark ? QColor("#a6b0c5") : QColor(day.disabledInk));
    palette.setColor(QPalette::Disabled, QPalette::WindowText,palette.color(QPalette::Disabled,QPalette::ButtonText));
    qApp->setPalette(palette);
    setStyleSheet(classic::stylesheet(dark, accent));
    classic::refreshFluentIcons(this, dark);
    if (auto project = findChild<QLabel *>("projectGithubUrl")) {
        project->setText(QString("<a style='color:%1' href='%2'>%2</a>")
                             .arg(palette.color(QPalette::Link).name(), product::github.toHtmlEscaped()));
    }
    for (auto editor : findChildren<QPlainTextEdit *>())
        for (auto highlighter : editor->document()->findChildren<QSyntaxHighlighter *>())
            highlighter->rehighlight();
    for (auto button : findChildren<QToolButton *>())
        if (button->property("uiGlyph").isValid())
            button->setIcon(classic::icon(char16_t(button->property("uiGlyph").toUInt()),
                                          palette.color(QPalette::WindowText)));
    for (auto list : {navigation_, bottomNavigation_})
        if (list)
            for (int i = 0; i < list->count(); ++i) {
                auto item = list->item(i);
                item->setIcon(classic::fluentIcon(item->data(Qt::UserRole + 2).toString(), dark));
            }
}
void Window::buildClassicUi() {
    classic::installChineseUi();
    if (QGuiApplication::platformName() == "offscreen") {
        QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
        QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyhbd.ttc");
        QFontDatabase::addApplicationFont("C:/Windows/Fonts/segmdl2.ttf");
        QFontDatabase::addApplicationFont("C:/Windows/Fonts/seguiemj.ttf");
    }
    QFont uiFont("Microsoft YaHei UI", 10);
    uiFont.setStyleStrategy(QFont::PreferAntialias);
    uiFont.setHintingPreference(QFont::PreferVerticalHinting);
    qApp->setFont(uiFont);
    if (QFile::exists(data_ + "/native-ui.json"))
        try {
            uiPreferences_ = readJson(data_ + "/native-ui.json");
        } catch (...) {
        }
    navigationExpanded_ = uiPreferences_["navigation_expanded"].toBool(false);
    setWindowFlag(Qt::FramelessWindowHint);
    setWindowTitle(product::title);
#ifdef OKWW_NATIVE_ONLY
    auto root = new aurora::NebulaRoot;
#else
    auto root = new QWidget;
#endif
    root->setObjectName("classicRoot");
    auto outer = new QVBoxLayout(root);
    outer->setContentsMargins(1, 1, 1, 1);
    outer->setSpacing(0);
    QIcon appIcon(root_ + "/icons/icon.png");
    auto titleBar = new classic::TitleBar(this, appIcon);
    auto topNav = new QWidget(titleBar);
    topNav->setObjectName("topNavigation");
    auto top = new QHBoxLayout(topNav);
    top->setContentsMargins(8, 0, 4, 0);
    top->setSpacing(10);
    top->addStretch();
    auto addTop = [&](const QString &text, const QString &id, const QString &icon) {
        auto item = new QToolButton;
        item->setText(text);
        item->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        item->setCheckable(true);
        item->setProperty("topPage", id);
        item->setMinimumHeight(34);
        item->setCursor(Qt::PointingHandCursor);
        classic::setFluentIcon(item, icon);
        connect(item, &QToolButton::clicked, this, [this, id] {
#ifdef OKWW_NATIVE_ONLY
            if(id=="endgame"){
                navigate(workspaceId_=="endgame" ? workspaceId_ : QString("daily"));
                return;
            }
            if(id=="teamHub"){
                navigate(workspaceId_=="axis" ? "axis" : "teamHub");
                return;
            }
#endif
            navigate(id);
        });
        top->addWidget(item);
    };
#ifndef OKWW_NATIVE_ONLY
    addTop("首页", "home", "View");
    addTop("双机设置", "dualpc", "Connect");
    addTop("任务", "tasks", "BookShelf");
    addTop("日志", "logs", "Code");
    addTop("设置", "settings", "Setting");
    top->addStretch();
    titleBar->setCenterWidget(topNav);
#else
    topNav->hide();
#endif
    outer->addWidget(titleBar);
    auto row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto sidebar = new QWidget;
    sidebar->setObjectName("navigationPanel");
    auto side = new QVBoxLayout(sidebar);
    side->setContentsMargins(6, 8, 6, 10);
    side->setSpacing(3);
#ifndef OKWW_NATIVE_ONLY
    auto hamburger = new QToolButton;
    hamburger->setObjectName("navigationToggle");
    classic::setFluentIcon(hamburger, "Menu");
    hamburger->setFixedSize(40, 36);
    hamburger->setToolTip("展开 / 收起导航");
    top->addWidget(hamburger);
#endif
    navigation_ = new QListWidget;
    navigation_->setObjectName("navigation");
    navigation_->setIconSize({16, 16});
    navigation_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    side->addWidget(navigation_, 1);
    bottomNavigation_ = new QListWidget;
    bottomNavigation_->setObjectName("bottomNavigation");
    bottomNavigation_->setIconSize({16, 16});
    bottomNavigation_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    bottomNavigation_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    bottomNavigation_->setFixedHeight(128);
    side->addWidget(bottomNavigation_);
    auto version = new QLabel("v" + product::releaseVersion);
    version->setObjectName("caption");
    version->setAlignment(Qt::AlignCenter);
    side->addWidget(version);
    pages_ = new QStackedWidget;
    pages_->setObjectName("classicPages");
    auto addPage = [&](QString id, QString title, QString icon, QWidget *page, bool bottom = false) {
        page->setObjectName(id);
        pageIndices_[id] = pages_->addWidget(page);
        auto item = new QListWidgetItem(title, bottom ? bottomNavigation_ : navigation_);
        item->setData(Qt::UserRole, id);
        item->setData(Qt::UserRole + 1, title);
        item->setData(Qt::UserRole + 2, icon);
        item->setToolTip(title);
    };
    auto devices = devicePage();
#ifdef OKWW_NATIVE_ONLY
    auto deviceHost=new QWidget;
    auto deviceLayout=new QVBoxLayout(deviceHost);deviceLayout->setContentsMargins(0,0,0,0);
    deviceLayout->addWidget(devices);
    addPage("dualpc", "双机设置", "Connect", deviceHost);
#else
    addPage("home", "首页", "View", homePage());
    addPage("dualpc", "双机设置", "Connect", devices);
#endif
    addPage("capture", "截图", "Play", capturePage());
    addPage("triggers", "实时触发", "StopWatch", tasksPage(true));
    addPage("tasks", "任务", "BookShelf", tasksPage(false));
    addPage("characters", "角色代码", "Code", charactersPage());
#ifdef OKWW_NATIVE_ONLY
    addPage("deviceHub", "双机控制", "Connect", dualWorkspace(devices));
    addPage("daily", "日常与声骸", "BookShelf", dailyPage());
    addPage("queue", "任务队列", "BookShelf", queuePage());
    addPage("axis", "跑轴复盘", "View", axisPage());
    addPage("teamHub", "队伍与工坊", "People", teamWorkspace());
    addPage("endgame", "高难副本", "Game", endgamePage());
    addPage("scripts", "脚本", "Code", scriptsPage());
    addPage("schedule", "定时任务", "Calendar", schedulePage());
    addPage("templates", "模板", "BookShelf", templatesPage());
#endif
    addPage("Game Hotkey", "游戏快捷键", "Game", globalGroupPage("Game Hotkey", "游戏快捷键"));
    addPage("Character Config", "角色设置", "People", globalGroupPage("Character Config", "角色设置"));
    addPage("Task Recovery", "中断恢复", "Sync", globalGroupPage("Task Recovery", "中断恢复"));
    auto logPage = new QWidget;
    auto logLayout = new QVBoxLayout(logPage);
    logLayout->setContentsMargins(16,16,16,16); logLayout->setSpacing(12);
#ifdef OKWW_NATIVE_ONLY
    logLayout->setContentsMargins(16,0,16,4); logLayout->setSpacing(8);
    logLayout->addWidget(guideHeader("设置  /  运行日志与诊断","本次运行记录与本地诊断导出","logs"));
#endif
    auto logHeader = new QHBoxLayout;
    auto logHeading = new QVBoxLayout;
    logHeading->addWidget(aurora::label("实时执行日志流","detailTitle"));
    auto logCaption = new QLabel("显示本次运行最近 1200 行；历史日志可在日志目录查看，文件会轮转。");
    logCaption->setObjectName("caption"); logCaption->setWordWrap(true); logHeading->addWidget(logCaption);
    logHeader->addLayout(logHeading,1);
    auto copyLog = new QPushButton("复制当前日志"); copyLog->setObjectName("logCopy"); classic::setFluentIcon(copyLog,"Code");
    auto exportLog = new QPushButton("导出当前日志"); classic::setFluentIcon(exportLog,"Save");
    auto openLogFolder = new QPushButton("打开日志目录"); classic::setFluentIcon(openLogFolder,"Folder");
    logHeader->addWidget(copyLog); logHeader->addWidget(exportLog);
    auto logCard = aurora::panel(); auto logCardLayout = aurora::box(logCard,14,10);
    logCardLayout->addLayout(logHeader);
    auto searchBar = new QHBoxLayout;
    auto severity = new classic::ComboBox; severity->setObjectName("logSeverity");
    severity->addItems({"全部日志","普通信息","异常记录","警告","错误","切入事件"});
    severity->setToolTip("按日志中的级别和关键词筛选；原日志文件保持不变。");
    auto follow = new aurora::TextSwitch("自动滚动");follow->setFixedWidth(112);follow->setChecked(true);
    auto severityBar=new QWidget;auto severities=aurora::row(6);severityBar->setLayout(severities);
    severityBar->setObjectName("severityBar");severity->setParent(severityBar);severity->hide();
    const auto severityGroup=new QButtonGroup(severityBar);
    const auto labels=QStringList{"全部","信息","异常","警告","错误","切入事件"};
    for(int i=0;i<labels.size();++i){
        auto choice=aurora::segment(labels[i],severityBar,[severity,i]{severity->setCurrentIndex(i);});
        choice->setProperty("severity",i);choice->setToolTip(severity->itemText(i));choice->setChecked(i==0);
        choice->setCursor(Qt::PointingHandCursor);severityGroup->addButton(choice,i);severities->addWidget(choice);
    }
    connect(severity,&QComboBox::currentIndexChanged,severityBar,[=](int i){if(auto item=severityGroup->button(i))item->setChecked(true);});
    searchBar->addWidget(severityBar);
    auto logSearch = new QLineEdit; logSearch->setObjectName("logSearch");
    logSearch->setPlaceholderText("搜索当前日志"); logSearch->setClearButtonEnabled(true);
    auto matchCount = new QLabel; matchCount->setObjectName("logMatchCount"); matchCount->setProperty("caption",true);
    auto previousMatch = new QPushButton("上一个"); previousMatch->setObjectName("logPrevious");
    auto nextMatch = new QPushButton("下一个"); nextMatch->setObjectName("logNext");
    searchBar->addWidget(logSearch,1); searchBar->addWidget(matchCount); searchBar->addWidget(previousMatch); searchBar->addWidget(nextMatch);
    searchBar->addWidget(follow); logCardLayout->addLayout(searchBar);
    logs_ = new QPlainTextEdit;
    logs_->setReadOnly(true);
    logs_->setMaximumBlockCount(1200);
    logs_->setObjectName("logs");
    logs_->setPlaceholderText("本次运行尚无日志");
    auto filtered=new QPlainTextEdit; filtered->setObjectName("filteredLog"); filtered->setReadOnly(true);
    filtered->setPlaceholderText("暂无匹配的日志条目");
    auto stack=new QStackedWidget;
    new aurora::SyntaxInk(logs_,true);new aurora::SyntaxInk(filtered,true);
    stack->addWidget(logs_); stack->addWidget(filtered); logCardLayout->addWidget(stack,1);
    auto columns=aurora::row(14); logLayout->addLayout(columns,1); columns->addWidget(logCard,11);
    auto tools=aurora::panel(); auto utility=aurora::box(tools,14,10); columns->addWidget(tools,4);
    utility->addWidget(aurora::label("设备状态与诊断工具","detailTitle"));
    auto details=new QWidget; auto summary=aurora::box(details,0,8);
    auto monitoring=aurora::panel(); auto stats=aurora::box(monitoring,10,5);
    auto sample=aurora::label("尚未采样","accentText",true);stats->addWidget(sample);
    auto thumbnail=new Preview;thumbnail->setObjectName("logCapturePreview");thumbnail->setMinimumSize(120,96);
    thumbnail->setMaximumHeight(112);thumbnail->setAccessibleName("本地采集预览 · 不写入诊断文件");
    thumbnail->setToolTip("每 750 毫秒更新；仅显示当前连接的实际采集画面，不导出图像。");
    stats->addWidget(thumbnail);
    auto lastFrame=std::make_shared<uint64_t>(0);
    auto metrics=aurora::label("","",true); metrics->setObjectName("logHealthMetrics"); stats->addWidget(metrics);
    summary->addWidget(monitoring);
    const auto health=[this] {
        const auto snapshot=backend_.snapshot();
        const bool live=snapshot["capture_connected"].toBool()&&!snapshot["dry_run"].toBool();
        const auto box=snapshot["box"].toObject();
        const bool ready=box["connected"].toBool()&&!snapshot["dry_run"].toBool();
        QJsonObject result{{"version",product::releaseVersion},{"engine_ready",engineReady_},{"capture_connected",live},
                           {"input_connected",ready},{"automation_running",automation_}};
        if(live){
            if(snapshot["age_ms"].toDouble(-1)>=0)result["age_ms"]=snapshot["age_ms"];
            if(auto fps=snapshot["actual"].toObject().value("measured_fps");fps.isDouble())result["measured_fps"]=fps;
        }
        if(ready&&box["transport_samples"].toInt()>0) result["transport_p50_ms"]=box["transport_p50_ms"];
        result["timestamp"]=QDateTime::currentDateTime().toString(Qt::ISODate);
        return result;
    };
    const auto monitor=[=,this]{
        if(!logPage->isVisible()){
            if(!thumbnail->imageSize().isEmpty())thumbnail->setImage({});
            *lastFrame=0;return;
        }
        const auto state=health();
        if(devicesRunning_&&state["capture_connected"].toBool()&&!qApp->property("offlineReview").toBool()){
            const auto frame=backend_.preview(thumbnail->pixelSize(),*lastFrame);
            if(!frame.isNull())thumbnail->setImage(frame);
        }else{
            if(!thumbnail->imageSize().isEmpty())thumbnail->setImage({});
            *lastFrame=0;
        }
        auto measure=[&](QString key,QString unit) {
            return state[key].isDouble()?QString::number(state[key].toDouble(),'f',1)+" "+unit:QString("—");
        };
        sample->setText(state["engine_ready"].toBool()?"本地引擎  ·  已就绪":"本地引擎  ·  正在载入");
        metrics->setText(QString("视频采集  %1    ·    键鼠连接  %2\n采集帧龄  %3    ·    实测帧率  %4\n应答 P50  %5")
            .arg(state["capture_connected"].toBool()?"已连接":"未连接",state["input_connected"].toBool()?"已连接":"未连接",
                 measure("age_ms","ms"),measure("measured_fps","FPS"),measure("transport_p50_ms","ms")));
    };
    auto statusTimer=new QTimer(logPage);
    connect(statusTimer,&QTimer::timeout,logPage,monitor);statusTimer->start(750);
    connect(pages_,&QStackedWidget::currentChanged,logPage,[=](int){monitor();});
    summary->addWidget(aurora::label("诊断导出与管理","cardTitle"));
    summary->addWidget(aurora::button("导出设备诊断  ·  JSON",logPage,[=,this]{
        const auto path=QFileDialog::getSaveFileName(this,"导出设备诊断","OKWW-diagnostic.json","诊断 (*.json)");
        if(path.isEmpty())return;
        try {writeJson(path,health());log("已导出设备状态摘要。");}
        catch(const std::exception &e){QMessageBox::warning(this,"诊断导出失败",errorText(e));}
    },"Save",true));
    summary->addWidget(aurora::label("摘要不含端点、用户名、截图或日志正文。原始日志另行导出，分享前请检查个人信息。","caption",true));
    auto actions=aurora::row();actions->addWidget(openLogFolder);
#ifdef OKWW_NATIVE_ONLY
    actions->addWidget(aurora::button("采集诊断",logPage,[this]{navigate("deviceHub");},"Video"));
#endif
    summary->addLayout(actions);summary->addStretch();
    utility->addWidget(aurora::scroll(details),1);
    auto currentLog=[=,this]{return severity->currentIndex()==0?logs_:filtered;};
    auto filter=[=,this]{
        const int level=severity->currentIndex();
        if(!level){ stack->setCurrentWidget(logs_); return; }
        static const QRegularExpression warn("警告|异常|超时|中断|重试|WARN", QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression error("错误|失败|严重|拒绝|ERROR|FATAL|EXCEPTION",QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression entry("切入|切换角色|切人|变奏|switch|intro",QRegularExpression::CaseInsensitiveOption);
        QStringList result;
        for(auto block=logs_->document()->begin();block.isValid();block=block.next()){
            const auto line=block.text();
            const bool bad=error.match(line).hasMatch(), alert=warn.match(line).hasMatch();
            if((level==1&&!alert&&!bad)||(level==2&&(bad||alert))||(level==3&&alert&&!bad)||
               (level==4&&bad)||(level==5&&entry.match(line).hasMatch())) result<<line;
        }
        auto scroll=filtered->verticalScrollBar();const int y=scroll->value();
        filtered->setPlainText(result.join('\n'));stack->setCurrentWidget(filtered);
        scroll->setValue(follow->isChecked()?scroll->maximum():y);
    };
    auto searchTimer = new QTimer(logPage); searchTimer->setSingleShot(true); searchTimer->setInterval(100);
    auto updateMatches = [=] {
        QList<QTextEdit::ExtraSelection> highlights;
        const auto query=logSearch->text();
        if(!query.isEmpty()) {
            QTextCursor cursor(currentLog()->document());
            while (!(cursor=currentLog()->document()->find(query,cursor)).isNull()) {
                QTextEdit::ExtraSelection selection; selection.cursor=cursor;
                selection.format.setBackground(qApp->palette().window().color().lightness()<128?QColor("#7258bd"):QColor(controls::day().accent)); selection.format.setForeground(Qt::white);
                highlights.append(selection);
            }
        }
        currentLog()->setExtraSelections(highlights);
        matchCount->setText(query.isEmpty()?QString{}:QString("%1 处匹配").arg(highlights.size()));
        previousMatch->setEnabled(!highlights.isEmpty()); nextMatch->setEnabled(!highlights.isEmpty());
        for(auto button:{previousMatch,nextMatch})button->setToolTip(highlights.isEmpty()?"先输入日志中存在的关键词":"跳转至匹配项");
    };
    auto seekMatch = [=](bool backwards) {
        const auto query=logSearch->text(); if(query.isEmpty()) return;
        QTextDocument::FindFlags flags; if(backwards) flags|=QTextDocument::FindBackward;
        auto cursor=currentLog()->document()->find(query,currentLog()->textCursor(),flags);
        if(cursor.isNull()) {
            QTextCursor edge(currentLog()->document()); edge.movePosition(backwards?QTextCursor::End:QTextCursor::Start);
            cursor=currentLog()->document()->find(query,edge,flags);
        }
        if(!cursor.isNull()) { currentLog()->setTextCursor(cursor); currentLog()->centerCursor(); }
    };
    connect(searchTimer,&QTimer::timeout,logPage,[=]{filter();updateMatches();});
    connect(severity,&QComboBox::currentIndexChanged,logPage,[=]{ filter();updateMatches(); });
    auto lastY=std::make_shared<int>(0);
    connect(logs_->verticalScrollBar(),&QScrollBar::valueChanged,logPage,[=](int y) {
        if(!follow->isChecked() && !logs_->signalsBlocked()) *lastY=y;
    });
    connect(follow,&QCheckBox::toggled,logPage,[=,this](bool enabled){
        logs_->setProperty("freezeScroll",!enabled);
        *lastY=logs_->verticalScrollBar()->value();
        auto bar=currentLog()->verticalScrollBar(); if(enabled)bar->setValue(bar->maximum());
    });
    connect(logSearch,&QLineEdit::textChanged,logPage,[=] {
        auto cursor=currentLog()->textCursor(); cursor.clearSelection(); currentLog()->setTextCursor(cursor);
        searchTimer->start();
    });
    connect(logs_,&QPlainTextEdit::textChanged,logPage,[=] { if(!logSearch->text().isEmpty()||severity->currentIndex()) searchTimer->start();
        if(follow->isChecked()) {
            auto bar=logs_->verticalScrollBar(); bar->setValue(bar->maximum());
        } else logs_->verticalScrollBar()->setValue(*lastY); });
    connect(logSearch,&QLineEdit::returnPressed,logPage,[=] { seekMatch(false); });
    connect(previousMatch,&QPushButton::clicked,logPage,[=] { seekMatch(true); });
    connect(nextMatch,&QPushButton::clicked,logPage,[=] { seekMatch(false); });
    connect(copyLog,&QPushButton::clicked,logPage,[=] { review::copyText(currentLog()->toPlainText()); });
    connect(exportLog,&QPushButton::clicked,logPage,[=,this] {
        const auto path=QFileDialog::getSaveFileName(this,"导出当前日志","OKWW-native.log","日志 (*.log)");
        if(path.isEmpty()) return;
        QSaveFile file(path); const auto data=currentLog()->toPlainText().toUtf8();
        if(!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit())
            QMessageBox::warning(this,"导出失败",file.errorString());
    });
    connect(openLogFolder,&QPushButton::clicked,logPage,[this] {
        const auto path=data_+"/logs"; QDir().mkpath(path); QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    updateMatches();
    // Keep section navigation outside the scrolling panes.
#ifdef OKWW_NATIVE_ONLY
    addPage("logs", "日志", "Code", logPage);
#else
    addPage("logs", "日志", "Code", aurora::scroll(logPage));
#endif
    addPage("Notification", "通知", "Ringer", globalGroupPage("Notification", "通知"), true);
    addPage("settings", "设置", "Setting", globalPage(), true);
    addPage("about", "关于", "Question", aboutPage(), true);
    pageIndices_["Monthly Card Config"] = pageIndices_["settings"];
    row->addWidget(sidebar);
#ifdef OKWW_NATIVE_ONLY
    auto contentColumn=new QWidget;
    contentColumn->setObjectName("workspaceContentColumn");
    auto contentLayout=new QVBoxLayout(contentColumn);
    contentLayout->setContentsMargins(0,0,0,0);
    contentLayout->setSpacing(0);
    contentLayout->addWidget(pages_,1);
    row->addWidget(contentColumn,1);
#else
    row->addWidget(pages_, 1);
#endif
    outer->addLayout(row, 1);
    taskStatus_ = new QLabel("自动任务未启动");
    taskStatus_->setObjectName("applicationStatus");
    taskStatus_->setContentsMargins(16, 1, 12, 2);
#ifdef OKWW_NATIVE_ONLY
    dockPanel_=queueDock();
    contentLayout->addWidget(dockPanel_);
    auto statusRow=new QHBoxLayout; statusRow->setContentsMargins(0,0,10,0); statusRow->setSpacing(6);
    taskStatus_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    statusRow->addWidget(taskStatus_,1);
    dockToggle_=new QToolButton;dockToggle_->setObjectName("dockToggle");
    dockToggle_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    connect(dockToggle_,&QToolButton::clicked,this,[this] {
        if(dockToggle_->property("openQueuePage").toBool()) { navigate("queue"); return; }
        dockCollapsed_=!dockCollapsed_;updateDockVisibility();
    });
    statusRow->addWidget(dockToggle_);
    outer->addLayout(statusRow);
    refreshDock_();
#else
    outer->addWidget(taskStatus_);
#endif
    QSet<QString> primaryPages;
    for (auto item : topNav->findChildren<QToolButton *>()) {
        const auto id=item->property("topPage").toString();
        if (!id.isEmpty()) primaryPages.insert(id);
    }
#ifdef OKWW_NATIVE_ONLY
    // Keep the requested original left rail structure and independent settings pages.
    const QStringList order{"dualpc","triggers","queue","endgame","teamHub",
                            "Game Hotkey","Character Config","Task Recovery"};
    primaryPages={"settings","about"};
    for(const auto &id:order)primaryPages.insert(id);
    sidebar->setFixedWidth(200);
    side->setContentsMargins(6,14,6,11);
    bottomNavigation_->setFixedHeight(88);
    for (auto list : {navigation_, bottomNavigation_}) {
        list->setItemDelegate(new NavigationDelegate(list));
        list->setMouseTracking(true);
        list->viewport()->setCursor(Qt::PointingHandCursor);
    }
    {
        const QSignalBlocker a(navigation_),b(bottomNavigation_);
        for(int k=0;k<order.size();++k)for(int i=0;i<navigation_->count();++i)
            if(navigation_->item(i)->data(Qt::UserRole).toString()==order[k]){
                auto item=navigation_->takeItem(i);navigation_->insertItem(k,item);
                if(order[k]=="endgame"){item->setText("副本配置");item->setToolTip("副本配置");item->setData(Qt::UserRole+1,"副本配置");}
                break;
            }
        for(auto list:{navigation_,bottomNavigation_})
            for(int i=0;i<list->count();++i){
                auto item=list->item(i);
                item->setHidden(!primaryPages.contains(item->data(Qt::UserRole).toString()));
            }
    }
    auto floatingSettings=new QDialog(this,Qt::Window|Qt::WindowStaysOnTopHint);
    floatingSettings->setWindowTitle("双机设置 · 置顶");
    floatingSettings->setObjectName("dualpcStandalone");
    auto floatLayout=new QVBoxLayout(floatingSettings);floatLayout->setContentsMargins(0,0,0,0);
    auto movedNotice=new QLabel("双机设置已在置顶窗口打开。关闭该窗口即可返回。",deviceHost);
    movedNotice->setAlignment(Qt::AlignCenter);deviceLayout->addWidget(movedNotice);movedNotice->hide();
    connect(floatingSettings,&QDialog::finished,this,[=]{
        deviceLayout->insertWidget(0,devices);
        movedNotice->hide();devices->show();
    });
    connect(navigation_,&QListWidget::itemDoubleClicked,this,[=](QListWidgetItem *item){
        if(!item||item->data(Qt::UserRole).toString()!="dualpc")return;
        if(!floatingSettings->isVisible()){
            floatLayout->addWidget(devices);movedNotice->show();
            floatingSettings->resize(QSize(860,700).boundedTo(screen()->availableGeometry().size()-QSize(25,50)));
            devices->show();floatingSettings->show();
        }
        floatingSettings->raise();floatingSettings->activateWindow();
    });
#else
    const auto resizeNavigation = [this, sidebar, version, hamburger, primaryPages] {
        sidebar->setFixedWidth(navigationExpanded_ ? 194 : 0);
        sidebar->setVisible(navigationExpanded_);
        version->setVisible(navigationExpanded_);
        hamburger->setAccessibleName(navigationExpanded_ ? "收起导航" : "展开导航");
        for (auto list : {navigation_, bottomNavigation_}) {
            const QSignalBlocker blocker(list);
            list->setProperty("compactNavigation", !navigationExpanded_);
            list->setVerticalScrollBarPolicy(navigationExpanded_ && list==navigation_ ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
            list->style()->unpolish(list);
            list->style()->polish(list);
            for (int i = 0; i < list->count(); ++i) {
                auto item = list->item(i);
                item->setText(navigationExpanded_ ? item->data(Qt::UserRole + 1).toString() : QString{});
                const auto id=item->data(Qt::UserRole).toString();
                // The primary pages remain available in the title bar when the rail is compact.
                item->setHidden(!navigationExpanded_ && list==navigation_ && primaryPages.contains(id) && id!="dualpc");
            }
        }
    };
    resizeNavigation();
    connect(hamburger, &QToolButton::clicked, this, [this, resizeNavigation] {
        navigationExpanded_ = !navigationExpanded_;
        resizeNavigation();
        const auto index=pages_->currentIndex();
        for (auto list : {navigation_, bottomNavigation_})
            for (int i=0;i<list->count();++i)
                if (pageIndices_.value(list->item(i)->data(Qt::UserRole).toString(),-1)==index) {
                    const QSignalBlocker blocker(list);
                    list->setCurrentRow(i);
                }
        uiPreferences_["navigation_expanded"] = navigationExpanded_;
        try {
            writeJson(data_ + "/native-ui.json", uiPreferences_);
        } catch (const std::exception &e) {
            log(errorText(e));
        }
    });
#endif
    connect(navigation_, &QListWidget::currentRowChanged, this, [this](int i) {
        if(i<0)return;
        const auto route=navigation_->item(i)->data(Qt::UserRole).toString();
#ifdef OKWW_NATIVE_ONLY
        if(route=="endgame"){navigate(workspaceId_=="endgame"?"endgame":"daily");return;}
        if(route=="teamHub"&&workspaceId_=="axis"){navigate("axis");return;}
#endif
        navigate(route);
    });
    connect(bottomNavigation_, &QListWidget::currentRowChanged, this, [this](int i) {
        if (i >= 0)
            navigate(bottomNavigation_->item(i)->data(Qt::UserRole).toString());
    });
    setCentralWidget(root);
#ifdef OKWW_NATIVE_ONLY
    if(auto tools=findChild<QToolButton *>("settingsToolMenu")){
        QMenu *more=new QMenu(tools);
        for(auto list:{navigation_,bottomNavigation_}) {
            bool added=false;
            for(int i=0;i<list->count();++i) {
                auto item=list->item(i); const auto id=item->data(Qt::UserRole).toString();
                if(primaryPages.contains(id)||id=="schedule")continue;
                more->addAction(item->data(Qt::UserRole+1).toString(),this,[this,id]{navigate(id);});added=true;
            }
            if(added)more->addSeparator();
        }
        tools->setMenu(more);
    }
#endif
    applyTheme();
#ifdef OKWW_NATIVE_ONLY
    navigate("triggers");
#else
    navigate("home");
#endif
#ifdef OKWW_NATIVE_ONLY

#endif
}
QWidget *Window::homePage() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(22, 22, 22, 22);
    layout->setSpacing(14);
    auto title = new QLabel("工作台"); title->setObjectName("pageTitle"); layout->addWidget(title);
    auto subtitle = new QLabel("设备、任务与战斗工具集中管理"); subtitle->setObjectName("caption"); layout->addWidget(subtitle);
    auto overview = new QFrame; overview->setObjectName("classicCard");
    auto hero = new QVBoxLayout(overview); hero->setContentsMargins(22, 20, 22, 20);
    auto headline = new QLabel("运行状态"); headline->setObjectName("detailTitle"); hero->addWidget(headline);
    auto state = new QLabel("正在读取当前状态…"); state->setObjectName("statusBadge"); state->setWordWrap(true); hero->addWidget(state);
    auto description = new QLabel("连接设备后可启动实时触发或执行任务。停止任务和断开设备是不同操作。");
    description->setObjectName("caption"); description->setWordWrap(true); hero->addWidget(description);
    layout->addWidget(overview);
    auto shortcuts = new QGridLayout;
    auto addShortcut = [&](QString name, QString detail, QString id, int row, int column) {
        auto card = new QFrame; card->setObjectName("classicCard");
        card->setMinimumHeight(116); card->setMaximumHeight(155);
        auto content = new QVBoxLayout(card); content->setContentsMargins(18, 16, 18, 16);
        auto label = new QLabel(name); label->setObjectName("detailTitle"); content->addWidget(label);
        auto hint = new QLabel(detail); hint->setObjectName("caption"); hint->setWordWrap(true); content->addWidget(hint, 1);
        content->addWidget(action("打开", this, [this,id] { navigate(id); }));
        shortcuts->addWidget(card, row, column);
    };
    addShortcut("设备连接", "采集方式、输入设备和画面预览", "dualpc", 0, 0);
    addShortcut("任务中心", "查看任务、参数与运行状态", "tasks", 0, 1);
#ifdef OKWW_NATIVE_ONLY
    addShortcut("高难副本", "选择副本并配置目标队伍", "endgame", 1, 0);
    addShortcut("跑轴复盘", "查看已记录的战斗事件", "axis", 1, 1);
#endif
    layout->addLayout(shortcuts);
    auto activity = new QFrame; activity->setObjectName("classicCard");
    auto activityLayout = new QVBoxLayout(activity); activityLayout->setContentsMargins(18, 14, 18, 14);
    auto activityHead = new QHBoxLayout;
    auto activityTitle = new QLabel("最近运行日志"); activityTitle->setObjectName("detailTitle");
    activityHead->addWidget(activityTitle); activityHead->addStretch();
    activityHead->addWidget(action("查看全部", this, [this] { navigate("logs"); }));
    activityLayout->addLayout(activityHead);
    auto recent = new QPlainTextEdit; recent->setReadOnly(true); recent->setMaximumBlockCount(40);
    recent->setPlaceholderText("尚无运行日志"); activityLayout->addWidget(recent, 1);
    layout->addWidget(activity, 1);
    auto timer = new QTimer(page); timer->setInterval(500);
    connect(timer, &QTimer::timeout, page, [this,state,recent] {
        state->setText(taskStatus_ ? taskStatus_->text() : QString("正在读取当前状态…"));
        if (logs_) {
            const auto text=logs_->toPlainText().right(5000);
            if (recent->toPlainText()!=text) {
                recent->setPlainText(text);
                recent->verticalScrollBar()->setValue(recent->verticalScrollBar()->maximum());
            }
        }
    });
    timer->start();
    return page;
}
QWidget *Window::capturePage() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    auto hero = new QFrame;
    hero->setObjectName("classicCard");
    auto top = new QHBoxLayout(hero);
    top->setContentsMargins(16, 14, 16, 14);
    auto icon = new QLabel;
    icon->setPixmap(QIcon(root_ + "/icons/icon.png").pixmap(36, 36));
    top->addWidget(icon);
    auto labels = new QVBoxLayout;
    labels->addWidget(new QLabel(product::title));
    engineStatus_ = new QLabel("任务引擎正在加载…");
    engineStatus_->setObjectName("caption");
    labels->addWidget(engineStatus_);
    auto startupHint = new QLabel("在双机设置右上角“开始／停止”连接或断开设备；副本任务可在任务页直接开始。");
    startupHint->setObjectName("caption");
    startupHint->setWordWrap(true);
    labels->addWidget(startupHint);
    top->addLayout(labels, 1);
    top->addWidget(manualScreenshotButton("capturePageScreenshot", hero));
    top->addWidget(action("刷新", this, [this] { scanDevices(); }));
    layout->addWidget(hero);
    banner_ = new QLabel("点击“开始”自动连接设备并启用实时任务；副本等任务可在任务页直接开始。");
    banner_->setObjectName("caption");
    banner_->setWordWrap(true);
    layout->addWidget(banner_);
    banner_->hide();
    auto columns = new QHBoxLayout;
    columns->setSpacing(12);
    auto add = [&](QString title, QString text, int stretch) {
        auto column = new QVBoxLayout;
        column->setSpacing(8);
        column->addWidget(new QLabel(title));
        auto list = new QListWidget;
        list->setStyleSheet("QListWidget { border:0; background:transparent; }");
        list->addItem(text);
        list->setCurrentRow(0);
        auto box = new QFrame;
        box->setObjectName("classicCard");
        auto contents = new QVBoxLayout(box);
        contents->setContentsMargins(16, 16, 16, 16);
        if (stretch == 2) {
            auto search = new QLineEdit;
            search->setPlaceholderText("搜索窗口标题或程序名称");
            search->setClearButtonEnabled(true);
            search->addAction(classic::fluentIcon("Search"), QLineEdit::TrailingPosition);
            contents->addWidget(search);
            connect(search, &QLineEdit::textChanged, this, [list](const QString &text) {
                for (int i = 0; i < list->count(); ++i)
                    list->item(i)->setHidden(!list->item(i)->text().contains(text, Qt::CaseInsensitive));
            });
        }
        contents->addWidget(list, 1);
        column->addWidget(box, 1);
        columns->addLayout(column, stretch);
        return list;
    };
    homeDevices_ = add("选择窗口", "外部采集 · 等待启动连接线程", 2);
    add("截图方式", "ExternalCapture", 1);
    add("选择交互方式", "HardwareHID", 1);
    layout->addLayout(columns, 1);
    layout->addWidget(new QLabel("开发工具"));
    auto tools = new QFrame;
    tools->setObjectName("classicCard");
    auto bar = new QHBoxLayout(tools);
    bar->setContentsMargins(12, 12, 12, 12);
    bar->addWidget(action("导出日志", this, [this] {
        auto file = QFileDialog::getSaveFileName(this, "导出运行日志", "OKWW-native.log", "日志 (*.log)");
        if (!file.isEmpty()) {
            QSaveFile out(file);
            if (out.open(QIODevice::WriteOnly)) {
                out.write(logs_->toPlainText().toUtf8());
                if (!out.commit())
                    log("导出日志失败");
            }
        }
    }));
    for (const auto &entry :
         {qMakePair(QString("安装目录"), root_), qMakePair(QString("截图目录"), data_ + "/screenshots"),
          qMakePair(QString("日志目录"), data_ + "/logs")})
        bar->addWidget(action(entry.first, this, [path = entry.second] {
            QDir().mkpath(path);
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        }));
    bar->addWidget(action("查看日志", this, [this] { navigate("logs"); }));
#ifdef OKWW_NATIVE_ONLY
    bar->addWidget(action("文字识别", this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "识别已保存的截图", data_ + "/screenshots",
                                                       "图像 (*.png *.jpg *.jpeg *.bmp)");
        if (path.isEmpty())
            return;
        runAsync(
            [this, path] {
                auto model = root_ + "/assets/ocr/ppocrv5";
                if (!QFile::exists(model + "/det/det.onnx"))
                    model = root_ + "/.venv/Lib/site-packages/onnxocr/models/ppocrv5";
                runtime::Ocr ocr(model);
                QJsonArray lines;
                for (const auto &line : ocr.read(runtime::readImage(path)))
                    lines.append(line.text);
                return QJsonObject{{"lines", lines}};
            },
            [this](auto result) {
                QStringList lines;
                for (auto v : result["lines"].toArray())
                    lines << v.toString();
                QMessageBox::information(this, "OCR 识别结果",
                                         lines.isEmpty() ? "未识别到文字" : lines.join('\n'));
            });
    }));
#endif
    bar->addStretch();
    layout->addWidget(tools);
    return page;
}
QWidget *Window::globalGroupPage(const QString &id, const QString &title) {
    auto content = new QWidget;
    auto l = new QVBoxLayout(content);
    l->setContentsMargins(16, 16, 16, 16);
    l->setSpacing(12);
    l->addWidget(heading(title));
    auto description = new QLabel;
    description->setWordWrap(true);
    description->setObjectName("caption");
    l->addWidget(description);
    globalDescriptions_[id] = description;
    auto fields = new QWidget;
    fields->setLayout(new QVBoxLayout);
    l->addWidget(fields);
    l->addStretch();
    globalPages_[id] = fields;
    return scrolled(content);
}
QWidget *Window::aboutPage() { return buildClassicAbout(); }
void Window::renderTaskCards(bool trigger) {
    auto host = trigger ? triggerForm_ : taskForm_;
    auto layout = qobject_cast<QVBoxLayout *>(host->layout());
    QSet<QString> present;
    for (auto value : catalog_["tasks"].toArray()) {
        auto task = value.toObject();
        if (task["trigger"].toBool() != trigger)
            continue;
        const auto id = task["id"].toString();
        present.insert(id);
        auto card = taskCards_.value(id);
        if (!card) {
            card = new classic::ExpandCard(task["name"].toString(), task["description"].toString());
            card->setCompactHeader();
            card->setObjectName("task-" + id);
            taskCards_[id] = card;
            layout->insertWidget(layout->count() - 1, card);
            if (trigger) {
                auto toggle = new classic::Switch;
                toggle->setProperty("triggerSwitch", true);
                toggle->setFixedWidth(110);
                toggle->setAccessibleName("启用" + task["name"].toString());
#ifdef OKWW_NATIVE_ONLY
                if(id=="AutoCombatTask"){
                    toggle->setParent(card);toggle->hide();
                    card->actions->addWidget(triggerBattleChoices(card));
                }else
#endif
                card->actions->addWidget(toggle);
                triggerSwitches_[id] = toggle;
                connect(toggle, &QAbstractButton::toggled, this, [this, id](bool on) {
                    ++pendingFieldWrites_;
                    send({{"op", "trigger"}, {"task", id}, {"enabled", on}}, [this, id, on](auto) {
                        --pendingFieldWrites_;
#ifdef OKWW_NATIVE_ONLY
                        if(id=="AutoCombatTask"){
                            // This switch also changed the inherited battle
                            // default. Reload its effective value before enqueue.
                            ++pendingFieldWrites_;
                            send({{"op","catalog"}},[this](auto next){
                                --pendingFieldWrites_;setCatalog(next);
                                if(workspaceId_=="endgame"&&refreshEndgame_)refreshEndgame_();
                                if(refreshTriggerBattle_)refreshTriggerBattle_();
                            },[this](const QString &error){
                                --pendingFieldWrites_;log("重新读取全局战斗配置失败："+error);
                            });
                            return;
                        }
#endif
                        QJsonArray items;
                        for (auto v : catalog_["tasks"].toArray()) {
                            auto object = v.toObject();
                            if (object["id"] == id)
                                object["enabled"] = on;
                            items.append(object);
                        }
                        catalog_["tasks"] = items;
                        if (auto card = taskCards_.value(id))
                            if (auto status = card->body()->findChild<QLabel *>("configSaveStatus"))
                                status->setText("开关状态已自动保存");
                    }, [this, id](const QString &error) {
                        --pendingFieldWrites_;
                        if (auto card = taskCards_.value(id))
                            if (auto status = card->body()->findChild<QLabel *>("configSaveStatus"))
                                status->setText("保存失败：" + error);
                    });
                });
            } else {
                auto pauseButton = action("暂停", this, [this] { stopTask(); });
                pauseButton->setToolTip("暂停当前任务并释放按键，实时触发继续运行；点击开始重新执行此任务。");
                auto stop = action("停止", this, [this] { stopTask(); });
                stop->setToolTip("结束当前任务并释放按键，实时触发继续运行。停止线程请到双机设置。");
                stop->setObjectName("primary");
                auto run = action("开始", this, [this, id] {
                    if (pendingStart_ && pendingStart_->task == id)
                        stopTask();
                    else
                        startTask(id);
                }, true);
                classic::setFluentIcon(pauseButton, "Pause");
                classic::setFluentIcon(stop, "Stop");
                classic::setFluentIcon(run, "Play", true);
                for (auto control : {pauseButton, stop, run}) {
                    control->setObjectName("taskAction");
                    control->setProperty("compactTask", true);
                    control->setFixedSize(76, 32);
                    control->setIconSize({14, 14});
                }
                run->setProperty("taskActionRole", "run");
                pauseButton->setProperty("taskActionRole", "pause");
                stop->setProperty("taskActionRole", "stop");
                card->actions->addWidget(pauseButton);
                card->actions->addWidget(stop);
                card->actions->addWidget(run);
                taskStarts_[id] = run;
                taskStops_[id] = stop;
                taskPauses_[id] = pauseButton;
#ifdef OKWW_NATIVE_ONLY
                auto plan = new QToolButton;
                plan->setObjectName("taskSchedule");
                plan->setFixedSize(32, 32);
                classic::setFluentIcon(plan, "Calendar");
                plan->setToolTip("定时计划");
                plan->setAccessibleName("为此任务设置定时计划");
                connect(plan, &QToolButton::clicked, this,
                        [this, id, task] { editSchedules(id, task["name"].toString()); });
                card->actions->addWidget(plan);
#endif
            }
        }
        card->setText(task["name"].toString(), task["description"].toString());
        card->setProperty("taskSearchText", task["name"].toString() + ' ' + task["description"].toString());
        if (auto toggle = triggerSwitches_.value(id)) {
            QSignalBlocker blocker(toggle);
            toggle->setChecked(task["enabled"].toBool());
        }
        if (auto start = taskStarts_.value(id)) {
            const bool supported = !task.contains("native_supported") || task["native_supported"].toBool();
            start->setProperty("taskSupported", supported);
            start->setEnabled(supported);
        }
        auto fields = task["fields"].toArray();
        if (id == "TowerTask" || id == "WastesTask" || id == "MatrixTask") {
            QString mode;
            for (auto value : fields)
                if (value.toObject()["key"] == "Battle Start Mode") mode=value.toObject()["value"].toString();
            if (mode == "inherit" || mode == "recognition" || mode == "forced_f" || mode == "off") {
                QJsonArray visible;
                for (auto value : fields) {
                    const auto key=value.toObject()["key"].toString();
                    if (key != "Start with F" && key != "Auto Combat") visible.append(value);
                }
                fields=visible;
            }
        }
        card->body()->setProperty("autoSaveFields", trigger);
        const auto schema = [](QJsonArray fields) {
            QJsonArray result;
            for (auto value : fields) {
                auto field = value.toObject();
                field.remove("value");
                result.append(field);
            }
            return result;
        };
        const bool editing = trigger && qApp->focusWidget() && card->body()->isAncestorOf(qApp->focusWidget());
        const bool keepEditors = editing && card->body()->layout() && !card->property("forceFieldsRefresh").toBool() &&
            schema(card->property("fields").toJsonArray()) == schema(fields);
        if (keepEditors) card->setProperty("fields", fields);
        if (!keepEditors && (card->property("fields").toJsonArray() != fields || !card->body()->layout() ||
                             card->property("forceFieldsRefresh").toBool())) {
            card->setProperty("forceFieldsRefresh", false);
            buildFields(card->body(), fields, [this, id](QString key, QJsonValue v) {
                auto status = taskCards_.value(id)->body()->findChild<QLabel *>("configSaveStatus");
                if (status) status->setText("正在保存…");
                ++pendingFieldWrites_;
                send({{"op", "task_config"}, {"task", id}, {"key", key}, {"value", v}},
                     [this, id](auto c) {
                         --pendingFieldWrites_;
                         setCatalog(c);
                         if (auto card = taskCards_.value(id))
                             if (auto status = card->body()->findChild<QLabel *>("configSaveStatus")) {
                                 bool incomplete = false;
                                 for (auto input : card->body()->findChildren<QPlainTextEdit *>())
                                     incomplete |= input->property("autoSaveInvalid").toBool();
                                 status->setText(incomplete ? "有效配置已保存；部分输入不完整，尚未保存。"
                                     : id.startsWith("script:") && automation_
                                         ? "配置已自动保存，下一次触发时使用新参数。" : "配置已自动保存");
                             }
                     },
                     [this, id](const QString &error) {
                         --pendingFieldWrites_;
                         if (auto card = taskCards_.value(id))
                             if (auto status = card->body()->findChild<QLabel *>("configSaveStatus"))
                                 status->setText("保存失败：" + error);
                     });
            });
            card->setProperty("fields", fields);
            auto content = qobject_cast<QVBoxLayout *>(card->body()->layout());
            auto reset = new QWidget;
            auto row = new QHBoxLayout(reset);
            row->addWidget(new QLabel("操作"));
            row->addStretch();
            row->addWidget(action("重置配置", this, [this, id] {
                taskCards_.value(id)->setProperty("forceFieldsRefresh", true);
                send({{"op", "reset_config"}, {"group", id}}, [this](auto c) { setCatalog(c); });
            }));
            content->insertWidget(std::max(0, content->count() - 1), reset);
        }
    }
    const auto ids = taskCards_.keys();
    for (const auto &id : ids) {
        bool belongs = false;
        for (auto v : catalog_["tasks"].toArray())
            if (v.toObject()["id"] == id && v.toObject()["trigger"].toBool() == trigger)
                belongs = true;
        if (!belongs && !present.contains(id) &&
            ((trigger && triggerSwitches_.contains(id)) || (!trigger && taskStarts_.contains(id)))) {
            auto card = taskCards_.take(id);
            card->deleteLater();
            taskStarts_.remove(id);
            taskStops_.remove(id);
            taskPauses_.remove(id);
            triggerSwitches_.remove(id);
        }
    }
    if (!trigger) {
        auto search = findChild<QLineEdit *>("taskSearch");
        const auto query = search ? search->text().trimmed() : QString{};
        int visible = 0;
        for (const auto &id : present) {
            auto card = taskCards_.value(id);
            const auto text = card->property("taskSearchText").toString();
            const bool matches = query.isEmpty() || text.contains(query, Qt::CaseInsensitive);
            card->setVisible(matches);
            visible += matches;
        }
        if (auto count = findChild<QLabel *>("taskCount"))
            count->setText(query.isEmpty() ? QString("%1 项任务").arg(present.size())
                                          : QString("%1 / %2 项").arg(visible).arg(present.size()));
        if (auto empty = findChild<QLabel *>("tasksEmpty")) empty->setVisible(!visible);
    }
    refreshTaskActions();
#ifdef OKWW_NATIVE_ONLY
    if (!trigger) {
        auto list = pages_->findChild<QListWidget *>("scheduleTasks");
        if (list) {
            auto old = list->currentItem()
                           ? list->currentItem()->data(Qt::UserRole).toJsonObject()["id"].toString()
                           : QString{};
            list->clear();
            for (auto v : catalog_["tasks"].toArray()) {
                auto task = v.toObject();
                if (task["trigger"].toBool())
                    continue;
                auto item = new QListWidgetItem(task["name"].toString(), list);
                item->setData(Qt::UserRole, task);
                if (task["id"] == old)
                    list->setCurrentItem(item);
            }
            if (list->currentRow() < 0)
                list->setCurrentRow(0);
        }
    }
#endif
}
void Window::refreshTaskActions() {
    const bool editable = engineReady_ && !pendingStart_;
    for (auto card : taskCards_)
        card->body()->setEnabled(editable);
    for (auto toggle : triggerSwitches_)
        toggle->setEnabled(editable);
    if (globalForm_)
        globalForm_->setEnabled(editable);
    for (auto host : globalPages_)
        host->setEnabled(editable);
    if (deviceSettings_)
        deviceSettings_->setEnabled(!busy_ && !pendingStart_ && !stopRequested_ && !stoppingDevices_);
    for (const auto &page : {QString("characters")})
        if (pages_ && pageIndices_.contains(page))
            pages_->widget(pageIndices_[page])->setEnabled(!pendingStart_);
    for (auto it = taskStarts_.begin(); it != taskStarts_.end(); ++it) {
        const bool active = automation_ && currentTask_ == it.key();
        const bool preparing = pendingStart_ && pendingStart_->task == it.key();
        it.value()->setVisible(!active);
        const auto supported = it.value()->property("taskSupported");
        it.value()->setEnabled(preparing || (!busy_ && !pendingStart_ &&
                                            (!supported.isValid() || supported.toBool())));
        it.value()->setText(preparing ? "取消启动" : "开始");
        it.value()->setFixedWidth(preparing ? 100 : 76);
        const QString role = preparing ? "cancel" : "run";
        if (it.value()->property("taskActionRole").toString() != role) {
            it.value()->setProperty("taskActionRole", role);
            it.value()->style()->unpolish(it.value());
            it.value()->style()->polish(it.value());
        }
        it.value()->setToolTip(preparing ? "再次点击或按快捷键取消准备，不会在取消后运行任务。"
                                        : "自动连接设备，再运行此任务。");
        classic::setFluentIcon(it.value(), preparing ? "Cancel" : "Play", !preparing);
        it.value()->setIconSize({14, 14});
        taskStops_.value(it.key())->setVisible(active);
        taskPauses_.value(it.key())->setVisible(active);
        auto card = taskCards_.value(it.key());
        const QString state = active ? "running" : preparing ? "preparing" : "idle";
        if (card->property("taskState").toString() != state) {
            card->setProperty("taskState", state);
            card->style()->unpolish(card);
            card->style()->polish(card);
            card->update();
        }
        if (auto variant = card->findChild<QLabel *>("taskVariant")) {
            const auto text = active ? "运行中" : preparing ? "准备中" : variant->property("defaultText").toString();
            variant->setText(text);
            variant->setVisible(!text.isEmpty());
        }
    }
    if(refreshDailyRun_)refreshDailyRun_();
#ifdef OKWW_NATIVE_ONLY
    if(refreshEndgameRun_)refreshEndgameRun_();
#endif
    refreshTaskInfo();
#ifdef OKWW_NATIVE_ONLY
    if(refreshTriggerBattle_)refreshTriggerBattle_();
#endif
}
void Window::renderGlobalCards() {
    for (auto value : catalog_["globals"].toArray()) {
        auto group = value.toObject();
        const auto id = group["id"].toString();
        auto host =
            (id == "Basic Options" || id == "Monthly Card Config" || id == "Cloud Game") ? globalForm_ : globalPages_.value(id);
        if (!host)
            continue;
        auto card = globalCards_.value(id);
        if (!card) {
            card = new classic::ExpandCard(group["name"].toString(), group["description"].toString());
            card->setHeaderIcon(id == "Basic Options" ? "Game" : "Info");
            card->body()->setProperty("boldLabels", id != "Basic Options");
            globalCards_[id] = card;
            qobject_cast<QVBoxLayout *>(host->layout())->addWidget(card);
            card->setExpanded(true);
            if (id == "Monthly Card Config")
                card->setExpanded(false);
            if (id != "Basic Options" && id != "Monthly Card Config" && id != "Cloud Game") {
                card->findChild<QWidget *>("cardHeader")->hide();
                card->setObjectName("configContentFrame");
            }
        }
        if (auto description = globalDescriptions_.value(id)) {
            description->setText(group["description"].toString());
            description->setVisible(!description->text().isEmpty());
        }
        const auto fields = group["fields"].toArray();
        if (card->property("fields").toJsonArray() != fields || !card->body()->layout()) {
            buildFields(card->body(), fields, [this, id](QString key, QJsonValue value) {
                send({{"op", "global_config"}, {"group", id}, {"key", key}, {"value", value}},
                     [this](auto c) { setCatalog(c); });
            });
            card->setProperty("fields", fields);
            auto content = qobject_cast<QVBoxLayout *>(card->body()->layout());
            auto reset = new QWidget;
            auto row = new QHBoxLayout(reset);
            row->addWidget(new QLabel("操作"));
            row->addStretch();
            row->addWidget(action("重置配置", this, [this, id] {
                send({{"op", "reset_config"}, {"group", id}}, [this](auto c) { setCatalog(c); });
            }));
            content->insertWidget(std::max(0, content->count() - 1), reset);
        }
    }
}
} // namespace okww
