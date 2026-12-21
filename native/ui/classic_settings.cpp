#include "review_boundary.hpp"
#include "light_tone.hpp"
#include <QPainter>
#include "aurora.hpp"
#ifdef OKWW_NATIVE_ONLY
#include "role_archive.hpp"
#include "seasonal/seasonal_catalog_sync.hpp"
#endif
#include <QDesktopServices>
namespace okww {
void Window::editAccountProfiles(QJsonArray profiles, std::function<void(QJsonValue)> changed) {
    auto dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setWindowTitle("多账号日常 · 独立配置");
    dialog->resize(960, 720);
    auto layout = new QVBoxLayout(dialog);
    auto hint = new QLabel("账号填写登录框中显示的名称（包括星号）。匹配到的账号使用自己的每日参数，其他账号沿用全局每日参数。开启独立配置后，会先重新登录一次以确认当前账号。更改自动保存。", dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto body = new QHBoxLayout;
    auto left = new QVBoxLayout;
    auto accounts = new QListWidget;
    accounts->setFixedWidth(220);
    left->addWidget(accounts);
    auto controls = new QHBoxLayout;
    auto add = new QPushButton("添加账号"), remove = new QPushButton("移除");
    controls->addWidget(add); controls->addWidget(remove);
    left->addLayout(controls); body->addLayout(left);
    auto area = new QScrollArea;
    area->setWidgetResizable(true); area->setFrameShape(QFrame::NoFrame);
    auto form = new QWidget; area->setWidget(form); body->addWidget(area, 1);
    layout->addLayout(body, 1);
    auto close = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(close, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    layout->addWidget(close);
    auto entries = std::make_shared<QJsonArray>(profiles);
    QJsonArray schema;
    for (const auto &value : catalog_["tasks"].toArray())
        if (value.toObject()["id"] == "DailyTask") schema = value.toObject()["fields"].toArray();
    for (const auto &entry : *entries) accounts->addItem(entry.toObject()["account"].toString());
    connect(accounts, &QListWidget::currentRowChanged, dialog,
        [this, form, entries, schema, changed](int index) {
            QJsonArray fields;
            if (index >= 0 && index < entries->size()) {
                const auto values = entries->at(index).toObject()["values"].toObject();
                for (const auto &value : schema) {
                    auto field = value.toObject();
                    if (field["key"] == "Exit After Task") continue;
                    if (values.contains(field["key"].toString())) field["value"] = values[field["key"].toString()];
                    fields.append(field);
                }
            }
            buildFields(form, fields, [entries, changed, index](QString key, QJsonValue value) {
                if (index < 0 || index >= entries->size()) return;
                auto entry = entries->at(index).toObject();
                auto values = entry["values"].toObject(); values[key] = value; entry["values"] = values;
                (*entries)[index] = entry; changed(*entries);
            });
        });
    connect(add, &QPushButton::clicked, dialog, [dialog, accounts, entries, changed] {
        bool ok = false;
        const auto name = QInputDialog::getText(dialog, "添加账号", "登录框中显示的完整账号名", QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        for (const auto &entry : *entries)
            if (entry.toObject()["account"].toString().compare(name, Qt::CaseInsensitive) == 0) {
                QMessageBox::information(dialog, "账号已存在", "请在左侧选择该账号修改配置。"); return;
            }
        entries->append(QJsonObject{{"account", name}, {"values", QJsonObject{}}});
        accounts->addItem(name); accounts->setCurrentRow(accounts->count() - 1); changed(*entries);
    });
    connect(remove, &QPushButton::clicked, dialog, [accounts, entries, changed] {
        const int index = accounts->currentRow(); if (index < 0) return;
        entries->removeAt(index); delete accounts->takeItem(index); changed(*entries);
    });
    if (accounts->count()) accounts->setCurrentRow(0);
    dialog->show();
}
namespace {
QLabel *caption(QString text) {
    auto label = new QLabel(text);
    label->setObjectName("caption");
    label->setWordWrap(true);
    return label;
}
QFrame *frame() {
    auto value = new QFrame;
    value->setObjectName("classicCard");
    return value;
}
QPushButton *link(QString text, QString icon, const QString &url, QObject *owner) {
    auto button = new QPushButton(text);
    classic::setFluentIcon(button, icon);
    button->setProperty("linkUrl", url);
    QObject::connect(button, &QPushButton::clicked, owner, [url] { QDesktopServices::openUrl(QUrl(url)); });
    return button;
}
QWidget *scrollPage(QWidget *page) {
    auto area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(page);
    return area;
}
} // namespace
QWidget *Window::buildClassicSettings() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(8);
    auto title = new QLabel("软件设置");
    title->setObjectName("sectionTitle");layout->addWidget(title);layout->addSpacing(8);
    auto visual=layout,shortcuts=layout;
#ifdef OKWW_NATIVE_ONLY
#endif
    globalList_ = new QListWidget(page);
    globalList_->hide();
    auto appearance = new classic::ExpandCard("应用主题", "改变应用程序的外观");
    appearance->setObjectName("classicSettingsAppearance");
    appearance->setHeaderIcon("Brush");
    auto selected = new QLabel;
    appearance->actions->addWidget(selected);
    const QStringList values{"light", "dark", "system"}, labels{"浅色", "深色", "使用系统设置"};
    auto options = new QGridLayout(appearance->body());
    options->setContentsMargins(10, 4, 10, 12);options->setSpacing(6);
    auto group = new QButtonGroup(appearance);
    for (int i = 0; i < values.size(); ++i) {
        auto radio = new QRadioButton(labels[i]);
        group->addButton(radio, i);
        radio->setProperty("themeChoice",true);radio->setCursor(Qt::PointingHandCursor);
        options->addWidget(radio,0,i);
        if (values[i] == uiPreferences_["theme"].toString("dark")) {
            radio->setChecked(true);
            selected->setText(labels[i]);
        }
    }
    auto tone=new classic::ComboBox;
    tone->setObjectName("lightTone");tone->setAccessibleName("浅色色调");
    tone->setToolTip("选择色调将切换至浅色；跟随系统时仅在系统为浅色时应用。");
    auto toneTitle=new QLabel("浅色色调");toneTitle->setBuddy(tone);
    options->addWidget(toneTitle,1,0);options->addWidget(tone,1,1,1,2);
    auto addTone=[tone](const QString &name,const controls::DayTone &scheme){
        QPixmap sample(24,16);sample.fill(Qt::transparent);
        QPainter pen(&sample);pen.setRenderHint(QPainter::Antialiasing);
        pen.setPen(Qt::NoPen);pen.setBrush(QColor(scheme.accent));pen.drawRoundedRect(0,1,23,14,5,5);
        pen.setBrush(QColor(scheme.bg));pen.drawEllipse(QRectF(12,3,10,10));pen.end();
        tone->addItem(QIcon(sample),name,QString::fromLatin1(scheme.id));
    };
    addTone("蓝白",controls::blueDay);addTone("绿奶白",controls::greenDay);addTone("浅紫",controls::violetDay);
    const auto syncChoice=[=,this]{
        const auto &scheme=controls::dayFor(uiPreferences_["light_tone"].toString());
        const int idx=values.indexOf(uiPreferences_["theme"].toString("dark"));
        const int chosen=idx<0?1:idx;
        QSignalBlocker guard(tone);
        tone->setCurrentIndex(qMax(0,tone->findData(QString::fromLatin1(scheme.id))));
        group->button(chosen)->setChecked(true);
        selected->setText(chosen==0?labels[chosen]+" · "+tone->currentText():labels[chosen]);
    };
    auto saveAppearance=[=,this](QJsonObject next){
        try {
            writeJson(data_ + "/native-ui.json",next);
            uiPreferences_=next;syncChoice();applyTheme();
        } catch (const std::exception &e) {
            syncChoice();log("外观设置未保存："+errorText(e));
        }
    };
    syncChoice();
    connect(group,&QButtonGroup::idClicked,this,[=,this](int i){
        auto next=uiPreferences_;next["theme"]=values.value(i,"system");saveAppearance(next);
    });
    connect(tone,&QComboBox::activated,this,[=,this](int i){
        auto next=uiPreferences_;next["light_tone"]=tone->itemData(i).toString();
        if(next.value("theme").toString("dark")!="system")next["theme"]="light";
        saveAppearance(next);
    });
    appearance->setExpanded(false);
    visual->addWidget(appearance);
    auto language = frame();
    auto row = new QHBoxLayout(language);
    row->setContentsMargins(16, 12, 16, 12);
    row->setSpacing(12);
    auto icon = new QLabel;
    icon->setFixedSize(16, 16);
    icon->setProperty("fluentIconLabel", "Language");
    row->addWidget(icon);
    auto labelsLayout = new QVBoxLayout;
    labelsLayout->setSpacing(3);
    labelsLayout->addWidget(aurora::label("语言", "cardTitle"));
    labelsLayout->addWidget(caption("选择你的语言"));
    language->setObjectName("classicSettingsLanguage");
    language->setProperty("classicCard", true);
    language->setMinimumHeight(72);

    row->addLayout(labelsLayout, 1);
    auto languages = new classic::ComboBox; languages->setObjectName("uiLanguage");
    languages->addItem("简体中文", "zh_CN");
    languages->addItem("使用系统设置", "Auto");
    languages->setCurrentIndex(std::max(0, languages->findData(uiPreferences_["language"].toString("Auto"))));
    languages->setToolTip("当前原生界面提供简体中文。");
    connect(languages, &QComboBox::activated, this, [this, languages] {
        uiPreferences_["language"] = languages->currentData().toString();
        try {
            writeJson(data_ + "/native-ui.json", uiPreferences_);
        } catch (const std::exception &e) {
            log(errorText(e));
        }
    });
    row->addWidget(languages);
    visual->addWidget(language);
    globalForm_ = new QWidget;
    globalForm_->setObjectName("classicSettingsOptions");
    auto groups = new QVBoxLayout(globalForm_);
    groups->setContentsMargins(0, 0, 0, 0);
    groups->setSpacing(8);
    shortcuts->addWidget(globalForm_);
#ifdef OKWW_NATIVE_ONLY
    auto preferences=aurora::row(8);
    preferences->addWidget(aurora::button("消息通知",page,[this] { navigate("Notification"); },"Ringer"));
    preferences->addWidget(aurora::button("角色配置",page,[this] { navigate("Character Config"); },"People"));
    visual->addLayout(preferences);
    auto otherTools=new QToolButton(page);otherTools->setObjectName("settingsToolMenu");
    otherTools->setText("更多工具");otherTools->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    otherTools->setPopupMode(QToolButton::InstantPopup);otherTools->setMinimumHeight(32);
    classic::setFluentIcon(otherTools,"Menu");visual->addWidget(otherTools);
    auto timing=new classic::ExpandCard("输入时序","调整键鼠操作的等待和超时；修改自动保存，下次连接生效。");
    timing->setObjectName("settingsInputTiming");
    timing->setHeaderIcon("StopWatch");timing->setExpanded(false);
    auto timeBody=aurora::box(timing->body(),14,8);
    auto timeForm=new QFormLayout;classic::polishForm(timeForm);
    QList<QPair<QString,QDoubleSpinBox*>> timingControls;
    for(const auto &[caption,key]:QList<QPair<QString,QString>>{
        {"定位结束等待（毫秒）","kmbox.position_settle"},{"移动间隔（毫秒）","kmbox.move_interval"},
        {"界面点击按住（毫秒）","kmbox.ui_click_hold"},{"应答超时（毫秒）","kmbox.timeout"}}){
        auto *source=qobject_cast<QDoubleSpinBox*>(settings_.value(key));
        if(!source)continue;
        auto *field=new QDoubleSpinBox;field->setObjectName("settingsTiming-"+key);
        field->setAccessibleName(caption);field->setToolTip(source->toolTip());
        field->setDecimals(1);field->setSingleStep(1);field->setSuffix(" ms");field->setKeyboardTracking(false);
        field->setRange(source->minimum()*1000.,source->maximum()*1000.);field->setValue(source->value()*1000.);
        connect(field,&QDoubleSpinBox::valueChanged,source,[source](double value){source->setValue(value/1000.);});
        connect(source,&QDoubleSpinBox::valueChanged,field,[source,field](double value){
            const QSignalBlocker guard(field);
            field->setRange(source->minimum()*1000.,source->maximum()*1000.);
            field->setValue(value*1000.);
        });
        timeForm->addRow(caption,classic::sliderEditor(field,key=="kmbox.timeout"));
        timingControls.append({key,source});
    }
    timeBody->addLayout(timeForm);
    auto timeActions=aurora::row();timeActions->addStretch();
    auto defaults=new QPushButton("恢复项目默认值");
    defaults->setObjectName("settingsTimingReset");
    connect(defaults,&QPushButton::clicked,timing,[timingControls]{
        const auto original=Config::defaults().json["kmbox"].toObject();
        for(const auto &[key,source]:timingControls)source->setValue(original[key.section('.',1)].toDouble());
    });
    timeActions->addWidget(defaults);timeBody->addLayout(timeActions);layout->addWidget(timing);

    auto resourceCenter=new classic::ExpandCard("资源更新","在这里管理角色图鉴、工坊网页、F2 目录和本期副本资料。");
    resourceCenter->setObjectName("settingsResourceUpdates");
    resourceCenter->setHeaderIcon("Sync");
    resourceCenter->setExpanded(true);
    auto storage=aurora::box(resourceCenter->body(),12,8);
    layout->addWidget(resourceCenter);

    auto resources = aurora::panel(); auto syncBox = aurora::box(resources,12,8);
    auto roleLine=aurora::row();
    roleLine->addWidget(aurora::label("角色资源","cardTitle"));
    roleLine->addStretch();
    auto autoAtlas=new QCheckBox("每日自动检查");
    autoAtlas->setObjectName("settingsAtlasAutomatic");
    roleLine->addWidget(autoAtlas);syncBox->addLayout(roleLine);
    auto atlasCaption=aurora::label("");
    atlasCaption->setObjectName("settingsAtlasStatus");
    atlasCaption->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    syncBox->addWidget(atlasCaption);
    auto atlasLine=aurora::row();
    auto gallery=aurora::button("角色图鉴",page,[this]{openRoleAtlas();},"People");
    gallery->setObjectName("settingsAtlas");atlasLine->addWidget(gallery,1);
    auto syncAtlas=aurora::button("立即检查",page,[this]{
        if(!roleAtlas_||!roleAtlas_->onlineAllowed()||review::blockedAction("atlas"))return;
        if(roleAtlas_->busy())roleAtlas_->cancel();else roleAtlas_->refresh(true);
    },"Sync");
    syncAtlas->setObjectName("settingsAtlasSync");atlasLine->addWidget(syncAtlas,1);
    syncBox->addLayout(atlasLine);
    auto syncAtlasState=[=,this]{
        const bool online=roleAtlas_&&roleAtlas_->onlineAllowed()&&!qApp->property("offlineReview").toBool();
        autoAtlas->setEnabled(online);syncAtlas->setEnabled(online);
        autoAtlas->setChecked(roleAtlas_&&roleAtlas_->automatic());
        syncAtlas->setText(roleAtlas_&&roleAtlas_->busy()?"停止同步":"立即检查");
        const auto text=online?roleAtlas_->status():QString("离线模式 · 不联网更新角色资源");
        atlasCaption->setText(text);atlasCaption->setToolTip(text);
    };
    if(roleAtlas_){
        connect(autoAtlas,&QCheckBox::clicked,roleAtlas_,&art::Archive::setAutomatic);
        connect(roleAtlas_,&art::Archive::changed,page,[=]{if(page->isVisible())syncAtlasState();});
    }
    connect(pages_,&QStackedWidget::currentChanged,page,[=]{if(page->isVisible())syncAtlasState();});
    syncAtlasState();
    auto other=aurora::row();
    auto f2=aurora::button("导入 F2 目录",page,[this]{importF2Guide();},"Folder");
    f2->setObjectName("settingsF2Import");f2->setToolTip("从本地 JSON 导入显示名称，不改任务行号");
    auto workshop=aurora::button("工坊更新设置",page,[this]{
        if(!review::blockedAction("workshop"))openWorkshop();
    },"Code");
    workshop->setObjectName("settingsWorkshop");
    workshop->setToolTip("打开角色代码工坊，管理更新源、自动同步与周期。首次使用会联网刷新。");
    syncBox->addWidget(aurora::label("工坊与 F2 目录","cardTitle"));
    syncBox->addWidget(aurora::label("工坊使用独立的网页同步设置；F2 目录导入本地 JSON，不会改任务行号。","caption",true));
    other->addWidget(workshop);other->addWidget(f2);other->addStretch(1);syncBox->addLayout(other);
    storage->addWidget(resources);
    auto seasonCard=aurora::panel(); auto seasonBox=aurora::box(seasonCard,12,7);
    auto seasonalHeader=aurora::row();
    seasonalHeader->addWidget(aurora::label("当期增益","cardTitle"));
    auto status=aurora::label("Encore · 只刷新资料，不改方案");
    status->setObjectName("settingsSeasonStatus");
    status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    status->setAlignment(Qt::AlignVCenter|Qt::AlignRight);
    seasonalHeader->addWidget(status,1);seasonBox->addLayout(seasonalHeader);
    auto seasonalRows=new QWidget;
    auto seasonalActions=aurora::box(seasonalRows,0,5);
    seasonBox->addWidget(seasonalRows);
    auto showSeasonStatus=[status](const QString &message){
        status->setText(status->fontMetrics().elidedText(message,Qt::ElideRight,status->width()));
        status->setToolTip(message);
    };
    // Use the planner that owns this task's draft, protocol and validation.
    // No second set of seasonal preferences, and no guessed list positions.
    auto openPlan=[=,this](const QString &id){
        auto modes=pages_->findChild<QListWidget *>("endgameModes");
        auto planner=pages_->findChild<QPushButton *>("raidPlanner");
        if(!engineReady_||pendingFieldWrites_||!modes||!modes->isEnabled()||!planner||!planner->isEnabled()){
            showSeasonStatus("请等待副本配置准备好后再试。");return;
        }
        for(int row=0;row<modes->count();++row){
            if(modes->item(row)->data(Qt::UserRole).toString()!=id)continue;
            navigate("endgame");
            modes->setCurrentRow(row);
            if(modes->currentItem()&&modes->currentItem()->data(Qt::UserRole).toString()==id)
                planner->click();
            return;
        }
        showSeasonStatus("当前版本没有此副本配置。");
    };
    auto addSeason=[=,this](const QString &title,const QString &id,seasonal::Challenge type){
        auto row=aurora::row();
        row->addWidget(aurora::label(title,""),1);
        auto refresh=new QPushButton("刷新");refresh->setObjectName("settingsRefresh"+id);
        auto configure=aurora::button("配置",page,[=]{openPlan(id);});
        configure->setObjectName("settingsConfigure"+id);
        refresh->setAccessibleName("刷新"+title);configure->setAccessibleName("配置"+title);
        refresh->setEnabled(!seasonal::CatalogSync::offlineOnly());
        refresh->setToolTip("手动检查本期资料，不修改已保存的方案");
        configure->setToolTip("打开此副本的配置面板");
        row->addWidget(refresh);row->addWidget(configure);seasonalActions->addLayout(row);
        connect(refresh,&QPushButton::clicked,page,[=,this]{
            if(review::blockedAction("seasonal")||closing_)return;
            auto *sync=seasonal::CatalogSync::shared(type,data_);
            showSeasonStatus(title+" · 正在检查…");
            refresh->setEnabled(false);
            auto observer=std::make_shared<QMetaObject::Connection>();
            *observer=connect(sync,&seasonal::CatalogSync::changed,refresh,[=]{
                if(sync->busy())return;
                QObject::disconnect(*observer);
                const auto &catalog=sync->catalog();
                QString message=sync->message();
                if(message.isEmpty())message=catalog.valid()?"已更新 · "+catalog.label:"请在配置中核对期次";
                showSeasonStatus(title+" · "+message);
                refresh->setEnabled(true);
            });
            sync->refresh();
        });
    };
    addSeason("逆境深塔资料","TowerTask",seasonal::Challenge::Tower);
    addSeason("海墟信物与敌人","WastesTask",seasonal::Challenge::Sea);
    addSeason("矩阵回路与敌人","MatrixTask",seasonal::Challenge::Matrix);
    storage->addWidget(seasonCard);
    auto local = aurora::panel(); auto localBox = aurora::box(local,12,9);
    localBox->addWidget(aurora::label("个人配置目录","cardTitle"));
    auto path = aurora::label(qApp->property("offlineReview").toBool() ? QString("离线验收 · 独立临时目录") : QDir::toNativeSeparators(data_), "caption", true);
    path->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    path->setObjectName("profileLocation");localBox->addWidget(path);
    path->setTextFormat(Qt::PlainText);
    path->setToolTip(path->text());path->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto controls=aurora::row(8);
    controls->addWidget(aurora::button("打开目录",page,[this]{ QDesktopServices::openUrl(QUrl::fromLocalFile(data_)); },"Folder"));
    controls->addWidget(aurora::button("导出界面配置",page,[this]{
        const auto target = QFileDialog::getSaveFileName(this,"备份界面配置","OKWW-ui-"+QDate::currentDate().toString("yyyyMMdd")+".json","配置 (*.json)");
        if (target.isEmpty()) return;
        try { writeJson(target,uiPreferences_); log("界面偏好已导出。"); }
        catch(const std::exception &e) { QMessageBox::warning(this,"备份失败",errorText(e)); }
    },"Save"));
    localBox->addLayout(controls);
    localBox->addWidget(aurora::label("导出包含界面偏好、F2 目录和队列方案。可能含私人配置，请勿公开分享。","caption",true));
    visual->addWidget(local);
#endif
    layout->addStretch();
    auto *scroll=scrollPage(page);
    scroll->setObjectName("classicSettingsScroll");
    return scroll;
}
QWidget *Window::buildClassicAbout() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    auto updates=layout,details=layout;
#ifdef OKWW_NATIVE_ONLY
    auto referenceCard=new classic::ExpandCard("版本记录与资源工具","查看发布说明，或打开角色图鉴、F2 目录和运行诊断。");
    referenceCard->setHeaderIcon("Info");
    referenceCard->setExpanded(false);
    auto history=aurora::box(referenceCard->body(),12,8);
    auto published=aurora::label("检查更新后，这里显示可用版本的发布说明。","caption",true);
    published->setObjectName("releaseNotes"); published->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connect(updateClient_,&update::Client::checked,published,[published](const QList<update::Release> &releases) {
        QStringList rows;
        for(const auto &release:releases.mid(0,6)) rows<<release.tag+"\n"+update::summary(release.body).left(1600);
        published->setText(rows.isEmpty()?"未发现更高版本的发布说明。":rows.join("\n\n"));
    });
    history->addWidget(published);
    auto atlasButton=aurora::button("角色图鉴 · 立绘与头像识别",page,[this]{openRoleAtlas();},"People");
    atlasButton->setObjectName("aboutAtlas");history->addWidget(atlasButton);
    history->addWidget(aurora::button("更新本地 F2 资源目录",page,[this]{importF2Guide();},"Folder"));
    history->addWidget(aurora::button("查看运行诊断",page,[this]{navigate("logs");},"Code"));
#endif
    auto version = frame();
    version->setProperty("aboutSection", "project");
    auto header = new QHBoxLayout(version);
    header->setContentsMargins(16, 12, 16, 12);
    header->setSpacing(12);
    auto logo = new QLabel;
    logo->setPixmap(QIcon(root_ + "/icons/icon.png").pixmap(36,36));
    header->addWidget(logo);
    auto names = new QVBoxLayout;
    names->setSpacing(3);
    names->addWidget(aurora::label(product::displayName + QStringLiteral("  |  鸣潮自动化助手"), "detailTitle"));
    names->addWidget(caption(product::versionLabel()));
    names->addWidget(caption("外部采集 · 硬件键鼠 · 任务自动化"));
    header->addLayout(names, 1);
#ifdef OKWW_WINDOWS7
    const auto documentation = root_ + "/Win7测试说明.txt";
#else
    const auto documentation = QFile::exists(root_ + "/source/README.md") ? root_ + "/source/README.md"
                                                                        : root_ + "/README.md";
#endif
    auto linksRow = aurora::row();
    linksRow->addWidget(link("项目说明", "Info", QUrl::fromLocalFile(documentation).toString(), this));
    auto github = link("GitHub", "GitHub", product::github, this);
    github->setObjectName("projectGithub");
    linksRow->addWidget(github);
    header->addLayout(linksRow);
    updates->addWidget(version);
    auto *appUpdates=buildAppUpdates();
    appUpdates->setProperty("aboutSection","version");
    updates->addWidget(appUpdates);

    auto contact = frame();
    contact->setProperty("aboutSection", "contact");
    auto contactLayout = new QHBoxLayout(contact);
    contactLayout->setContentsMargins(16, 12, 16, 12);
    auto contactText = new QVBoxLayout;
    contactText->setSpacing(4);
    contactText->addWidget(aurora::label("联系作者", "detailTitle"));
    auto email = new QLabel(product::supportEmail);
    email->setObjectName("authorEmail");
    email->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    if (qApp->property("offlineReview").toBool()) {
        email->setText("验收截图隐藏联系方式");
        email->setObjectName("privateContact");
    }
    contactText->addWidget(email);
    contactText->addWidget(caption("功能反馈与工坊适配建议"));
    contactLayout->addLayout(contactText, 1);
    auto contactActions = aurora::row();
    auto mail = link("发送邮件", "Mail", "mailto:" + product::supportEmail, this);
    mail->setObjectName("contactAuthor");
    contactActions->addWidget(mail);
    auto copyEmail = new QPushButton("复制邮箱");
    copyEmail->setObjectName("copyAuthorEmail");
    classic::setFluentIcon(copyEmail, "Copy");
    connect(copyEmail, &QPushButton::clicked, this, [this] {
        review::copyText(product::supportEmail);
        log("联系邮箱已复制。");
    });
    contactActions->addWidget(copyEmail);
    contactLayout->addLayout(contactActions);
    details->addWidget(contact);

    details->addWidget(aurora::label("功能概览", "detailTitle"));
    auto features = frame();
    features->setProperty("aboutSection", "features");
    auto featureGrid = new QGridLayout(features);
    featureGrid->setContentsMargins(16,12,16,12);
    featureGrid->setSpacing(12);
    const QVector<QStringList> descriptions{
#ifdef OKWW_WINDOWS7
        {"双机设备", "Win7 作为脚本机，选择采集卡或 Win32 远程画面；使用 KMBox Net 或 SendInput 控制游戏机。"},
#else
        {"双机设备", "采集卡、DXGI 远程、网页云游戏与原版单机输入。"},
#endif
        {"战斗与任务", "日常、声骸和高难副本，按队列顺序执行。"},
        {"角色代码工坊", "导入和编辑队伍代码，按队伍切换内置或工坊方案。"},
        {"预览与控制", "独立预览、连接、停止与设备诊断。"}};
    for (int i = 0; i < descriptions.size(); ++i) {
        auto item = new QVBoxLayout;
        item->setSpacing(4);
        item->setAlignment(Qt::AlignTop);
        item->addWidget(aurora::label(descriptions[i][0], "cardTitle"));
        item->addWidget(caption(descriptions[i][1]));
        featureGrid->addLayout(item, i / 2, i % 2);
    }
    featureGrid->setColumnStretch(0, 1);
    featureGrid->setColumnStretch(1, 1);
    details->addWidget(features);
    details->addWidget(aurora::label("开源与使用说明", "detailTitle"));
    auto disclaimer = frame();
    auto disclaimerLayout = new QVBoxLayout(disclaimer);
    disclaimerLayout->setContentsMargins(16, 16, 16, 16);
    auto text = new QLabel;
    text->setWordWrap(true);
    text->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    text->setOpenExternalLinks(true);
    text->setObjectName("aboutNotice");
#ifdef OKWW_WINDOWS7
    text->setText("<b>" + product::title.toHtmlEscaped() + "</b><p>用于 Windows 7 SP1 64 位脚本控制机，游戏运行在另一台电脑。"
                  "采集卡需要厂商的 Win7 驱动，远程客户端也需要支持 Win7。此包尚未在 Win7 实机验收。</p>"
                  "<p>内置任务和角色逻辑使用 Rust，工坊代码运行在独立 Python 环境。"
                  "支持任务、自动战斗与角色工坊；测试版不提供 DXGI、网页云游戏和在线升级。</p>"
                  "<p>本项目基于 OK-WW、OK-WW Enhanced 和 ok-script 开发，感谢原作者与社区贡献者。"
                  "应用代码遵循 AGPL-3.0，第三方组件保留各自许可，详见随包许可证与第三方说明。</p>");
#else
    QFile html(root_ + "/native/resources/about.html");
    if (html.open(QIODevice::ReadOnly))
        text->setText(QString::fromUtf8(html.readAll()));
#endif
    disclaimerLayout->addWidget(text);
    auto documents = new QHBoxLayout;
    documents->addWidget(link("软件许可证", "Info", QUrl::fromLocalFile(root_ + "/LICENSE.txt").toString(), this));
    documents->addWidget(link("第三方说明", "Info", QUrl::fromLocalFile(root_ + "/THIRD-PARTY-DUALPC.md").toString(), this));
    documents->addStretch();
    disclaimerLayout->addLayout(documents);
    details->addWidget(disclaimer);
    details->addWidget(aurora::label("开源致谢", "detailTitle"));
    auto projects = frame();
    auto grid = new QGridLayout(projects);
    grid->setContentsMargins(16, 16, 16, 16);
    grid->setSpacing(12);
    const QVector<QStringList> links{
        {"OK-WW", "https://github.com/ok-oldking/ok-wuthering-waves", "鸣潮自动化项目"},
        {"OK-WW Enhanced", "https://github.com/zzc-tongji/ok-ww-enhanced", "任务与角色扩展"},
        {"ok-script", "https://github.com/ok-oldking/ok-script", "自动化框架与 Python 工坊基础"}};
    for (int i = 0; i < links.size(); ++i) {
        const auto &entry = links[i];
        auto card = frame();
        auto row = new QHBoxLayout(card);
        row->setContentsMargins(16, 16, 10, 16);
        auto description = new QVBoxLayout;
        description->addWidget(aurora::label(entry[0], "cardTitle"));
        description->addWidget(caption(entry[2]));
        row->addLayout(description, 1);
        row->addWidget(link("GitHub", "GitHub", entry[1], this));
        grid->addWidget(card, i, 0);
    }
    grid->setColumnStretch(0, 1);

    details->addWidget(projects);
#ifdef OKWW_NATIVE_ONLY
    details->addWidget(referenceCard);
#endif
    details->addStretch();
    auto *scroll=scrollPage(page);
    scroll->setObjectName("classicAboutScroll");
    return scroll;
}
} // namespace okww
