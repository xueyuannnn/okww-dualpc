#include "window.hpp"
#include "classic_editor.hpp"
#include "runtime/axis_recorder.hpp"
#include <QDesktopServices>
#include <QHeaderView>
#include <QTableWidget>
namespace okww {
namespace {
class TeamDelegate final : public QStyledItemDelegate {
    QString root_;
  public:
    TeamDelegate(QString root, QObject *parent) : QStyledItemDelegate(parent), root_(std::move(root)) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {230, 88}; }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const auto team = index.data(Qt::UserRole).toJsonObject();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool chosen=option.state.testFlag(QStyle::State_Selected);
        const bool hover=option.state.testFlag(QStyle::State_MouseOver);
        auto surface=option.palette.color(chosen?QPalette::Highlight:hover?QPalette::AlternateBase:QPalette::Base);
        if(chosen)surface.setAlpha(70);
        const auto stroke=chosen?option.palette.color(QPalette::Highlight):option.palette.color(QPalette::Mid);
        p->setPen(QPen(stroke,1));
        p->setBrush(surface);
        p->drawRoundedRect(option.rect.adjusted(1,3,-2,-4),8,8);
        p->setPen(option.palette.color(QPalette::Text));
        const auto rect = option.rect.adjusted(10, 5, -10, -5);
        auto font = option.font;
        font.setPixelSize(13);
        font.setWeight(QFont::DemiBold);
        p->setFont(font);
        p->drawText(QRect(rect.left(), rect.top(), rect.width(), 26), Qt::AlignVCenter | Qt::AlignLeft,
                    QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideRight, rect.width()));
        const auto members = team["team"].toArray();
        for (int slot = 0; slot < std::min(3, int(members.size())); ++slot)
            classic::paintPortrait(*p, QRectF(rect.left() + slot * 38, rect.top() + 31, 32, 32),
                classic::characterPortrait(root_, members[slot].toString()), "?", option.palette);
        const auto mode = team["source_files"].toArray().isEmpty() ? "未导入" : team["mode"] == "import" ? "工坊" : "内置";
        p->setFont(option.font);
        p->setPen(option.palette.color(QPalette::Highlight));
        p->drawText(rect.adjusted(118, 30, 0, 0), Qt::AlignVCenter | Qt::AlignRight, mode);
        p->restore();
    }
};
QPushButton *action(QString text, QString icon, QObject *owner, std::function<void()> run,
                    bool primary = false) {
    auto button = new QPushButton(text);
    if (primary)
        button->setObjectName("primary");
    classic::setFluentIcon(button, icon, primary);
    QObject::connect(button, &QPushButton::clicked, owner, std::move(run));
    return button;
}
} // namespace
QString Window::characterName(const QString &id) const {
    for (auto value : catalog_["characters"].toArray()) {
        auto character = value.toObject();
        if (character["id"].toString().compare(id, Qt::CaseInsensitive) == 0)
            return character["name"].toString(id);
    }
    return id;
}
bool Window::settleCodeEdits() {
    if (!code_->document()->isModified())
        return true;
    const auto answer = QMessageBox::question(this, "代码尚未保存", "是否先保存当前修改？",
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                              QMessageBox::Save);
    if (answer == QMessageBox::Cancel)
        return false;
    if (answer == QMessageBox::Save) {
        saveCurrentCode();
        return !code_->document()->isModified();
    }
    code_->document()->setModified(false);
    return true;
}
void Window::saveCurrentCode() {
    const auto team = editingTeam_;
    const auto source = editingSource_.isEmpty() ? editingMember_ : editingSource_;
    if (team.isEmpty() || source.isEmpty() || code_->isReadOnly())
        return;
    const auto text = code_->toPlainText();
    send({{"op", "team_save"}, {"team", team}, {"member", source}, {"code", text}}, [this, team, source,
                                                                                     text](auto catalog) {
        if (editingTeam_ == team && (editingSource_.isEmpty() ? editingMember_ : editingSource_) == source &&
            code_->toPlainText() == text)
            code_->document()->setModified(false);
        setCatalog(catalog);
        log(source.endsWith(".py") ? "Python 工坊代码已保存，下次战斗载入时生效。"
                                   : "源码草稿已保存；编译并导入原生队伍包后生效。");
    });
}
void Window::switchTeamCode(QJsonObject request) {
    if (teamOperation_) return;
    teamOperation_ = true;
    showTeam();
    send(request, [this](auto catalog) {
        teamOperation_ = false;
        setCatalog(catalog);
        log(QString("队伍代码切换完成，用时 %1 ms；已清除旧队伍状态，下次启动重新识别。").arg(catalog["team_switch_ms"].toInt()));
    }, [this](const QString &) {
        teamOperation_ = false;
        showTeam();
    });
}
void Window::importTeamArchive(const QString &path, std::function<void(QJsonObject)> done,
                               std::function<void(QString)> failed) {
    if (teamOperation_) {
        failed("正在处理队伍代码，请等待当前操作完成。");
        return;
    }
    teamOperation_ = true;
    showTeam();
    log("正在导入工坊队伍并校验代码…");
    send({{"op", "team_import"}, {"path", path}}, [this, done](auto catalog) {
        teamOperation_ = false;
        setCatalog(catalog);
        log(QString("工坊队伍已导入并启用，用时 %1 ms；下次启动重新识别队伍。")
                .arg(catalog["team_switch_ms"].toInt()));
        done(catalog);
    }, [this, failed](const QString &error) {
        teamOperation_ = false;
        showTeam();
        log("工坊导入失败：" + error);
        failed(error);
    });
}
QWidget *Window::buildClassicCharacters() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    auto splitter = new QSplitter;
    splitter->setObjectName("teamCodeSplit");
    splitter->setHandleWidth(12);
    splitter->setStyleSheet("QSplitter#teamCodeSplit::handle:horizontal { width:12px; background:transparent; }");
    splitter->setChildrenCollapsible(false);
    auto left = new QWidget;
    auto teams = new QVBoxLayout(left);
    teams->setContentsMargins(0, 0, 8, 0);
    teams->setSpacing(6);
#ifndef OKWW_NATIVE_ONLY
    teams->addWidget(new QLabel("队伍"));
#endif
    teamList_ = new QListWidget;
    teamList_->setObjectName("teamList");
    teamList_->setMinimumWidth(210);
    teamList_->setMaximumWidth(300);
    teamList_->setItemDelegate(new TeamDelegate(root_, teamList_));
    teamList_->setUniformItemSizes(true);
    teams->addWidget(teamList_, 1);
#ifdef OKWW_NATIVE_ONLY
    auto emptyTeams=new QLabel("暂无队伍\n创建队伍，或从工坊导入",teamList_->viewport());
    emptyTeams->setObjectName("workshopEmptyTeams");emptyTeams->setAlignment(Qt::AlignCenter);
    emptyTeams->setProperty("caption",true);emptyTeams->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto emptyTeamsLayout=new QVBoxLayout(teamList_->viewport());
    emptyTeamsLayout->setContentsMargins(8,8,8,8);emptyTeamsLayout->addWidget(emptyTeams,1);
    auto reflectEmptyTeams=[this,emptyTeams]{emptyTeams->setVisible(teamList_->count()==0);};
    connect(teamList_->model(),&QAbstractItemModel::rowsInserted,emptyTeams,reflectEmptyTeams);
    connect(teamList_->model(),&QAbstractItemModel::rowsRemoved,emptyTeams,reflectEmptyTeams);
    connect(teamList_->model(),&QAbstractItemModel::modelReset,emptyTeams,reflectEmptyTeams);
    reflectEmptyTeams();
#endif
    allTeamModesButton_ = action("切换全部队伍为内置代码", "Sync", this, [this] {
        if (!settleCodeEdits())
            return;
        const auto mode = allTeamModesButton_->property("targetMode").toString();
        if (QMessageBox::question(this, "切换全部队伍代码", allTeamModesButton_->text() + "？",
                                  QMessageBox::Yes | QMessageBox::Cancel) == QMessageBox::Yes)
            switchTeamCode({{"op", "team_all_mode"}, {"mode", mode}});
    });
    teams->addWidget(allTeamModesButton_);
#ifdef OKWW_NATIVE_ONLY
    const auto alignTeamActions=[](QHBoxLayout *row){
        row->setSpacing(6);
        for(int i=0;i<row->count();++i)if(auto *button=qobject_cast<QPushButton*>(row->itemAt(i)->widget())){
            row->setStretch(i,1);
            button->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            button->setMinimumWidth(0);
            button->setFixedHeight(32);
            button->setProperty("workshopCommand",true);
        }
    };
#endif
    auto first = new QHBoxLayout;
    first->addWidget(action(
        "创建队伍", "Add", this,
        [this] {
            if (!settleCodeEdits())
                return;
            QDialog dialog(this);
            dialog.setObjectName("createTeamDialog");
            auto content = classic::dialogLayout(dialog, "创建队伍", "按出场顺序选择三名不同的角色。创建后可导入工坊连招或使用内置代码。", {560, 440});
            auto card = new QFrame;
            card->setObjectName("classicCard");
            auto form = new QFormLayout(card);
            classic::polishForm(form);
            content->addWidget(card);
            std::array<QComboBox *, 3> choices{};
            int slot = 0;
            for (auto &choice : choices) {
                choice = new classic::ComboBox;
                for (auto value : catalog_["characters"].toArray()) {
                    auto c = value.toObject();
                    choice->addItem(c["name"].toString(), c["id"].toString());
                }
                choice->setObjectName(QString("createTeamSlot%1").arg(slot+1));
                choice->setPlaceholderText("请选择角色");
                choice->setCurrentIndex(-1);
                form->addRow(QString("%1 号位角色").arg(++slot), choice);
            }
            content->addStretch();
            auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            buttons->button(QDialogButtonBox::Ok)->setText("创建队伍");
            buttons->button(QDialogButtonBox::Ok)->setProperty("primary", true);
            content->addWidget(buttons);
            auto confirm=buttons->button(QDialogButtonBox::Ok);
            auto validate=[&]{
                QSet<QString> unique;
                for(auto *choice:choices) {
                    const auto name=choice->currentData().toString();
                    if(!name.isEmpty())unique.insert(name);
                }
                confirm->setEnabled(unique.size()==int(choices.size()));
            };
            validate();
            for(int i=0;i<int(choices.size());++i){
                connect(choices[i], &QComboBox::currentIndexChanged, &dialog, [validate]{validate();});
                connect(choices[i], &QComboBox::activated, &dialog, [&,i](int selected){
                    if(selected<0)return;
                    const auto id=choices[i]->itemData(selected).toString();
                    for(int j=0;j<int(choices.size());++j){
                        if(j!=i&&choices[j]->currentData().toString()==id){
                            choices[i]->setCurrentIndex(-1);
                            return;
                        }
                    }
                    for(int offset=1;offset<int(choices.size());++offset){
                        auto *next=choices[(i+offset)%choices.size()];
                        if(next->currentIndex()>=0)continue;
                        QTimer::singleShot(55,next,[next]{
                            if(!next->isVisible()||next->currentIndex()>=0)return;
                            next->setFocus(Qt::OtherFocusReason);
                            next->showPopup();
                            next->setProperty("openedByTeamAdvance",true);
                        });
                        return;
                    }
                    confirm->setFocus(Qt::OtherFocusReason);
                });
            }
            choices.front()->setFocus(Qt::OtherFocusReason);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() == QDialog::Accepted) {
                QJsonArray team;
                for (auto choice : choices)
                    team.append(choice->currentData().toString());
                send({{"op", "team_create"}, {"team", team}}, [this](auto c) { setCatalog(c); });
            }
        },
        true));
    first->itemAt(0)->widget()->setObjectName("createTeamButton");
    first->addWidget(action("删除队伍", "Delete", this, [this] {
        auto team = selectedTeam();
        if (team.isEmpty() || !settleCodeEdits())
            return;
        if (QMessageBox::question(this, "删除队伍",
                                  "将此队伍移出列表？配置和草稿会移入个人数据目录的 deleted-teams，可找回。",
                                  QMessageBox::Yes | QMessageBox::Cancel) == QMessageBox::Yes)
            send({{"op", "team_delete"}, {"team", team["team"]}}, [this](auto c) { setCatalog(c); });
    }));
#ifdef OKWW_NATIVE_ONLY
    alignTeamActions(first);
#endif
    teams->addLayout(first);
    auto second = new QHBoxLayout;
    auto workshop = action("工坊", "BookShelf", this, [this] {
#ifdef OKWW_NATIVE_ONLY
        openWorkshop();
#else
        QDesktopServices::openUrl(QUrl("https://cfokwwchar.ok-script.com"));
#endif
    });
    workshop->setObjectName("openWorkshop");
    second->addWidget(workshop);
    auto importTeam = action("导入队伍", "Download", this, [this] {
        if (!settleCodeEdits())
            return;
        const auto path = QFileDialog::getOpenFileName(this, "导入 OK-WW / OK-WW-E 工坊队伍", {},
                                                       "Python 工坊队伍 (*.zip);;原生队伍包 (*.okww-team)");
        if (!path.isEmpty())
            importTeamArchive(path, [this](auto) {
                QMessageBox::information(this,"队伍已导入","已导入并启用工坊代码，可在队伍列表查看或切换回内置代码。");
            }, [this](const QString &error) {
                QMessageBox::warning(this,"队伍未导入",error);
            });
    });
    importTeam->setToolTip("直接选择工坊下载的队伍 ZIP，无需解压或转换为 C++。\n"
                           "导入后可切换内置 / 工坊代码，支持的键鼠操作通过所选盒子输出。\n"
                           "新增角色、额外依赖或特殊输入接口可能需要适配。");
    second->addWidget(importTeam);
#ifdef OKWW_NATIVE_ONLY
    alignTeamActions(second);
#endif
    teams->addLayout(second);
    auto importHint = new QLabel("兼容 OK-WW / OK-WW-E 工坊 ZIP");
    importHint->setObjectName("caption");
    importHint->setWordWrap(true);
    teams->addWidget(importHint);
    teamWarnings_ = new QLabel;
    teamWarnings_->setObjectName("teamConfigWarnings");
    teamWarnings_->setWordWrap(true);
    teamWarnings_->setTextFormat(Qt::PlainText);
    teamWarnings_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    teamWarnings_->hide();
    teams->addWidget(teamWarnings_);
#ifdef OKWW_NATIVE_ONLY
    auto syncHint = new QLabel("首次使用请打开工坊查看刷新状态，下载后可离线导入。");
    syncHint->setObjectName("workshopSyncSummary");
    syncHint->setWordWrap(true);
    teams->addWidget(syncHint);
    auto syncStatus = [this, syncHint, workshop](const QJsonObject &state) {
        const auto text = workshopActivityText(state);
        syncHint->setText(text.section('\n', 0, 0).left(160));
        syncHint->setToolTip(text);
        workshop->setText(state["busy"].toBool() ? "工坊 · 正在刷新…" :
            state["error"].toString().isEmpty() ? "工坊" : "工坊 · 刷新失败");
    };
    connect(this, &Window::workshopActivityChanged, syncHint, syncStatus);
    if (!workshopActivity_.isEmpty()) syncStatus(workshopActivity_);
#endif
    auto third = new QHBoxLayout;
    third->addWidget(action("导出队伍", "Share", this, [this] {
        const auto team = selectedTeam();
        if (team.isEmpty() || !settleCodeEdits())
            return;
        const bool python = team["python"].toBool();
        const auto extension = python ? QString(".zip") : QString(".okww-team");
        auto path = QFileDialog::getSaveFileName(this, "导出队伍", {},
                                                 python ? "工坊队伍 (*.zip)" : "原生队伍包 (*.okww-team)");
        if (path.isEmpty())
            return;
        if (!path.endsWith(extension, Qt::CaseInsensitive))
            path += extension;
        send({{"op", "team_export"}, {"team", team["team"]}, {"path", path}},
             [this](auto) { log("队伍已导出。"); });
    }));
    auto upload = action("上传队伍", "GitHub", this, [] {});
    upload->setEnabled(false);
    upload->setToolTip("可在工坊网站提交导出的 Python ZIP 队伍包。");
    third->addWidget(upload);
#ifndef OKWW_NATIVE_ONLY
    third->addWidget(action("跑轴复盘", "History", this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle("跑轴记录与复盘");
        dialog.resize(860, 520);
        auto rootLayout = new QVBoxLayout(&dialog);
        auto split = new QHBoxLayout;
        auto runList = new QListWidget;
        runList->setMaximumWidth(280);
        auto timeline = new QTableWidget(0, 4);
        timeline->setHorizontalHeaderLabels({"时间(s)", "事件", "详情", "变奏"});
        timeline->horizontalHeader()->setStretchLastSection(false);
        timeline->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        timeline->setEditTriggers(QAbstractItemView::NoEditTriggers);
        timeline->setSelectionBehavior(QAbstractItemView::SelectRows);
        split->addWidget(runList);
        split->addWidget(timeline, 1);
        rootLayout->addLayout(split, 1);
        auto summary = new QLabel("选择左侧一条战斗记录查看时间线。");
        summary->setWordWrap(true);
        rootLayout->addWidget(summary);
        auto bar = new QHBoxLayout;
        auto copyBtn = new QPushButton("复制本局 JSON");
        auto openDirBtn = new QPushButton("打开记录目录");
        auto closeBtn = new QPushButton("关闭");
        bar->addWidget(copyBtn);
        bar->addWidget(openDirBtn);
        bar->addStretch();
        bar->addWidget(closeBtn);
        rootLayout->addLayout(bar);

        const auto runs = runtime::AxisRunRecorder::listRuns(data_, 80);
        for (const auto &run : runs) {
            QStringList party;
            for (const auto &m : run["party"].toArray())
                party.append(characterName(m.toString()));
            const auto label = QString("%1 · %2\n%3 · %4s · 切人 %5 次")
                                   .arg(run["started_at"].toString().mid(5, 14).replace('T', ' '),
                                        run["task"].toString(),
                                        party.isEmpty() ? "未知队伍" : party.join("/"))
                                   .arg(run["duration"].toDouble(), 0, 'f', 1)
                                   .arg(run["switch_count"].toInt());
            auto item = new QListWidgetItem(label);
            item->setData(Qt::UserRole, run);
            runList->addItem(item);
        }
        connect(runList, &QListWidget::currentItemChanged, &dialog, [&](QListWidgetItem *cur) {
            timeline->setRowCount(0);
            if (!cur)
                return;
            const auto run = cur->data(Qt::UserRole).toJsonObject();
            const auto events = run["events"].toArray();
            summary->setText(QString("任务：%1 | 耗时：%2s | 切人：%3 次（变奏 %4 次） | 结束：%5")
                                 .arg(run["task"].toString())
                                 .arg(run["duration"].toDouble(), 0, 'f', 1)
                                 .arg(run["switch_count"].toInt())
                                 .arg(run["intro_count"].toInt())
                                 .arg(run["reason"].toString()));
            timeline->setRowCount(events.size());
            for (int i = 0; i < events.size(); ++i) {
                const auto e = events[i].toObject();
                const auto type = e["type"].toString();
                QString detail;
                QString introText;
                if (type == "switch") {
                    detail = QString("%1号(%2) → %3号(%4) · %5")
                                 .arg(e["from"].toInt())
                                 .arg(characterName(e["from_name"].toString()))
                                 .arg(e["to"].toInt())
                                 .arg(characterName(e["to_name"].toString()))
                                 .arg(e["reason"].toString());
                    introText = e["has_intro"].toBool() ? "是" : "否";
                } else if (type == "f_grace_start") {
                    detail = QString("开启按 F 开战保护期 (%1s)").arg(e["grace"].toDouble(), 0, 'f', 1);
                } else if (type == "f_grace_end") {
                    detail = e["locked"].toBool() ? "已锁定目标，结束保护期" : "保护期超时结束";
                } else if (type == "combat_start") {
                    detail = "进入战斗：" + e["task"].toString();
                } else if (type == "combat_end") {
                    detail = "结束战斗：" + e["reason"].toString();
                }
                timeline->setItem(i, 0, new QTableWidgetItem(QString::number(e["t"].toDouble(), 'f', 2)));
                timeline->setItem(i, 1, new QTableWidgetItem(type));
                timeline->setItem(i, 2, new QTableWidgetItem(detail));
                timeline->setItem(i, 3, new QTableWidgetItem(introText));
            }
        });
        if (runList->count() > 0)
            runList->setCurrentRow(0);
        connect(copyBtn, &QPushButton::clicked, &dialog, [&] {
            if (auto item = runList->currentItem()) {
                QApplication::clipboard()->setText(QString::fromUtf8(
                    QJsonDocument(item->data(Qt::UserRole).toJsonObject()).toJson(QJsonDocument::Indented)));
                log("已复制本局跑轴记录 JSON。");
            }
        });
        connect(openDirBtn, &QPushButton::clicked, &dialog, [&] {
            const QString dir = runtime::AxisRunRecorder::directory(data_);
            QDir().mkpath(dir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
        });
        connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);
        dialog.exec();
    }));
#endif
#ifdef OKWW_NATIVE_ONLY
    alignTeamActions(third);
#endif
    teams->addLayout(third);
#ifdef OKWW_NATIVE_ONLY
    auto right = new QFrame;
    right->setObjectName("workshopEditorFrame");
    right->setAccessibleName("角色代码编辑区");
#else
    auto right = new QWidget;
#endif
    auto editor = new QVBoxLayout(right);
#ifdef OKWW_NATIVE_ONLY
    editor->setContentsMargins(10, 8, 10, 8);
#else
    editor->setContentsMargins(8, 0, 0, 0);
#endif
    editor->setSpacing(6);
    auto top = new QHBoxLayout;
    characterPortrait_ = new classic::AspectImageLabel;
    characterPortrait_->setObjectName("characterPortrait");
    characterPortrait_->setFixedSize(52, 52);
    characterPortrait_->setContentsMargins(2, 2, 2, 2);
    characterPortrait_->setAlignment(Qt::AlignCenter);
    top->addWidget(characterPortrait_);
    top->addWidget(new QLabel("角色代码"));
    member_ = new classic::ComboBox;
    member_->setObjectName("characterMember");
    member_->setMinimumWidth(190);
    top->addWidget(member_);
    top->addStretch();
    top->addWidget(action("询问 AI", "Robot", this, [this] {
        QApplication::clipboard()->setText(
            (editingSource_.endsWith(".py")
                 ? QString("请协助检查这段 OKWW Python 工坊角色代码，保留原有连招和双机输入接口。\n\n")
                 : editingSource_.endsWith(".rs")
                       ? QString("请协助检查这段 OKWW Rust 角色代码，保留原有连招顺序和双机输入接口。\n\n")
                       : QString("请协助检查这段 OKWW C++ 宿主接口代码，保留调用顺序和双机输入接口。\n\n")) +
            code_->toPlainText());
        log("代码和提问模板已复制，可粘贴到你使用的 AI 中。");
    }));
    editor->addLayout(top);
    teamCompatibility_ = new QLabel("双机导入：键鼠指令通过所选盒子输出");
    teamCompatibility_->setWordWrap(true);
    editor->addWidget(teamCompatibility_);
    auto files = new QHBoxLayout;
    files->addWidget(new QLabel("代码文件"));
    codeSource_ = new classic::ComboBox;
    codeSource_->setObjectName("characterSource");
    codeSource_->setMinimumContentsLength(18);
    codeSource_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    files->addWidget(codeSource_, 1);
    codeView_ = new classic::ComboBox;
    codeView_->setObjectName("characterCodeView");
    codeView_->addItem("当前使用的代码", "active");
    files->addWidget(codeView_);
#ifdef OKWW_NATIVE_ONLY
    editor->addLayout(files);
#else
    auto hiddenFiles = new QWidget;
    hiddenFiles->setLayout(files);
    hiddenFiles->hide();
    editor->addWidget(hiddenFiles);
#endif
    code_ = new classic::CodeEditor;
    code_->setObjectName("codeEditor");
#ifdef OKWW_NATIVE_ONLY
    code_->setMinimumHeight(220);
#else
    code_->setMinimumHeight(360);
#endif
    editor->addWidget(code_, 1);
    auto bottom = new QHBoxLayout;
#ifdef OKWW_NATIVE_ONLY
    bottom->setSpacing(6);
#endif
    teamStatus_ = new QLabel;
    teamStatus_->setObjectName("caption");
    bottom->addWidget(teamStatus_, 1);
    teamModeButton_ = action("切换为内置代码", "Sync", this, [this] {
        if (!settleCodeEdits())
            return;
        const auto team = selectedTeam();
        if (!team.isEmpty())
            switchTeamCode({{"op", "team_mode"},
                  {"team", team["team"]},
                  {"mode", team["mode"] == "import" ? "builtin" : "import"}});
    });
    teamModeButton_->setObjectName("teamCodeMode");
    bottom->addWidget(teamModeButton_);
    saveCodeButton_ = action("保存", "Save", this, [this] { saveCurrentCode(); }, true);
    saveCodeButton_->setToolTip("保存 C++ 源码草稿；编译并导入原生队伍包后生效。");
    bottom->addWidget(saveCodeButton_);
    editor->addLayout(bottom);
#ifdef OKWW_NATIVE_ONLY
    teamEditorLeft_=left;teamEditorRight_=right;
    teamEditorDetailLeft_=new QWidget;
    teamEditorDetailRight_=new QWidget;
    for(auto host:{teamEditorDetailLeft_,teamEditorDetailRight_}){
        auto slot=new QVBoxLayout(host);slot->setContentsMargins(0,0,0,0);slot->setSpacing(0);
        splitter->addWidget(host);
    }
    mountTeamEditors(false);
#else
    splitter->addWidget(left);splitter->addWidget(right);
#endif
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({260, 760});
    layout->addWidget(splitter);
    connect(teamList_, &QListWidget::currentRowChanged, this, &Window::showTeam);
    connect(member_, &QComboBox::currentIndexChanged, this, &Window::loadCode);
    connect(codeSource_, &QComboBox::activated, this,
            [this] { requestTeamCode(codeSource_->currentData().toString()); });
    connect(codeView_, &QComboBox::activated, this, [this] { loadCode(); });
    return page;
}
#ifdef OKWW_NATIVE_ONLY
void Window::mountTeamEditors(bool home) {
    auto put=[](QWidget *panel,QWidget *host){
        if(!panel||!host||panel->parentWidget()==host)return;
        // Move the real editor and actions: no duplicate documents, unsaved
        // code, selection signals, or bypasses of the original confirmations.
        panel->setParent(host);
        host->layout()->addWidget(panel);
        panel->show();
    };
    put(teamEditorLeft_,home?teamEditorHomeLeft_:teamEditorDetailLeft_);
    put(teamEditorRight_,home?teamEditorHomeRight_:teamEditorDetailRight_);
}
#endif
void Window::updateCharacterPortrait() {
    if (!characterPortrait_)
        return;
    auto members = selectedTeam()["team"].toArray();
    const auto selected = member_->currentData().toString();
    characterPortrait_->clear();
    if (selected.isEmpty() || !members.contains(selected))
        return;
    static QHash<QString, QPixmap> cache;
    const auto key = root_ + '/' + selected;
    if (!cache.contains(key)) {
        cache.insert(key, QPixmap(root_ + "/native/resources/portraits/" + selected + ".png"));
    }
    const auto portrait = cache.value(key);
    if (portrait.isNull()) {
        characterPortrait_->setText(characterName(selected).left(1));
        characterPortrait_->setToolTip(characterName(selected) + "（暂无完整头像）");
    } else {
        characterPortrait_->setPixmap(portrait);
        characterPortrait_->setToolTip(characterName(selected));
    }
}
void Window::restoreCodeSelection() {
    QSignalBlocker teamBlock(teamList_), memberBlock(member_), sourceBlock(codeSource_), viewBlock(codeView_);
    for (int i = 0; i < teamList_->count(); ++i)
        if (teamList_->item(i)->data(Qt::UserRole).toJsonObject()["team"].toArray() == editingTeam_)
            teamList_->setCurrentRow(i);
    member_->setCurrentIndex(member_->findData(editingMember_));
    codeSource_->setCurrentIndex(codeSource_->findData(editingSource_));
    codeView_->setCurrentIndex(codeView_->findData(editingView_));
    updateCharacterPortrait();
}
void Window::requestTeamCode(const QString &requested) {
#ifdef OKWW_NATIVE_ONLY
    if (loading_ || !engineReady_ || teamOperation_)
        return;
    const auto team = selectedTeam()["team"].toArray();
    const auto member = member_->currentData().toString();
    const auto view = codeView_->currentData().toString();
    if (team.isEmpty() || member.isEmpty()) {
        ++codeRequest_;
        QSignalBlocker sourceBlock(codeSource_);
        codeSource_->clear();
        codeSource_->setToolTip("选中队伍与角色后显示代码文件");
        teamCompatibility_->setText("从左侧选择一支队伍，再选角色查看代码。");
        teamStatus_->setText("尚未选择队伍");
        code_->clear();
        code_->setPlaceholderText("所选角色的代码会显示在这里");
        code_->setReadOnly(true);
        saveCodeButton_->setEnabled(false);
        characterPortrait_->clear();
        return;
    }
    code_->setPlaceholderText({});
    if (code_->document()->isModified()) {
        if (team == editingTeam_ && member == editingMember_ && view == editingView_ &&
            requested == editingSource_)
            return;
        if (!settleCodeEdits()) {
            restoreCodeSelection();
            return;
        }
    }
    const int request = ++codeRequest_;
    updateCharacterPortrait();
    code_->clear();
    code_->setReadOnly(true);
    code_->document()->setModified(false);
    saveCodeButton_->setEnabled(false);
    teamCompatibility_->setText("正在读取所选角色的代码…");
    send(
        {{"op", "team_editor"}, {"team", team}, {"member", member}, {"source", requested}, {"view", view}},
        [this, team, member, view, request](auto result) {
            if (request != codeRequest_ || selectedTeam()["team"].toArray() != team ||
                member_->currentData().toString() != member || codeView_->currentData().toString() != view)
                return;
            QSignalBlocker sourceBlock(codeSource_);
            codeSource_->clear();
            for (auto value : result["file_choices"].toArray()) {
                const auto file = value.toObject();
                codeSource_->addItem(file["label"].toString(), file["id"].toString());
            }
            codeSource_->setCurrentIndex(codeSource_->findData(result["source_file"].toString()));
            codeSource_->setToolTip(result["source_file"].toString());
            editingTeam_ = team;
            editingMember_ = member;
            editingSource_ = result["source_file"].toString();
            editingView_ = view;
            editingMode_ = result["active_mode"].toString();
            code_->document()->setProperty("codeLanguage", result["language"].toString());
            code_->setPlainText(result["code"].toString());
            code_->setReadOnly(result["read_only"].toBool(true));
            code_->document()->setModified(false);
            saveCodeButton_->setEnabled(!code_->isReadOnly());
            const QString kind = result["code_kind"] == "builtin"  ? "内置 Rust 连招"
                                 : result["code_kind"] == "python" ? "Python 工坊连招"
                                                                   : "导入队伍连招";
            saveCodeButton_->setToolTip(result["code_kind"] == "python"
                                            ? "保存并校验 Python 工坊代码，下次战斗载入生效。"
                                            : "保存 C++ 源码草稿，重新编译并导入后生效。");
            QString description = characterName(member) + " · " + kind + "。" + result["message"].toString();
            if (result["view_only"].toBool())
                description = "仅查看保留的导入代码；当前仍使用内置连招。" + description;
            if (result["draft"].toBool())
                description += " 当前显示未编译草稿，实际执行仍使用已编译模块。";
            teamCompatibility_->setText(description);
            QTextCursor cursor(
                code_->document()->findBlockByLineNumber(std::max(0, result["focus_line"].toInt(1) - 1)));
            code_->setTextCursor(cursor);
            code_->ensureCursorVisible();
            updateCharacterPortrait();
        },
        [this, request](QString error) {
            if (request != codeRequest_)
                return;
            teamCompatibility_->setText("读取所选代码失败：" + error);
            code_->setPlainText("// " + error);
            code_->document()->setModified(false);
        });
#else
    Q_UNUSED(requested);
#endif
}
} // namespace okww
