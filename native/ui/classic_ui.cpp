#include "daily_task_routes.hpp"
#include "control_theme.hpp"
#include "classic_ui.hpp"
#include "popup_combo.hpp"
#include "app_info.hpp"
#ifdef OKWW_NATIVE_ONLY
#include "nebula.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <QUrlQuery>
namespace okww::classic {
QUrl workshopFeedbackUrl(const QJsonObject &entry) {
    QStringList missing;
    for (const auto &name : entry["unsupported_members"].toArray())
        missing.append(name.toString());
    const QStringList lines{
        "请协助更新以下工坊队伍的适配。", "",
        "软件：" + product::title,
        "软件版本：" + product::version,
        "队伍：" + entry["team_display"].toString(entry["team"].toString()),
        "角色标识：" + entry["team"].toString(),
        "方案：" + entry["name_display"].toString(entry["name"].toString()),
        "方案作者：" + entry["author"].toString(),
        "方案版本：" + entry["version"].toString(),
        "待适配角色：" + (missing.isEmpty() ? QString("请核对该方案所需的角色与接口") : missing.join("、"))};
    QUrl url;
    url.setScheme("mailto");
    url.setPath(product::supportEmail);
    QUrlQuery query;
    query.addQueryItem("subject", "OK-WW双机版：工坊队伍适配请求");
    query.addQueryItem("body", lines.join("\r\n"));
    url.setQuery(query);
    return url;
}

namespace {
class ChineseUi final : public QTranslator {
  public:
    using QTranslator::QTranslator;
    bool isEmpty() const override { return false; }
    QString translate(const char *, const char *source, const char *, int) const override {
        static const QHash<QString, QString> labels{
            {"OK", "确定"}, {"&OK", "确定"}, {"Cancel", "取消"}, {"&Cancel", "取消"},
            {"Save", "保存"}, {"&Save", "保存"}, {"Save All", "全部保存"}, {"Open", "打开"},
            {"&Open", "打开"}, {"Close", "关闭"}, {"&Close", "关闭"}, {"Yes", "是"},
            {"&Yes", "是"}, {"No", "否"}, {"&No", "否"}, {"Apply", "应用"},
            {"Reset", "重置"}, {"Restore Defaults", "恢复默认"}, {"Discard", "不保存"},
            {"Retry", "重试"}, {"Abort", "中止"}, {"Ignore", "忽略"}, {"Help", "帮助"},
            {"&Undo", "撤销"}, {"&Redo", "重做"}, {"Cu&t", "剪切"}, {"&Copy", "复制"},
            {"&Paste", "粘贴"}, {"Delete", "删除"}, {"Select All", "全选"}, {"Select &All", "全选"},
            {"File name:", "文件名："}, {"Files of type:", "文件类型："}, {"Look in:", "位置："},
            {"Back", "返回"}, {"Forward", "前进"}, {"Parent Directory", "上级目录"},
            {"Create New Folder", "新建文件夹"}, {"List View", "列表视图"}, {"Detail View", "详细视图"},
            {"Name", "名称"}, {"Size", "大小"}, {"Type", "类型"}, {"Date Modified", "修改日期"},
            {"Show hidden files", "显示隐藏文件"}, {"&Rename", "重命名"}, {"&Delete", "删除"}};
        return labels.value(QString::fromUtf8(source));
    }
};
} // namespace
void installChineseUi() {
    if (qApp->property("chineseUiInstalled").toBool())
        return;
    QLocale::setDefault(QLocale(QLocale::Chinese, QLocale::China));
    qApp->installTranslator(new ChineseUi(qApp));
    qApp->setProperty("chineseUiInstalled", true);
}
QVBoxLayout *dialogLayout(QDialog &dialog, const QString &title, const QString &description,
                          QSize preferred) {
    dialog.setWindowTitle(title);
    dialog.setProperty("designedDialog", true);
    dialog.setSizeGripEnabled(true);
    const auto screen = dialog.screen() ? dialog.screen()->availableGeometry().size() : QSize(1280, 800);
    dialog.resize(preferred.boundedTo(screen - QSize(60, 80)));
    auto layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(16);
    auto heading = new QLabel(title);
    heading->setObjectName("dialogTitle");
    heading->setWordWrap(true);
    layout->addWidget(heading);
    if (!description.isEmpty()) {
        auto note = new QLabel(description);
        note->setObjectName("caption");
        note->setWordWrap(true);
        layout->addWidget(note);
    }
    return layout;
}
void polishForm(QFormLayout *form) {
    form->setContentsMargins(18, 18, 18, 18);
    form->setHorizontalSpacing(22);
    form->setVerticalSpacing(14);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
}
QPixmap characterPortrait(const QString &root, const QString &id) {
    static const QHash<QString, QString> aliases{{"buling", "douling"}, {"lynae", "linnai"},
        {"sigrika", "xigelika"}, {"yangyang: xuanling", "yangyangsp"},
        {"yangyang:_xuanling", "yangyangsp"}, {"luuk herssen", "luhesi"},
        {"xiangli yao", "xiangliyao"}, {"havocrover", "rover"}};
    static QHash<QString, QHash<QString, QString>> files;
    static QHash<QString, QPixmap> images;
    if (!files.contains(root)) {
        auto &names = files[root];
        QDir directory(root + "/native/resources/portraits");
        for (const auto &name : directory.entryList({"*.png"}, QDir::Files))
            names.insert(QFileInfo(name).completeBaseName().toCaseFolded(), directory.filePath(name));
    }
    const auto name = aliases.value(id.trimmed().toCaseFolded(), id.trimmed().toCaseFolded());
    const auto key = root + '/' + name;
    if (!images.contains(key)) {
        const auto path = files[root].value(name);
        images.insert(key, path.isEmpty() ? QPixmap{} : QPixmap(path));
    }
    return images.value(key);
}
void paintPortrait(QPainter &p, const QRectF &rect, const QPixmap &image, const QString &fallback,
                   const QPalette &palette) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const auto base = qApp->palette().color(QPalette::Base);
    p.setBrush(base.lightness() < 128 ? base.lighter(122) : base.darker(104));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(rect, 8, 8);
    if (!image.isNull()) {
        QSizeF size = image.size();
        size.scale(rect.adjusted(2, 2, -2, -2).size(), Qt::KeepAspectRatio);
        QRectF target(QPointF{}, size);
        target.moveCenter(rect.center());
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawPixmap(target, image, image.rect());
    } else {
        p.setPen(palette.color(QPalette::Highlight));
        auto font = p.font();
        font.setPixelSize(int(rect.height() * .4));
        font.setWeight(QFont::DemiBold);
        p.setFont(font);
        p.drawText(rect, Qt::AlignCenter, fallback.left(1).isEmpty() ? "?" : fallback.left(1));
    }
    p.restore();
}
ComboBox::ComboBox(QWidget *parent):QComboBox(parent){configureComboPopup(*this);}
void ComboBox::showPopup(){
    if (!count()) return;
    prepareComboPopup(*this);
    QComboBox::showPopup();
    positionComboPopup(*this);
}
QWidget *sliderEditor(QAbstractSpinBox *number, bool logarithmic) {
    auto integer = qobject_cast<QSpinBox *>(number);
    auto decimal = qobject_cast<QDoubleSpinBox *>(number);
    if (!integer && !decimal)
        return number;
    const double low = integer ? integer->minimum() : decimal->minimum();
    const double high = integer ? integer->maximum() : decimal->maximum();
    if (high <= low || (logarithmic && low <= 0))
        return number;
    auto wrapper = new QWidget;
    wrapper->setObjectName("numericEditor");
    auto layout = new QHBoxLayout(wrapper);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto slider = new QSlider(Qt::Horizontal, wrapper);
    slider->setObjectName(number->objectName() + "-slider");
    slider->setAccessibleName(number->accessibleName());
    slider->setToolTip("拖动快速调整，也可在右侧精确输入数值");
    slider->setMinimumWidth(90);
    const int steps = integer ? int(high - low) : 10000;
    slider->setRange(0, steps);
    slider->setPageStep(std::max(1, steps / 20));
    const auto position = [=](double value) {
        const double fraction = logarithmic ? std::log(value / low) / std::log(high / low)
                                            : (value - low) / (high - low);
        return int(std::lround(std::clamp(fraction, 0.0, 1.0) * steps));
    };
    slider->setValue(position(integer ? integer->value() : decimal->value()));
    const auto sync = [=](double value) {
        QSignalBlocker blocker(slider);
        slider->setValue(position(value));
    };
    if (integer)
        QObject::connect(integer, &QSpinBox::valueChanged, wrapper, sync);
    else
        QObject::connect(decimal, &QDoubleSpinBox::valueChanged, wrapper, sync);
    const auto commit = [number] {
        QMetaObject::invokeMethod(number, "editingFinished", Qt::QueuedConnection);
    };
    QObject::connect(slider, &QSlider::valueChanged, wrapper, [=](int value) {
        const double fraction = double(value) / steps;
        const double target = logarithmic ? low * std::pow(high / low, fraction)
                                          : low + fraction * (high - low);
        if (integer)
            integer->setValue(int(std::lround(target)));
        else
            decimal->setValue(target);
        if (!slider->isSliderDown())
            commit();
    });
    QObject::connect(slider, &QSlider::sliderReleased, number, commit);
    number->setMinimumWidth(130);
    number->setMaximumWidth(170);
    layout->addWidget(slider, 1);
    layout->addWidget(number);
    return wrapper;
}
void AspectImageLabel::paintEvent(QPaintEvent *event) {
    const auto image = pixmap();
    if (image.isNull()) {
        QLabel::paintEvent(event);
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF bounds(contentsRect());
    QSizeF size(image.size());
    size.scale(bounds.size(), Qt::KeepAspectRatio);
    const QRectF target(bounds.x() + (bounds.width() - size.width()) / 2,
                        bounds.y() + (bounds.height() - size.height()) / 2, size.width(), size.height());
    painter.drawPixmap(target, image, QRectF(image.rect()));
}
QIcon fluentIcon(const QString &name, bool dark) {
    static QHash<QString, QIcon> cache;
    const auto key = (dark ? QStringLiteral("dark/") : QStringLiteral("light/")) + name;
    if (!cache.contains(key)) {
        QIcon result;
        for (int size : {10, 12, 16, 20, 24, 32, 40, 48, 60, 64})
            result.addFile(QString(":/classic-fluent/%1/%2.png").arg(key).arg(size), {size, size});
        cache.insert(key, result);
    }
    return cache.value(key);
}
void setFluentIcon(QAbstractButton *button, const QString &name, bool primary) {
    button->setProperty("fluentIcon", name);
    button->setProperty("fluentPrimary", primary);
    button->setIcon(fluentIcon(name, (primary || button->property("primary").toBool())
                                         ? qApp->palette().color(QPalette::HighlightedText).lightness() > 128
                                         : button->palette().color(QPalette::Window).lightness() < 128));
    button->setIconSize({16, 16});
}
void refreshFluentIcons(QWidget *root, bool dark) {
    for (auto action : root->findChildren<QAction *>()) {
        const auto name = action->property("fluentIcon").toString();
        if (!name.isEmpty()) action->setIcon(fluentIcon(name, dark));
    }
    for (auto button : root->findChildren<QAbstractButton *>()) {
        const auto name = button->property("fluentIcon").toString();
        if (!name.isEmpty())
            button->setIcon(fluentIcon(
                name, (button->property("fluentPrimary").toBool() || button->property("primary").toBool() || button->objectName() == "primary")
                          ? qApp->palette().color(QPalette::HighlightedText).lightness() > 128
                          : dark));
    }
    for (auto label : root->findChildren<QLabel *>()) {
        const auto name = label->property("fluentIconLabel").toString();
        if (!name.isEmpty())
            label->setPixmap(fluentIcon(name, dark).pixmap(16, 16));
    }
}
void setActionIcon(QAbstractButton *button) {
    static const QHash<QString, QString> names{{"截图", "Zoom"},
                                               {"刷新", "Sync"},
                                               {"刷新设备", "Sync"},
                                               {"开始", "Play"},
                                               {"开始(F9)", "Play"},
                                               {"暂停", "Pause"},
                                               {"暂停(F9)", "Pause"},
                                               {"停止", "Stop"},
                                               {"启动线程 / 应用配置", "Play"},
                                               {"终止线程", "Pause"},
                                               {"保存设置", "Save"},
                                               {"测试移动 ↘ 40 px", "Send"},
                                               {"开启画面预览", "View"},
                                               {"关闭画面预览", "View"},
                                               {"独立预览窗口", "Link"},
                                               {"紧急停止键鼠", "Cancel"},
                                               {"导出日志", "Feedback"},
                                               {"安装目录", "Folder"},
                                               {"截图目录", "Folder"},
                                               {"日志目录", "Folder"},
                                               {"查看日志", "CommandPrompt"},
                                               {"OCR", "Search"},
                                               {"检测设备", "Search"},
                                               {"读取支持的参数", "Info"},
                                               {"检测串口", "Search"},
                                               {"检测 USB 盒子", "Search"},
                                               {"导入原生队伍", "Download"},
                                               {"新建队伍", "Add"},
                                               {"导出选中队伍", "Share"},
                                               {"打开工坊", "BookShelf"},
                                               {"使用导入代码", "Code"},
                                               {"取消使用 / 恢复内置", "Sync"},
                                               {"保存 C++ 草稿", "Save"},
                                               {"重置配置", "Sync"},
                                               {"打开软件目录", "Folder"},
                                               {"配置选中任务的计划", "Calendar"}};
    const auto name = names.value(button->text());
    if (!name.isEmpty())
        setFluentIcon(button, name, button->objectName() == "primary");
}
void setDisclosureButton(QPushButton *button) {
    button->setObjectName("disclosure");
    button->setCheckable(true);
    const auto updateIcon = [button](bool on) {
        setFluentIcon(button, on ? "ChevronDown" : "ChevronRight");
        button->setIconSize({12, 12});
    };
    updateIcon(button->isChecked());
    QObject::connect(button, &QPushButton::toggled, button, updateIcon);
}
QIcon icon(char16_t glyph, QColor color) {
    QPixmap image(40, 40);
    image.fill(Qt::transparent);
    QPainter p(&image);
    if(glyph==0xe921 || glyph==0xe922 || glyph==0xe923 || glyph==0xe8bb){
        // Avoid missing private-use characters on a machine without MDL2.
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(color,2.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if(glyph==0xe921)p.drawLine(QPointF(8,22),QPointF(32,22));
        else if(glyph==0xe922)p.drawRect(QRectF(9,9,22,22));
        else if(glyph==0xe923){
            p.drawRect(QRectF(8,13,19,19));
            p.drawPolyline(QPolygonF{QPointF(13,9),QPointF(31,9),QPointF(31,27)});
        }else{
            p.drawLine(QPointF(10,10),QPointF(30,30)); p.drawLine(QPointF(30,10),QPointF(10,30));
        }
        p.end();
        return QIcon(image);
    }
    p.setRenderHint(QPainter::TextAntialiasing);
    QFont font("Segoe MDL2 Assets");
    font.setPixelSize(32);
    p.setFont(font);
    p.setPen(color);
    p.drawText(image.rect(), Qt::AlignCenter, QString(QChar(glyph)));
    return QIcon(image);
}
QString stylesheet(bool dark, const QColor &accent) {
    const auto &d=controls::day();
    const QString background = dark ? "#0e111b" : d.bg, card = dark ? "#1b1f30" : "#ffffff",
                  foreground = dark ? "#f1f1fa" : d.ink, muted = dark ? "#a3a8bc" : d.muted,
                  border = dark ? "#34374b" : d.line, hover = dark ? "#282541" : d.hover;
    auto result = QString(R"(
        QMainWindow, QWidget#classicRoot, QDialog { background:%1; color:%3; }
        QWidget { color:%3; font-family:'Microsoft YaHei UI','Segoe UI'; font-size:13px; }
        QWidget#navigationPanel { background:%1; border-right:1px solid %5; }
        QWidget#topNavigation { background:transparent; border:0; }
        QLabel#topProductName { font-size:14px; font-weight:700; }

        QWidget#titleBar { background:%2; border-bottom:1px solid %5; }
        QLabel { background:transparent; }
        QLabel#caption, QLabel[caption="true"], QLabel[subtleStatus="true"] { color:%4; font-size:12px; }
        QLabel#pageTitle { font-size:24px; font-weight:600; margin-bottom:4px; }
        QLabel#dialogTitle { font-size:22px; font-weight:600; }
        QLabel#detailTitle { font-size:17px; font-weight:600; }
        QLabel#cardTitle { font-size:14px; font-weight:600; }
        QLabel#metricCaption { font-size:12px; color:%4; }
        QLabel#metricValue { font-size:13px; font-weight:500; }
        QLabel#taskSymbol { background:%6; border-radius:8px; }
        QLabel#taskVariant { background:%6; border-radius:5px; padding:2px 6px; font-size:11px; font-weight:500; }
        QLabel#taskMetricValue { color:%3; font-size:15px; font-weight:600; }
        QLabel#applicationStatus { font-size:12px; color:%4; border-top:1px solid %5; background:%2; }
        QLabel#statusBadge, QLabel[statusBadge="true"] { color:%3; background:%6; border-radius:8px; padding:8px 12px; }
        QFrame#classicCard, QFrame[classicCard="true"], QGroupBox { background:%2; border:1px solid %5; border-radius:12px; }
        QFrame[taskCard="true"] { border-radius:10px; }
        QFrame[taskCard="true"][taskState="running"] { border-color:#0067c0; }
        QFrame[taskCard="true"] QWidget#cardBody { border-top:1px solid %5; }
        QGroupBox { margin-top:20px; padding:18px 16px 14px; }
        QGroupBox::title { subcontrol-origin:margin; left:16px; padding:0 4px; }
        QWidget#cardHeader, QWidget#cardBody, QWidget#configRow { background:transparent; }
        QWidget#cardHeader QLabel[cardHeading="true"] { font-size:14px; font-weight:600; }
        QWidget#cardHeader:hover { background:%6; border-radius:10px; }
        QWidget#configRow { min-height:56px; }
        QFrame#configContentFrame { border-radius:12px; }
        QLabel#sectionTitle { font-size:24px; font-weight:700; }

        QLineEdit#taskSearch { border-radius:8px; }
        QLabel#tasksEmpty { color:%4; font-size:14px; padding:32px 0; }

        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QDateEdit, QTimeEdit, QPlainTextEdit, QTextBrowser {
            background:%2; color:%3; border:1px solid %5;
            border-radius:7px; padding:7px 10px; selection-background-color:#0067c0;
        }
        QPlainTextEdit#codeEditor { font-family:'Cascadia Mono','Consolas'; font-size:13px; }
        QTextBrowser[readingPanel="true"] { border:0; border-radius:0; padding:0; background:transparent; }
        QTableWidget#workshopTable { border:0; background:transparent; }
        QTimeEdit#scheduleTime { font-size:21px; font-weight:600; padding:7px 10px; min-height:26px; }
        QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QDateEdit:focus, QTimeEdit:focus, QPlainTextEdit:focus { border:1px solid #0067c0; }
        QComboBox { combobox-popup:0; padding-right:28px; min-height:18px; }
        QComboBox::drop-down { subcontrol-origin:padding; subcontrol-position:top right;
            width:26px; border:0; border-top-right-radius:5px; border-bottom-right-radius:5px; }
        QComboBox::down-arrow { image:url(:/classic-ui/down-%7.png); width:12px; height:12px; }
        QComboBox QAbstractItemView { background:%2; border:1px solid %5; padding:4px; selection-background-color:%6; }
        QComboBox QAbstractItemView::item { min-height:28px; padding:3px 8px; }
        QSlider::groove:horizontal { height:4px; background:%5; border-radius:2px; }
        QSlider::sub-page:horizontal { background:#0067c0; border-radius:2px; }
        QSlider::handle:horizontal { width:14px; margin:-5px 0; border-radius:7px;
            background:#0067c0; border:0; }
        QSlider::handle:horizontal:hover { background:#1975c5; }
        QAbstractSpinBox { padding-right:30px; }
        QSpinBox::up-button, QDoubleSpinBox::up-button, QTimeEdit::up-button {
            subcontrol-origin:padding; subcontrol-position:top right; width:26px; border:0; }
        QSpinBox::down-button, QDoubleSpinBox::down-button, QTimeEdit::down-button {
            subcontrol-origin:padding; subcontrol-position:bottom right; width:26px; border:0; }
        QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
        QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover,
        QTimeEdit::up-button:hover, QTimeEdit::down-button:hover { background:%6; }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow, QTimeEdit::up-arrow { image:url(:/classic-ui/up-%7.png); width:12px; height:12px; }
        QSpinBox::down-arrow, QDoubleSpinBox::down-arrow, QTimeEdit::down-arrow { image:url(:/classic-ui/down-%7.png); width:12px; height:12px; }
        QDateEdit::drop-down { subcontrol-origin:padding; subcontrol-position:top right; width:26px; border:0; }
        QDateEdit::down-arrow { image:url(:/classic-ui/down-%7.png); width:12px; height:12px; }
        QListWidget { background:%2; border:1px solid %5; border-radius:12px; padding:6px; outline:0; }
        QListWidget::item { min-height:32px; padding:6px 10px; border-radius:7px; margin:2px 0; }
        QListWidget::item:selected { color:%3; background:%6; }
        QListWidget#navigation, QListWidget#bottomNavigation { background:transparent; border:0; padding:4px; }
        QListWidget#navigation::item, QListWidget#bottomNavigation::item { min-height:32px; padding:2px 12px; margin:2px 1px; border-radius:6px; }
        QListWidget[compactNavigation="true"]::item { padding:2px 10px; margin:2px 0; }
        QListWidget#navigation::item:selected, QListWidget#bottomNavigation::item:selected { background:%6; color:%3; }
        QListWidget#teamList { background:transparent; border:0; padding:4px; }
        QListWidget#teamList::item { min-height:32px; padding:2px 4px; margin:2px 0; }
        QListWidget#endgameModes { background:transparent; border:0; padding:0; }
        QListWidget#endgameTeamSlots { background:%1; border:1px solid %5; border-radius:12px; padding:3px; }
        QListWidget#queueItems { background:transparent; border:0; padding:2px; }
        QListWidget#queueItems::item { min-height:42px; padding:7px 12px; margin:3px 0; border:1px solid %5; border-radius:8px; background:%2; }
        QListWidget#queueItems::item:selected { background:%6; border:0; }
        QListWidget#queueItems::indicator { width:16px; height:16px; border:1px solid %5; border-radius:4px; background:%1; }
        QListWidget#queueItems::indicator:checked { background:#0067c0; border-color:#0067c0; image:url(:/classic-ui/check.png); }
        QScrollArea { background:transparent; border:0; }
        QScrollArea>QWidget>QWidget { background:transparent; }
        QScrollBar:vertical { background:transparent; width:10px; margin:2px; }
        QScrollBar::handle:vertical { background:%5; min-height:32px; border-radius:3px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:none; }
        QScrollBar:horizontal { background:transparent; height:10px; margin:2px; }
        QScrollBar::handle:horizontal { background:#a3adbd; min-width:32px; border-radius:3px; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width:0; }
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background:none; }

        QSplitter::handle { background:transparent; width:8px; }
        QTableWidget { background:%2; border:1px solid %5; border-radius:12px; gridline-color:%5; outline:0; selection-background-color:%6; selection-color:%3; }
        QTableWidget::item { padding:8px; border-bottom:1px solid %5; }
        QHeaderView::section { background:%1; color:%4; font-weight:600; border:0; padding:10px 8px; }
        QDialogButtonBox { border-top:1px solid %5; padding-top:14px; }
        QToolTip { background:%2; color:%3; border:1px solid %5; padding:8px; }
        QMenu { background:%2; color:%3; border:1px solid %5; padding:6px; }
        QMenu::item { border-radius:5px; padding:8px 24px; }
        QMenu::item:selected { background:%6; }
        QRadioButton { spacing:8px; min-height:28px; }

        QRadioButton#endgameRecognitionMode, QRadioButton#endgameForcedMode { min-height:72px; }

    )")
                      .arg(background, card, foreground, muted, border, hover, dark ? "dark" : "light");
    result += QString(R"(
        QLabel#remoteFullscreenHint {
            font-size:18px; font-weight:700; color:%1; background:%2;
            border:1px solid %3; border-left:4px solid %4;
            border-radius:8px; padding:12px 14px;
        }
    )").arg(dark ? "#ffd783" : "#805100", dark ? "#352c1c" : "#fff6dc",
           dark ? "#6b5525" : "#f0cf78", dark ? "#f5c65d" : "#d99400");
    if (dark) result += R"(
        QListWidget#endgameTeamSlots { background:qradialgradient(cx:0.5, cy:0.9, radius:0.85, fx:0.5, fy:0.9, stop:0 #302759, stop:0.55 #1c1e36, stop:1 #121522); }
    )";
    result.replace("#0067c0", accent.name());
    result.replace("#1975c5", accent.lighter(110).name());

    if (qApp->palette().color(QPalette::HighlightedText).lightness() < 128)
        result.replace("color:white", "color:#101010");
    result+=R"(

        QToolButton#dockToggle { border:0; padding:3px 9px; font-size:11px; }
        QLabel#statNumber { font-size:25px; font-weight:700; }
        QLabel#dockKey { font-size:13px; }
        QLabel#accentText { font-weight:600; }
        QTableWidget#dockQueue { outline:none; border:none; }
        QTableWidget#dockQueue::item { padding:4px 8px; border:0; }
        QTableWidget#dockQueue QHeaderView::section { padding:4px 8px; border:0; }
        QFrame#dockSurface QPushButton { min-height:0; padding:4px 10px; }
        QPushButton[modeSelect="true"] { text-align:left; padding:5px 14px; border-radius:9px; }
        QScrollBar:vertical { width:9px; background:transparent; margin:0; }
        QScrollBar::handle:vertical { background:#626b87; min-height:28px; border-radius:4px; }
        QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical { height:0; border:0; }
        QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical { background:none; }
        QWidget[compactFields="true"] QWidget#configRow { min-height:34px; }
    )";
    if(dark) result+=R"(

        QTableWidget#dockQueue { background:#181d2d; alternate-background-color:#1c2234; selection-background-color:#352d5c; selection-color:white; }
        QTableWidget#dockQueue QHeaderView::section { background:#252b41; color:#cdd4e8; }

        QLabel#accentText, QLabel#taskVariant { color:#d1bbff; }

        QComboBox,QSpinBox,QDoubleSpinBox,QLineEdit { background:#21283b; border-color:#404961; }
    )";
    if(dark)result+=R"(
        QWidget#titleBar { background:#171e30; border-bottom:1px solid #333c52; }
        QStackedWidget#classicPages, QWidget#workspaceBanner { background:transparent; border:0; }

        QLabel#pageTitle { font-size:24px; font-weight:700; color:#f7f7fc; margin:0; }
        QLabel#pageSub { font-size:14px; color:#bdc3d5; }
        QLabel#caption,QLabel[caption="true"] {color:#b6bdd2;}
        QLabel#detailTitle { font-size:17px; font-weight:650; color:#f3f4fa; }
        QLabel#statNumber { font-size:30px; font-weight:700; color:#f6f6fc; }
        QLabel#applicationStatus { border-top:1px solid rgba(115,121,163,55); background:rgba(15,20,34,120); color:#bcc1d6; font-size:12px; }
        QLabel#statFlag { background:#302e50; color:#cfc1ff; border:1px solid #5a4b8f; border-radius:7px; padding:2px 6px; font-size:11px; }
        QLabel#statFlag[online="true"] { background:#18373c; border-color:#2f766d; color:#91efcb; }
        QFrame#classicCard,QFrame[classicCard="true"] {
            background:qlineargradient(x1:0,y1:0,x2:.95,y2:1,stop:0 rgba(29,35,53,251),stop:.57 rgba(23,29,45,247),stop:1 rgba(26,31,49,247));
            border:1px solid #3d445c; border-radius:12px;
        }
        QFrame#dockSurface {
            background:qlineargradient(x1:0,y1:0,x2:1,y2:.25,stop:0 rgba(32,34,59,244),stop:.3 rgba(20,25,42,247),stop:.8 rgba(22,27,44,247),stop:1 rgba(28,29,51,243));
            border:1px solid #686283; border-radius:15px;
        }

        QTableWidget#dockQueue { background:#181e30; alternate-background-color:#1a2032; border:0; }
        QTableWidget#dockQueue QHeaderView::section { color:#d4d8e9; font-size:13px; padding:4px 9px; background:#252c43; border:0; }

        QFrame#hairline { background:#363d53; border:none; }
        QLabel#sharedLabel { border:1px solid #474762; background:#23243c; color:#d2b6ff; border-radius:8px; font-size:13px; }
        QListWidget#endgameModes { background:transparent; border:0; outline:none; padding:0; }
        QListWidget#endgameTeamSlots { background:qradialgradient(cx:.52,cy:1,radius:.83,fx:.52,fy:1,stop:0 #2c2450,stop:.68 #161a2c,stop:1 #121728);border:1px solid #343b56;border-radius:8px;outline:none; }
        QPushButton[dailyHop="true"] { text-align:left; font-size:15px; font-weight:600; padding:6px 9px; border-radius:10px; }
        QWidget#formationPresets { background:rgba(23,27,47,216);border:1px solid rgba(145,145,190,85);border-radius:11px; }
        QWidget#guidePresets QPushButton { min-height:18px; padding:4px 8px; }
QWidget#guidePresets QComboBox { min-height:18px; padding:4px 22px 4px 7px; }
QWidget#formationPresets QPushButton { min-height:18px; padding:4px 8px; }
        QWidget#formationPresets QComboBox { padding:4px 22px 4px 7px; }

        QFrame#classicCard QLabel#detailTitle { font-size:18px; font-weight:600; color:#f4f7ff; }
        QWidget#endgame QPushButton[chip="true"] { min-height:0; padding:4px 7px; font-size:12px; }
        QWidget#endgame QComboBox { min-width:0; }
        QFrame#battleStart { border:0; background:transparent; }
        QPushButton[stepper="true"] { min-height:18px; padding:0; font-size:16px; }
        QSpinBox#f2TargetRow { padding:4px 5px; font-size:15px; }
        QLabel#statNumber[estimateTone="gold"] { color:#f2cb87; }
        QLabel#statNumber[estimateTone="mint"] { color:#a0efce; }
        QLabel#fixedProtection { color:#e1d3ff;background:#302b4a;border:1px solid #5b4d86;border-radius:6px;padding:2px 6px;font-size:12px; }
        QFrame#dailyPlanUnit {
            background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #242c43,stop:1 #20263a);
            border:1px solid #434a61;border-radius:10px;
        }
        QFrame#dailyPlanUnit QLabel#cardTitle { font-size:14px; font-weight:600; color:#f2f4ff; }
        QFrame#dailyPlanUnit QLabel#caption, QWidget#dailyStep QLabel { color:#c6cce0;font-size:13px; }
        QFrame#dailyPlanUnit QLabel#dailyBudget { color:#91dec1;font-size:12px; }
        QWidget#dailyStep QSpinBox, QWidget#dailyPlan QComboBox { padding:0 3px;min-height:22px;background:#1a2032;border-radius:5px; }

        QFrame#dailyPlanUnit QToolButton[teamSegment="true"] { padding:3px 1px; font-size:13px; }

        QWidget#dailyPlanToolbar QPushButton { min-height:17px;padding:4px 7px; }
        QFrame#dailyTeamPreview,QFrame#targetSummaryCard { background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #282e46,stop:1 #1d2436); border:1px solid #424b66; border-radius:9px; }

        QFrame#keyBinding { background:#232a40; border:1px solid #434d65; border-radius:8px; }
        QLabel#keyCap { padding:4px 9px; min-width:25px; border:0; border-radius:6px;color:#eadbff;background:#3a345a;font-weight:600; }
        QLabel#keyCaption { font-size:14px; color:#e8eaf4; }
        QLabel#profileLocation { border:1px solid #424e67; border-radius:6px;padding:8px; background:#272e45; color:#cdd6f0; }

        QPlainTextEdit#logs,QPlainTextEdit#filteredLog,QPlainTextEdit#teamReadOnly,QPlainTextEdit#axisEventJson {
            background:#101525;border:1px solid #3c455e;border-radius:9px; padding:9px;
            font-family:'Cascadia Mono','Consolas','Microsoft YaHei UI';font-size:13px;color:#e2e4ec;
        }
        QListView#localFormationList,QListWidget#workshopSummaries { border:none; padding:0; background:transparent; }
        QListWidget#axisEventList { background:#171d31; border:1px solid #3d465e; border-radius:8px; padding:3px; }
        QListWidget#axisEventList::item { min-height:23px; padding:4px 8px; }
        QFrame#metricRule { background:#3b435d; border:0; border-radius:2px; }
        QSlider::groove:horizontal { height:5px; background:#3b435a; border-radius:2px; }
        QSlider::sub-page:horizontal { background:#9473ed; border-radius:2px; }
        QSlider::handle:horizontal { width:14px; margin:-5px 0; border-radius:7px; background:#b29af6; border:0; }
        QSlider::handle:horizontal:hover { background:#d6baff; }
        QLabel#targetLine { color:#c9b2ff; font-size:22px; font-weight:700; }

        QTreeWidget#echoReviewList { border:1px solid #404961; border-radius:8px; background:#171c2e; outline:none; }
        QTreeWidget#echoReviewList::item { padding:6px; }
        QWidget#daily QProgressBar { border:0;background:#313853;border-radius:4px; }
        QWidget#daily QProgressBar::chunk{ background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #6948d1,stop:1 #bd87ff);border-radius:4px; }
        QListWidget#queuePlans { border:0; background:transparent; padding:0; }
        QLabel#queueCounts { font-size:13px; color:#e8defc; font-weight:600; padding:9px 0; border-top:1px solid #373e55; }
        QPushButton[queueControl="true"] { padding:6px 9px; min-height:20px; font-size:13px; }

        QComboBox,QSpinBox,QDoubleSpinBox,QLineEdit { background:#242a3e; border:1px solid #414961; border-radius:7px; }
        QComboBox:focus,QSpinBox:focus,QDoubleSpinBox:focus,QLineEdit:focus { border:1px solid #a387fa; }

    )";
    if(!dark){
        result+=QStringLiteral(R"(
        QFrame#classicCard,QFrame[classicCard="true"] { background:#ffffff; border:1px solid %1; border-radius:12px; }
        QLabel#caption,QLabel[caption="true"] { color:%2; }
        QLabel#pageTitle { font-size:24px; font-weight:700; color:%3; margin:0; }
        QLabel#pageSub { font-size:14px; color:%2; }
        QLabel#detailTitle,QFrame#classicCard QLabel#detailTitle { font-size:18px; font-weight:600; color:%3; }
        QLabel#accentText,QLabel#taskVariant { color:%4; }
        QFrame#hairline,QFrame#metricRule { background:%1; border:none; }
        QLabel#statFlag { background:%5; color:%4; border-radius:7px; padding:3px 6px; font-size:11px; }
        QLabel#statFlag[online="true"] { background:#dff5ee; color:#106151; }
        QLabel#statNumber { font-size:30px; color:%3; }
        QLabel#statNumber[estimateTone="mint"] { color:#176146; }
        QLabel#statNumber[estimateTone="gold"] { color:#86530b; }
        QComboBox,QSpinBox,QDoubleSpinBox,QLineEdit,QPlainTextEdit { background:%6; border:1px solid %7; border-radius:7px; }
        QComboBox:focus,QSpinBox:focus,QDoubleSpinBox:focus,QLineEdit:focus { border:1px solid %8; }
        QFrame#dockSurface { background:#ffffff; border:1px solid %1; border-radius:15px; }
        QTableWidget#dockQueue { background:#ffffff; alternate-background-color:%6; selection-background-color:%5; selection-color:%3; }
        QTableWidget#dockQueue QHeaderView::section { background:%9; color:%2; font-size:13px; padding:4px 9px; }
        QFrame#keyBinding { background:%9; border:1px solid %1; border-radius:8px; }
        QLabel#keyCap { padding:4px 9px; min-width:25px; border:0; border-radius:6px; color:%4; background:%5; font-weight:600; }
        QLabel#keyCaption { font-size:14px; color:%3; }
        QLabel#profileLocation { border:1px solid %1; border-radius:6px; padding:8px; background:%6; color:%3; }
        QPlainTextEdit#logs,QPlainTextEdit#filteredLog,QPlainTextEdit#teamReadOnly,QPlainTextEdit#axisEventJson {
            background:%6; border:1px solid %1; border-radius:9px; padding:9px;
            font-family:'Cascadia Mono','Consolas','Microsoft YaHei UI';font-size:13px;color:%3;
        }
        QWidget#guidePresets QPushButton,QWidget#formationPresets QPushButton { min-height:18px; padding:4px 8px; }
        QWidget#guidePresets QComboBox,QWidget#formationPresets QComboBox { min-height:18px; padding:4px 22px 4px 7px; }
        QFrame#battleStart { border:0; background:transparent; }
        QWidget#endgame QPushButton[chip="true"] { min-height:0; padding:4px 7px; font-size:12px; }
        QListView#localFormationList,QListWidget#workshopSummaries,QListWidget#queuePlans { border:0; padding:0; background:transparent; }
        QLabel#queueCounts { font-size:13px; color:%4; font-weight:600; padding:9px 0; border-top:1px solid %1; }
        QPushButton[queueControl="true"] { padding:6px 9px; min-height:20px; font-size:13px; }
        QSlider::groove:horizontal { height:5px; background:%1; border-radius:2px; }
        QSlider::sub-page:horizontal { background:%8; border-radius:2px; }
        QSlider::handle:horizontal { width:14px; margin:-5px 0; border-radius:7px; background:%8; border:0; }
        QScrollBar::handle:vertical { background:%7; }
        QToolButton[topPage]:checked { background:%5; color:%4; }
        QComboBox QAbstractItemView { selection-background-color:%5; selection-color:%4; }
        QLineEdit, QPlainTextEdit, QAbstractSpinBox { selection-color:white; selection-background-color:%8; }
        QFrame#dailyPlanUnit, QFrame#dailyTeamPreview, QFrame#targetSummaryCard, QWidget#formationPresets {
            background:%6; border:1px solid %1; border-radius:9px;
        }
        QProgressBar { background:%9; border:0; border-radius:3px; }
        QProgressBar::chunk { background:%8; border-radius:3px; }
        QLabel#targetLine { color:%4; font-size:22px; font-weight:700; }
        QLabel#fixedProtection { color:%4; background:%5; border-radius:6px; padding:2px 6px; }
        QLabel#executionCount { color:%4; }
        QTableView, QTreeView { selection-background-color:%5; selection-color:%3; }
        QMenu::item:selected { background:%5; color:%4; }
        QWidget#dailyStep QSpinBox, QWidget#dailyPlan QComboBox { padding:0 3px; min-height:22px; border-radius:5px; }
        QPushButton[stepper="true"] { min-height:18px; padding:0; font-size:16px; }
        QSpinBox#f2TargetRow { padding:4px 5px; font-size:15px; }
        QWidget#dailyPlanToolbar QPushButton { min-height:17px; padding:4px 7px; }
        QFrame#dailyPlanUnit QToolButton[teamSegment="true"] { padding:3px 1px; font-size:13px; }
    )").arg(d.line,d.muted,d.ink,d.onTint,d.tint,d.field,d.outline,d.accent,d.surface);
    }
    result += controls::buttons(dark);
    // Keep contrast and row metrics consistent between the main view and its status panel.
    result += QStringLiteral(R"qss(
        QLabel#executionCount { color:%1; font-weight:600; }
        QLabel[dockMarker] { font-weight:600; }
        QLabel[dockMarker="0"] { color:%1; }
        QLabel[dockMarker="1"] { color:%6; }
        QProgressBar#executionProgress { border:0; border-radius:3px; background:%2; }
        QProgressBar#executionProgress::chunk { background:%3; border-radius:3px; }
        QTreeWidget#executionFlow { background:%4; border:1px solid %5; border-radius:8px; padding:3px; outline:0; }
        QTreeWidget#executionFlow::item { padding:5px; }
        QTreeWidget#executionFlow QHeaderView::section {
            background:%2; color:%6; font-size:12px; font-weight:600; padding:6px 5px;
        }
        QScrollBar::handle:horizontal, QScrollBar::handle:vertical { background:%7; }
        QScrollBar::handle:hover { background:%8; }
        QMenu::item:disabled { color:%9; }
        QToolTip { border-radius:5px; padding:6px 9px; }
    )qss").arg(dark?"#c9b6ff":d.onTint, dark?"#2b344c":d.surface, dark?"#a58afa":d.accent,
               dark?"#151c2d":d.field, dark?"#3d4863":d.line, dark?"#d3daef":d.muted,
               dark?"#5b6682":d.outline, dark?"#8794b3":d.indicator, dark?"#9faac3":d.disabledInk);
    result += QStringLiteral(R"qss(
        QWidget#titleBar QToolButton[windowCaption="true"] {
            background:%1; border-radius:0; border:0; padding:0;
        }
        QWidget#titleBar QToolButton[windowCaption="true"]:hover {background:%2;}
        QWidget#titleBar QToolButton#closeButton:hover {background:#c42b1c;color:white;}
    )qss").arg(dark?"#171e30":"#ffffff",dark?"#30394e":d.hover);
    result += QStringLiteral(R"qss(
        QLabel[dockMarker="2"] { color:%1; }
        QLabel[dockMarker="3"] { color:%2; }
    )qss").arg(dark?"#81d9c7":"#176146", dark?"#fc98b3":"#932139");
    // Slots retain the same frame and padding when there are no records.
    result += QStringLiteral(R"qss(
        QListWidget#queuePlans, QListWidget#queueItems, QListWidget#teamList, QTableWidget#workshopTable, QFrame#workshopEditorFrame {
            border:1px solid %1; background:%2; border-radius:9px; padding:4px;
        }
        QListWidget#queuePlans::viewport, QListWidget#queueItems::viewport, QListWidget#teamList::viewport,
        QTableWidget#workshopTable::viewport { background:%2; }
    )qss").arg(dark?"#424c65":d.line,dark?"#141c2c":d.field);
    result += QStringLiteral(R"qss(
        QWidget#dungeonTopTabs { background:%3; border:1px solid %4; border-radius:9px; }
        QToolButton[dailyQuickAction="true"]:enabled {
            background:%1; color:#ffffff; padding:1px 5px;
        }
        QToolButton[dailyQuickAction="true"]:enabled:hover { background:%2; }
        QToolButton[dailyQuickAction="true"][dailyQuickStop="true"]:enabled { background:#842e39; }
        QToolButton[dailyQuickAction="true"][dailyQuickStop="true"]:enabled:hover { background:#9a3744; }
        QPushButton[workshopCommand="true"] { min-height:26px; padding:1px 7px; margin:0; }
        QPushButton[workshopCommand="true"][primary="true"]:enabled { background:%1; color:white; }
    )qss").arg(dark?QString("#6746be"):QString(controls::day().accent),dark?QString("#7654cf"):QString(controls::day().accentHover),
               dark?QString("#161b2b"):QString(controls::day().field),dark?QString("#3d455e"):QString(controls::day().line));
    result += QStringLiteral(R"qss(
        QPushButton[queueQuickTile="true"] {
            background:%1; color:%2; border:1px solid %3; border-radius:7px;
            min-height:24px; padding:3px 2px; font-size:12px; font-weight:500;
        }
        QPushButton[queueQuickTile="true"]:hover:enabled,
        QPushButton[queueQuickTile="true"]:focus:enabled { background:%4; border-color:%5; }
        QPushButton[queueQuickTile="true"]:pressed:enabled { background:%4; color:%2; border-color:%5; }
        QPushButton[queueQuickTile="true"]:disabled { background:%1; color:%6; }
    )qss").arg(dark?"#1c2336":"#ffffff",dark?"#e9edf8":controls::day().ink,
               dark?"#414c65":controls::day().outline,dark?"#30315b":controls::day().tint,
               dark?"#8e7bd8":controls::day().accent,dark?"#8390a8":controls::day().disabledInk);
    return result;
}
Switch::Switch(QWidget *parent) : QAbstractButton(parent) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setFixedSize(sizeHint());
}
void Switch::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor text =
        palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText);
    const bool trigger = property("triggerSwitch").toBool();
    const QRectF track(trigger ? 2 : width() - 42, 5, 40, 20);
    const auto accent = palette().color(QPalette::Highlight);
    p.setPen(Qt::NoPen);
    QColor fill = isChecked() ? accent : palette().color(QPalette::Midlight);
    if (!isEnabled()) fill.setAlpha(125);
    else if (underMouse()) fill = controls::dark() ? fill.lighter(114) : fill.darker(110);
    if (hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange)) {
        p.setPen(QPen(controls::dark() ? QColor("#c5afff") : accent, 1.5));
        p.drawRoundedRect(track.adjusted(-1, -2, 1, 2), 12, 12);
        p.setPen(Qt::NoPen);
    }
    p.setBrush(fill);
    p.drawRoundedRect(track, 10, 10);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(track.left() + (isChecked() ? 30 : 10), 15), 7, 7);
    if(property("compactSwitch").toBool())return;
    p.setPen(text);
    p.drawText(trigger ? QRect(52, 0, 60, height()) : QRect(0, 0, 32, height()),
               Qt::AlignVCenter | (trigger ? Qt::AlignLeft : Qt::AlignRight),
               trigger ? (isChecked() ? "已启用" : "未启用") : (isChecked() ? "是" : "否"));

}
void CenteredToolButton::paintEvent(QPaintEvent *) {
    QStyleOptionToolButton option;
    initStyleOption(&option);
    QStylePainter painter(this);
    auto frame = option;
    frame.text.clear();
    frame.icon = {};
    painter.drawComplexControl(QStyle::CC_ToolButton, frame);
    const bool enabled = option.state.testFlag(QStyle::State_Enabled);
    const QSize iconBox = option.icon.isNull() ? QSize(0, 0) : option.iconSize;
    const int gap = iconBox.width() && !option.text.isEmpty() ? 4 : 0;
    const int textWidth = option.fontMetrics.horizontalAdvance(option.text);
    const int x = (width() - iconBox.width() - gap - textWidth) / 2;
    if (iconBox.width())
        option.icon.paint(&painter, QRect(QPoint(x, (height() - iconBox.height()) / 2), iconBox),
                          Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
    painter.setFont(option.font);
    const auto textRole = enabled && property("dailyQuickAction").toBool()
        ? QPalette::HighlightedText : QPalette::ButtonText;
    painter.setPen(option.palette.color(enabled ? QPalette::Active : QPalette::Disabled, textRole));
    painter.drawText(QRect(x + iconBox.width() + gap, 0, textWidth, height()), Qt::AlignCenter, option.text);
}
ExpandCard::ExpandCard(QString title, QString description, QWidget *parent) : QFrame(parent) {
    setObjectName("classicCard");
    setProperty("classicCard", true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    header_ = new QWidget;
    header_->setObjectName("cardHeader");
    header_->setAttribute(Qt::WA_StyledBackground);
    header_->setMinimumHeight(description.isEmpty() ? 50 : 70);
    header_->setCursor(Qt::PointingHandCursor);
    auto headerLayout = new QHBoxLayout(header_);
    headerLayout->setContentsMargins(16, 10, 12, 10);
    headerLayout->setSpacing(12);
    textLayout_ = new QVBoxLayout;
    textLayout_->setSpacing(3);
    title_ = new QLabel;
    title_->setProperty("cardHeading", true);
    title_->setWordWrap(true);
    title_->setMinimumWidth(120);
    description_ = new QLabel;
    description_->setObjectName("caption");
    description_->setWordWrap(true);
    textLayout_->addWidget(title_);
    textLayout_->addWidget(description_);
    headerLayout->addLayout(textLayout_, 1);
    actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(8);
    headerLayout->addLayout(actions);
    chevron_ = new CenteredToolButton;
    chevron_->setCursor(Qt::PointingHandCursor);
    chevron_->setFixedSize(30, 30);
    setFluentIcon(chevron_, "ChevronDown");
    chevron_->setIconSize({10, 10});
    chevron_->setAccessibleName("展开设置");
    headerLayout->addWidget(chevron_);
    layout->addWidget(header_);
    body_ = new QWidget;
    body_->setObjectName("cardBody");
    layout->addWidget(body_);
    body_->hide();
    for (auto object : {static_cast<QObject *>(header_), static_cast<QObject *>(title_),
                        static_cast<QObject *>(description_)})
        object->installEventFilter(this);
    connect(chevron_, &QToolButton::clicked, this, [this] { setExpanded(!expanded_); });
    setText(title, description);
}
bool ExpandCard::eventFilter(QObject *object, QEvent *event) {
    if (event->type() == QEvent::MouseButtonRelease &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        setExpanded(!expanded_);
        return true;
    }
    return QFrame::eventFilter(object, event);
}
void ExpandCard::setText(QString title, QString description) {
    setProperty("originalTitle", title);
    setAccessibleName(title);
    if (auto variant = findChild<QLabel *>("taskVariant")) {
        const QString text = title.startsWith("⭐") ? "增强" : "";
        variant->setProperty("defaultText", text);
        variant->setText(text);
        variant->setVisible(!text.isEmpty());
    }
    if (property("compactHeader").toBool()) {
        const auto originalSymbol = title.section(' ', 0, 0);
        auto visualSymbol = daily_routes::taskSymbol(property("taskId").toString());
        if(originalSymbol=="⭐"&&visualSymbol.isEmpty()){
            if(title.contains("每日"))visualSymbol="📅";
            else if(title.contains("4C"))visualSymbol="🌀";
            else if(title.contains("无音区"))visualSymbol="🌊";
            else if(title.contains("凝素"))visualSymbol="⚒️";
            else if(title.contains("模拟"))visualSymbol="🧪";
        }
        const auto symbol = visualSymbol.isEmpty()?originalSymbol:visualSymbol;
        QStringList codes;
        for (auto code : symbol.toUcs4())
            codes << QString::number(code, 16);
        const auto resource = QString(":/classic-emoji/%1/").arg(codes.join('-'));
        const auto originalCodes=originalSymbol.toUcs4();
        // Strip a leading pictogram once it already has its own icon slot.
        if (title.size() > originalSymbol.size() && !originalCodes.isEmpty() &&
            (QChar::category(originalCodes.front()) == QChar::Symbol_Other ||
             originalCodes.front() >= 0x1F000))
            title = title.mid(originalSymbol.size()).trimmed();
        QString iconName = "Game";
        if (symbol == "👥" || title.contains("队伍")) iconName = "People";
        else if (title.contains("拾取") || title.contains("收集")) iconName = "Download";
        else if (title.contains("登录") || title.contains("连接")) iconName = "Connect";
        else if (title.contains("跳过")) iconName = "Play";
        else if (title.contains("旅行") || title.contains("传送")) iconName = "Send";
        else if (title.contains("鼠标")) iconName = "Setting";
        setHeaderIcon(iconName);
        if (QFile::exists(resource+"40.png")) {
            icon_->setProperty("fluentIconLabel",QVariant());
            icon_->setPixmap(QPixmap(resource+"40.png").scaled(18,18,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        }
        icon_->setObjectName("taskSymbol");
        icon_->setFixedSize(32, 32);
        icon_->setAlignment(Qt::AlignCenter);
        icon_->installEventFilter(this);
        header_->layout()->setSpacing(12);
    }
    title_->setText(title);
    title_->setToolTip(title);
    const bool compact = property("compactHeader").toBool();
    // The hardware placeholder repeats the Chinese text in English on a second line.
    const auto summary = objectName() == "task-RemoteMouseResetTask"
        ? description.section('\n', 0, 0) : description;
    description_->setText(compact ? summary.simplified() : summary);
    description_->setToolTip(description);
    description_->setVisible(!description.isEmpty());
}
void ExpandCard::setCompactHeader() {
    if (property("compactHeader").toBool())
        return;
    setProperty("compactHeader", true);
    setProperty("taskCard", true);
    header_->setMinimumHeight(76);
    header_->layout()->setContentsMargins(16, 9, 16, 9);
    title_->setObjectName("cardTitle");
    title_->setWordWrap(false);
    title_->setMinimumWidth(0);
    title_->setMaximumWidth(QWIDGETSIZE_MAX);
    description_->setWordWrap(true);
    description_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    textLayout_->removeWidget(title_);
    auto titleRow = new QHBoxLayout;
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(8);
    titleRow->addWidget(title_);
    auto variant = new QLabel;
    variant->setObjectName("taskVariant");
    variant->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    titleRow->addWidget(variant);
    titleRow->addStretch();
    textLayout_->insertLayout(0, titleRow);
    textLayout_->setSpacing(4);
    textLayout_->setAlignment(Qt::AlignVCenter);
    chevron_->setObjectName("taskSettings");
    chevron_->setText("设置");
    chevron_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    chevron_->setFixedSize(72, 34);
    setText(title_->text(), description_->text());
}
void ExpandCard::useCenteredSettingsButton() {
    chevron_->setFixedSize(CenteredToolButton::actionSize());
    chevron_->setProperty("dailyHeaderAction", true);
    setFluentIcon(chevron_, expanded_ ? "ChevronUp" : "ChevronDown");
}
void ExpandCard::setHeaderIcon(const QString &name) {
    if (!icon_) {
        icon_ = new QLabel;
        icon_->setFixedSize(16, 16);
        qobject_cast<QHBoxLayout *>(header_->layout())->insertWidget(0, icon_);
    }
    icon_->setProperty("fluentIconLabel", name);
    icon_->setPixmap(fluentIcon(name, palette().color(QPalette::Window).lightness() < 128).pixmap(16, 16));
}
void ExpandCard::setExpanded(bool expanded) {
    if (expanded_ == expanded)
        return;
    expanded_ = expanded;
    body_->setVisible(expanded);
    setFluentIcon(chevron_, expanded ? "ChevronUp" : "ChevronDown");
    if(!chevron_->property("dailyHeaderAction").toBool())chevron_->setIconSize({10, 10});
    chevron_->setAccessibleName(expanded ? "收起设置" : "展开设置");
    if (onExpanded)
        onExpanded(expanded);
}
TitleBar::TitleBar(QMainWindow *window, const QIcon &icon) : QWidget(window), window_(window) {
    setObjectName("titleBar");
    setAttribute(Qt::WA_StyledBackground);
#ifdef OKWW_NATIVE_ONLY
    setFixedHeight(42);
#else
    setFixedHeight(60);
#endif
    auto l = new QHBoxLayout(this);
    l->setContentsMargins(12, 0, 0, 0);
#ifdef OKWW_NATIVE_ONLY
    l->setSpacing(0);
#else
    l->setSpacing(9);
#endif
    auto logo = new QLabel;
#ifdef OKWW_NATIVE_ONLY
    const auto badge=aurora::emblem(26);
    logo->setPixmap(badge.isNull()?icon.pixmap(24,24):badge);
#else
    logo->setPixmap(icon.pixmap(28,28));
#endif
    l->addWidget(logo);
    auto title = new QLabel(QStringLiteral("<b style=\"font-size:20px\">%1</b>  &nbsp; <span style=\"color:#8089a8\">│</span> &nbsp; 鸣潮自动化助手").arg(product::displayName.toHtmlEscaped()));
    title->setAttribute(Qt::WA_TransparentForMouseEvents);
#ifdef OKWW_NATIVE_ONLY
    title->setContentsMargins(8,0,0,0);
#endif
    l->addWidget(title);
    l->addStretch();
    auto add = [&](char16_t glyph, QString tooltip, auto action) {
        auto b = new QToolButton;
        b->setProperty("uiGlyph", uint(glyph));
        b->setIcon(classic::icon(glyph));
        b->setToolTip(tooltip);
#ifdef OKWW_NATIVE_ONLY
        b->setProperty("windowCaption",true);
        b->setFixedSize(46,42);b->setIconSize({12,12});b->setAccessibleName(tooltip);
#else
        b->setFixedSize(46,36);
#endif
        connect(b, &QToolButton::clicked, window, action);
        l->addWidget(b);
        return b;
    };
    add(0xe921, "最小化", [window] { window->showMinimized(); });
    maximize_ = add(0xe922, "最大化 / 还原",
                    [window] { window->isMaximized() ? window->showNormal() : window->showMaximized(); });
    add(0xe8bb, "关闭", [window] { window->close(); })->setObjectName("closeButton");
#ifdef OKWW_NATIVE_ONLY
    QTimer::singleShot(0,this,[this]{
        auto *handle=window_->windowHandle();
        if(!handle)return;
        connect(handle,&QWindow::windowStateChanged,this,[this](Qt::WindowState state){
            const auto glyph=(state==Qt::WindowMaximized)?char16_t(0xe923):char16_t(0xe922);
            maximize_->setProperty("uiGlyph",uint(glyph));
            maximize_->setIcon(classic::icon(glyph,palette().color(QPalette::WindowText)));
        });
    });
#endif
}
void TitleBar::setCenterWidget(QWidget *widget) {
    if (auto row = qobject_cast<QHBoxLayout *>(layout())) {
        if (auto spacer = row->takeAt(2)) delete spacer;
        row->insertWidget(2, widget, 1);
    }
}
void TitleBar::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && window_->windowHandle())
        window_->windowHandle()->startSystemMove();
    else
        QWidget::mousePressEvent(e);
}
void TitleBar::mouseDoubleClickEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton) {
        window_->isMaximized() ? window_->showNormal() : window_->showMaximized();
    } else
        QWidget::mouseDoubleClickEvent(e);
}
} // namespace okww::classic
