#include "daily_task_routes.hpp"
#include "aurora.hpp"
#include "device_workspace.hpp"
#include "runtime/endgame_policy.hpp"
#include "nebula_content.hpp"

namespace okww {
using namespace aurora;

QJsonObject Window::taskById(const QString &id) const {
    for (const auto &value:catalog_.value("tasks").toArray())
        if (value.toObject().value("id")==id) return value.toObject();
    return {};
}

namespace {
class DungeonTab final : public QToolButton {
  protected:
    void paintEvent(QPaintEvent *)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool dark=palette().window().color().lightness()<128,active=isChecked();
        const auto body=QRectF(rect()).adjusted(1,1,-1,-1);
        if(active||underMouse()){
            p.setBrush(QColor(active?(dark?"#322451":controls::day().tint):(dark?"#252b42":controls::day().hover)));
            p.setPen(Qt::NoPen);p.drawRoundedRect(body,6,6);
        }
        if(hasFocus()){
            p.setBrush(Qt::NoBrush);p.setPen(QColor(dark?"#a484e9":controls::day().accent));
            p.drawRoundedRect(body,6,6);
        }
        auto f=font();f.setPixelSize(13);f.setWeight(active?QFont::DemiBold:QFont::Normal);p.setFont(f);
        p.setPen(QColor(active?(dark?"#f3ebff":controls::day().onTint):(dark?"#c8cbdb":controls::day().muted)));
        p.drawText(rect().adjusted(0,0,0,-1),Qt::AlignCenter,text());
        if(active){
            p.setPen(Qt::NoPen);p.setBrush(QColor(dark?"#b697ff":controls::day().accent));
            p.drawRoundedRect(QRectF(width()/2.-10,height()-4,20,2),1,1);
        }
    }
};
class SectionTitle final : public QLabel {
    const QString title_;
    void refresh() {
        const int slash=title_.indexOf('/');
        if(slash<=0) {setTextFormat(Qt::PlainText);setText(title_);return;}
        const bool dark=qApp->palette().window().color().lightness()<128;
        const bool tinted=title_.startsWith("副本配置")||title_.startsWith("任务队列")||title_.startsWith("设置");
        const auto accent=tinted?(dark?"#c5acf9":controls::day().onTint):(dark?"#d5d7e6":controls::day().muted);
        setTextFormat(Qt::RichText);
        setText(title_.left(slash).trimmed().toHtmlEscaped()+
            QString(" <span style='color:%1'> / </span> <span style='color:%2'>%3</span>")
            .arg(dark?"#9398b0":controls::day().muted,accent,title_.mid(slash+1).trimmed().toHtmlEscaped()));
    }
  public:
    explicit SectionTitle(const QString &title):title_(title) {
        setObjectName("pageTitle");setAccessibleName(title);refresh();
    }
  protected:
    void changeEvent(QEvent *event)override{
        QLabel::changeEvent(event);
        if(event->type()==QEvent::PaletteChange||event->type()==QEvent::StyleChange)refresh();
    }
};
} // namespace
QWidget *Window::guideHeader(QString title,QString subtitle,QString section) {
    QWidget *banner=section=="daily"?new QWidget:static_cast<QWidget*>(new Banner);
    banner->setObjectName(section=="daily"?"dailyClassicHeader":"workspaceBanner");
    if(section=="daily")banner->setMinimumHeight(76);
    auto layout=new QBoxLayout(QBoxLayout::LeftToRight,banner);
    const bool settingsSection=section=="settings" || section=="logs" || section=="about";
    const bool dungeon=section=="daily"||section=="endgame";
    layout->setContentsMargins(1,5,settingsSection?1:8,7);layout->setSpacing(settingsSection?0:9);
    auto heading=new QVBoxLayout; heading->setSpacing(3); heading->addStretch();
    auto text=new SectionTitle(title);
    heading->addWidget(text);
    auto sub=label(subtitle,"pageSub"); sub->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred); sub->setToolTip(subtitle);
    heading->addWidget(sub); heading->addStretch();
    layout->addLayout(heading,1);
    if(!section.isEmpty()){
        auto rail=new QWidget;rail->setObjectName(dungeon?"dungeonTopTabs":"sectionRail");rail->setAttribute(Qt::WA_StyledBackground);
        auto tabs=new QHBoxLayout(rail);tabs->setContentsMargins(4,3,4,3);tabs->setSpacing(1);
        if(settingsSection) {
            rail->setProperty("settingsNav",true);
            tabs->setContentsMargins(0,0,0,0);tabs->setSpacing(6);
        }
        if(dungeon){tabs->setContentsMargins(3,3,3,3);tabs->setSpacing(2);}
        auto nav=[&](QString display, QString id) {
            QToolButton *item=nullptr;
            if(dungeon){
                item=new DungeonTab;item->setText(display);item->setAccessibleName(display);item->setCheckable(true);
                connect(item,&QToolButton::clicked,banner,[this,id]{navigate(id);});
            }else item=segment(display,banner,[this,id]{ navigate(id); });
            item->setChecked(id==section); item->setProperty("sectionLink",id);
            item->setCursor(Qt::PointingHandCursor);item->setMinimumHeight(29);
            if(settingsSection||dungeon){
                // Each page owns its rail. Restore its current selection on a
                // repeated click and on return, independently of the last press.
                item->setFixedSize(dungeon?78:136,dungeon?29:36);
                connect(item,&QToolButton::clicked,item,[item,active=(id==section)]{
                    const QSignalBlocker block(item);
                    item->setChecked(active);
                });
            }
            tabs->addWidget(item);
        };
        if(settingsSection){
            // Settings and About are separate left-navigation entries. Logs belong to diagnostics.
        } else if(dungeon){
            nav("日常","daily");nav("高难","endgame");
        } else if(section=="axis" || section=="teamHub"){
            nav("队伍与工坊","teamHub"); nav("跑轴专属台","axis");
        }
        rail->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        layout->addWidget(rail,0,Qt::AlignVCenter);
        if(dungeon){
            auto *tools=new QWidget;tools->setObjectName("dungeonHeaderTools");
            tools->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            auto *holder=row(4);tools->setLayout(holder);holder->addStretch(1);
            layout->addWidget(tools,1,Qt::AlignVCenter);
        }else if(settingsSection)layout->addStretch(1);
    }
    return banner;
}

QWidget *Window::triggerBattleChoices(QWidget *parent) {
    auto host=new QWidget(parent);host->setObjectName("triggerBattleChoices");
    auto bar=row(6);bar->setContentsMargins(0,0,0,0);host->setLayout(bar);
    auto *group=new QButtonGroup(host);
    for(int i=0;i<2;++i){
        auto *mode=new QPushButton(i==0?"自动战斗":"按 F 开启战斗");
        mode->setObjectName(i==0?"quickRecognition":"quickForcedF");
        mode->setToolTip(i==0?"识别到战斗后接管；再次点击关闭。":"在支持的副本中按 F 开战，大世界仍按识别接管；再次点击关闭。");
        mode->setProperty("modeSelect",true);mode->setCheckable(true);mode->setFixedHeight(34);
        group->addButton(mode,i);bar->addWidget(mode);
    }
    auto sync=[this,group=QPointer<QButtonGroup>(group)]{
        if(!group)return;
        const auto task=taskById("AutoCombatTask");
        const auto mode=value(task,"Global Battle Mode").toString();
        group->setExclusive(false);
        for(int i=0;i<2;++i){
            group->button(i)->setChecked(mode==(i==0?"recognition":"forced_f"));
            group->button(i)->setEnabled(engineReady_&&!task.isEmpty()&&task["native_supported"].toBool(true)&&pendingFieldWrites_==0);
        }
        group->setExclusive(true);
    };
    refreshTriggerBattle_=sync;
    connect(group,&QButtonGroup::idClicked,host,[=,this](int selection){
        if(pendingFieldWrites_||!engineReady_){sync();return;}
        const auto current=value(taskById("AutoCombatTask"),"Global Battle Mode").toString();
        const auto wanted=runtime::selectedBattleMode(current,selection==0?"recognition":"forced_f");
        ++pendingFieldWrites_;sync();
        send({{"op","task_config"},{"task","AutoCombatTask"},{"key","Global Battle Mode"},{"value",wanted}},
             [=,this](auto catalog){
                 --pendingFieldWrites_;setCatalog(catalog);sync();
                 if(workspaceId_=="endgame"&&refreshEndgame_)refreshEndgame_();
             },[=,this](const QString &error){
                 --pendingFieldWrites_;log("全局战斗保存失败："+error);sync();
             });
    });
    sync();
    return host;
}

namespace {
QString statusText(runtime::TaskQueue::Status status) {
    using S=runtime::TaskQueue::Status;
    switch(status) {
    case S::Waiting:return "等待中";
    case S::Running:return "运行中";
    case S::Completed:return "已完成";
    case S::Failed:return "失败";
    case S::Skipped:return "已跳过";
    case S::Paused:return "已中断";
    }
    return {};
}
}
void Window::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    if(pages_)fitPage(pages_->currentWidget(),width(),height());
    updateDockVisibility();
}
void Window::updateDockVisibility() {
    if(!dockPanel_ || !dockToggle_) return;
    const bool suppress=workspaceId_=="dualpc"||workspaceId_=="deviceHub"||workspaceId_=="settings"||workspaceId_=="logs"||workspaceId_=="about"||workspaceId_=="Game Hotkey"||workspaceId_=="Character Config"||workspaceId_=="Task Recovery"||workspaceId_=="triggers";
    const bool allowed=!suppress&&workspaceId_!="queue"&&workspaceId_!="axis"&&workspaceId_!="teamHub";
    const bool raid=workspaceId_=="endgame";
    const int threshold=raid?920:workspaceId_=="home"?qMax(880,dockBreakpoint_):dockBreakpoint_;
    const bool inlineAvailable=allowed&&height()>=threshold;
    const bool show=inlineAvailable&&!dockCollapsed_;
    dockToggle_->setProperty("openQueuePage",!inlineAvailable);
    const bool compact=height()<(raid?1020:workspaceId_=="home"?960:890);
    if(show && dockPanel_->height()!=(compact?171:222)) {
        dockPanel_->setFixedHeight(compact?171:222);
        auto actions=dockPanel_->findChild<QVBoxLayout*>("dockActions");
        if(actions){
            actions->setSpacing(compact?3:5);
            for(int i=0;i<actions->count();++i)actions->itemAt(i)->widget()->setFixedHeight(compact?25:31);
        }
        if(auto table=dockPanel_->findChild<QTableWidget*>("dockQueue")){
            table->verticalHeader()->setMinimumSectionSize(22);
            table->verticalHeader()->setDefaultSectionSize(compact?27:39);
            table->horizontalHeader()->setFixedHeight(compact?25:30);
        }
    }
    dockPanel_->setVisible(show);
    dockToggle_->setVisible(!suppress&&workspaceId_!="queue");
    dockToggle_->setText(!allowed||height()<threshold ? QString("任务队列  %1  ›").arg(taskQueue_.items().size()) :
                         show ? "收起队列  ﹀" : QString("展开队列  %1  ︿").arg(taskQueue_.items().size()));
}
QWidget *Window::queueDock() {
    auto host=new QWidget;
    host->setObjectName("queueDock"); host->setFixedHeight(222);
    auto wrap=box(host,0,0);wrap->setContentsMargins(16,5,16,4);
    auto dock=panel("dockSurface");wrap->addWidget(dock);
    auto h=row(15);h->setContentsMargins(17,10,17,10);dock->setLayout(h);
    auto summary=new QVBoxLayout; summary->setSpacing(6);
    auto title=button("任务队列",host,[this]{navigate("queue");},"BookShelf");title->setToolTip("打开完整任务队列");
    title->setProperty("dockTitle",true);summary->addWidget(title);
    const QStringList marks{"▷","◷","✓","×"};
    auto hr=new QFrame;hr->setObjectName("hairline");hr->setFixedHeight(1);summary->addWidget(hr);
    std::array<QLabel*,4> counts{};
    int a=0;
    for (const QString &name:QStringList{"运行中","等待中","已完成","失败"}) {
        auto line=row(10);auto dot=label(marks[a],"dockKey");dot->setProperty("dockMarker",a);dot->setFixedWidth(16);line->addWidget(dot);line->addWidget(label(name,"dockKey"));line->addStretch();
        auto v=label("0","cardTitle");counts[a++]=v;line->addWidget(v);summary->addLayout(line,1);
    }
    h->addLayout(summary,11);
    auto rule=[](){auto line=new QFrame;line->setObjectName("hairline");line->setFixedWidth(1);return line;};h->addWidget(rule());
    auto table=new QTableWidget(0,6);table->setObjectName("dockQueue");
    auto delegate=new DockDelegate(table);table->setItemDelegate(delegate);table->setMouseTracking(true);
    table->setHorizontalHeaderLabels({"#","任务名称","类型","目标 / 配置","循环","状态"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);table->setShowGrid(false);table->setFrameShape(QFrame::NoFrame);
    table->setAlternatingRowColors(true);table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(39);
    auto head=table->horizontalHeader();head->setMinimumSectionSize(30);head->setFixedHeight(30);
    head->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    head->setSectionResizeMode(QHeaderView::Fixed);head->resizeSection(0,62);head->resizeSection(2,100);head->resizeSection(4,82);
    head->resizeSection(5,202);head->setSectionResizeMode(1,QHeaderView::Stretch);head->setSectionResizeMode(3,QHeaderView::Stretch);
    auto center=new QWidget;auto centerLayout=box(center,0,0);centerLayout->addWidget(table,1);
    auto blank=label("队列为空。到副本配置保存参数后加入，或在右侧添加任务。","caption",true);
    blank->setAlignment(Qt::AlignCenter);blank->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto overlay=box(table->viewport(),12);overlay->addWidget(blank,1);
    h->addWidget(center,84);h->addWidget(rule());
    auto actionBox=new QVBoxLayout;actionBox->setObjectName("dockActions");actionBox->setSpacing(5);
    auto select=[this,table] {
        if(auto list=findChild<QListWidget *>("queueItems"); list && table->currentRow()>=0)
            list->setCurrentRow(table->currentRow());
    };
    auto invoke=[this](QString name){if(auto b=findChild<QPushButton *>(name)) b->click();};
    auto add=button("添加任务",host,[this]{navigate("queue");},"Add");
    add->setProperty("dockAdd",true);
    auto begin=button("开始队列",host,[=]{invoke("queueStart");},"Play",true);
    auto pause=button("暂停队列",host,[=]{invoke("queuePause");});
    auto skip=button("跳过当前",host,[=]{invoke("queueSkip");});
    auto clear=button("清空等待",host,[=]{invoke("queueClear");});
    for(auto b:{add,begin,pause,skip,clear}) { b->setFixedHeight(31); actionBox->addWidget(b); }
    h->addLayout(actionBox,11);
    delegate->activate=[=](int rowIndex,int k){
        auto item=table->item(rowIndex,5);if(!item)return;
        const auto key=item->data(Qt::UserRole);
        QTimer::singleShot(0,table,[=]{
            auto current=table->item(rowIndex,5);
            if(!current||current->data(Qt::UserRole)!=key||!table->model()->property("reorder").toBool())return;
            table->selectRow(rowIndex);select();invoke(k?"queueDown":"queueUp");
            const int moved=rowIndex+(k?1:-1);
            if(auto target=table->item(moved,5);target&&target->data(Qt::UserRole)==key)table->selectRow(moved);
        });
    };
    connect(table,&QTableWidget::cellDoubleClicked,host,[this,select]{navigate("queue");select();});
    table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(table,&QWidget::customContextMenuRequested,host,[=,this](QPoint pt){
        int current=table->rowAt(pt.y());if(current<0)return;
        table->selectRow(current);select(); QMenu menu;
        auto link=[&](QString name,QString command){
            auto action=menu.addAction(name);
            auto target=findChild<QPushButton*>(command);action->setEnabled(target&&target->isEnabled());
            connect(action,&QAction::triggered,host,[=]{invoke(command);});
        };
        link("上移","queueUp");link("下移","queueDown");link("查看保存的参数","queueInspect");link("删除","queueRemove");
        menu.exec(table->viewport()->mapToGlobal(pt));
    });
    refreshDock_=[=,this] {
        using Status=runtime::TaskQueue::Status;
        const auto &items=taskQueue_.items();
        const int selected=table->currentRow();const auto oldScroll=table->verticalScrollBar()->value();
        QSignalBlocker block(table);table->setUpdatesEnabled(false);
        table->model()->setProperty("reorder",!taskQueue_.running()&&taskQueue_.activeId().isEmpty()&&!taskQueue_.waitingForIdle());
        const bool empty=items.isEmpty();blank->setVisible(empty);table->setRowCount(int(items.size()));
        std::array<int,4> totals{};
        int activeRow=-1;
        for(int i=0;i<items.size();++i) {
            const auto &it=items[i];
            const bool active=it.id==taskQueue_.activeId();
            if(active) {activeRow=i; ++totals[0];}
            else if(it.enabled && it.status==Status::Waiting) ++totals[1];
            if(it.status==Status::Completed) ++totals[2];
            if(it.status==Status::Failed) ++totals[3];
            QString status=it.enabled?statusText(it.status):QString("已停用");
            if(active&&it.status==Status::Waiting)status="启动中";
            if(active&&queueProgress_["total"].toDouble()>0) status+=QString("  %1%").arg(
                std::clamp(int(100.*queueProgress_["current"].toDouble()/queueProgress_["total"].toDouble()),0,100));
            const auto repeat=it.repeats==1?QString("1 次"):QString("%1 / %2").arg(it.completedRuns).arg(it.repeats);
            QStringList cells{QString::number(i+1),it.title,itemKind(it.task),targetSummary(it.task,it.config),repeat,status};
            for(int k=0;k<cells.size();++k) {
                auto *cell=table->item(i,k);if(!cell){cell=new QTableWidgetItem;table->setItem(i,k,cell);}
                if(k==5)cell->setData(Qt::UserRole,it.id);
                cell->setText(cells[k]);cell->setToolTip(it.error.isEmpty()?cells[k]:it.error);
                const bool dark=host->palette().window().color().lightness()<128;
                if(active) cell->setBackground(QColor(dark?"#362d62":controls::day().tint)); else cell->setBackground(QBrush{});
                QColor color=host->palette().text().color();
                if(k==5) {
                    if(it.status==Status::Completed)color=QColor(dark?"#70dbb6":"#04754b");
                    if(it.status==Status::Failed)color=QColor(dark?"#ff92a6":"#a70232");
                    if(active)color=QColor(dark?"#cab7ff":controls::day().onTint);
                }
                cell->setForeground(color);
            }
        }
        if(selected>=0 && selected<items.size()) table->selectRow(selected);
        else if(!empty) table->selectRow(activeRow>=0?activeRow:0);
        if(activeRow>=0 && table->property("activeId").toString()!=taskQueue_.activeId()) table->scrollToItem(table->item(activeRow,0));
        else table->verticalScrollBar()->setValue(oldScroll);
        table->setProperty("activeId",taskQueue_.activeId());table->setUpdatesEnabled(true);
        for(int i=0;i<4;++i) counts[i]->setText(QString::number(totals[i]));
        auto mirror=[this](QPushButton *button,QString name){auto other=findChild<QPushButton*>(name);button->setEnabled(other&&other->isEnabled());button->setToolTip(other?other->toolTip():QString{});};
        mirror(begin,"queueStart");mirror(pause,"queuePause");mirror(skip,"queueSkip");mirror(clear,"queueClear");
        updateDockVisibility();
    };
    return host;
}

QWidget *Window::dualWorkspace(QWidget *devices) {
    auto page=new QWidget;auto root=box(page,14,8);root->setContentsMargins(16,0,16,4);
    root->addWidget(guideHeader("双机设置  /  采集与硬件控制","先选连接方式，确认画面后再启动线程。仅连接预览不会运行任务。"));
    auto body=row(14);root->addLayout(body,1);
    auto left=panel();left->setMinimumWidth(298);auto l=box(left,14,10);
    auto form=new QWidget;auto formLayout=box(form,0,10);
    auto drawer=new device_ui::SourceDrawer(captureSource_,form);
    l->addWidget(drawer,1);
    // All three panes reuse the controls owned by devicePage(). There is one
    // validator, one auto-save draft, one preview and one start/stop owner.
    auto tabs=row(5); auto tabGroup=new QButtonGroup(left);
    auto editor=new QStackedWidget; editor->setObjectName("deviceHubEditor");
    editor->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    editor->setMinimumHeight(124);
    // The style already reserves the drop-down arrow separately.
    editor->setStyleSheet("QComboBox { padding-left:7px; padding-right:6px; }");
    formLayout->addLayout(tabs);formLayout->addWidget(editor,1);
    const auto tabNames=QStringList{"视频采集","键鼠控制","高级设置"};
    auto addTab=[&](const QString &id){
        auto index=editor->count();
        auto tab=segment(tabNames.at(index),page,[=]{editor->setCurrentIndex(index);});
        tab->setObjectName("hubTab-"+id);
        tab->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);tab->setFixedHeight(31);
        tabGroup->addButton(tab,index);tab->setChecked(!index);tabs->addWidget(tab,1);
        auto content=new QWidget;auto fields=box(content,0,6);
        auto scroll=aurora::scroll(content);scroll->setObjectName("hubScroll-"+id);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        if(id!="video"){
            // Reserve the scrollbar's gutter when collapsed: expanding a group
            // must not move the switches or narrow the fields above it.
            auto bar=scroll->verticalScrollBar();
            auto reserve=[fields,bar]{
                fields->setContentsMargins(0,0,bar->maximum()>0?0:bar->sizeHint().width(),0);
            };
            connect(bar,&QScrollBar::rangeChanged,scroll,reserve);
            connect(editor,&QStackedWidget::currentChanged,scroll,reserve);
        }
        editor->addWidget(scroll);return fields;
    };
    device_ui::EditorLinks editors;
    auto line=[](QVBoxLayout *layout,QString name,QWidget *control) {
        auto fieldRow=new QWidget;auto item=row(6);fieldRow->setLayout(item);
        fieldRow->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        auto caption=label(name);
        caption->setFixedWidth(76);caption->setBuddy(control);
        control->setAccessibleName(name);
        control->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        item->addWidget(caption);item->addWidget(control,1);
        layout->addWidget(fieldRow);
    };
    auto wideChoice=[&](QVBoxLayout *layout,const QString &name,QComboBox *source) {
        auto control=editors.choice(source);
        auto caption=label(name);
        caption->setBuddy(control);
        control->setAccessibleName(name);
        layout->addWidget(caption);
        layout->addWidget(control);
    };
    auto scalar=[&](const QString &key){return editors.scalar(settings_.value(key));};
    auto forward=[&](const QString &name,const QString &id,const QString &glyph=QString()){
        auto source=devices->findChild<QPushButton *>(id);
        auto action=button(name,page,[source]{if(source && source->isEnabled()) source->click();},glyph);
        action->setObjectName("deviceMirror-"+id);action->setFixedHeight(32);
        action->setEnabled(source && source->isEnabled());
        return action;
    };
    auto capture=addTab("video");
    auto modes=new device_ui::EditingModes;modes->setObjectName("hubCaptureOptions");
    modes->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    capture->addWidget(modes);
    auto newMode=[&] {
        auto content=new QWidget;auto controls=box(content,0,6);
        modes->addWidget(content);return controls;
    };
    auto camera=newMode();
    line(camera,"采集设备",editors.choice(deviceChoice_));
    line(camera,"分辨率",editors.choice(resolution_));
    line(camera,"图像格式",editors.choice(format_));
    line(camera,"采集帧率",editors.choice(fps_));
    line(camera,"OCR 线程",editors.choice(ocrThreadsCard_));
    auto scan=forward("检测设备与参数","refreshDevices","Sync");
    camera->addWidget(scan);
    auto scanInfo=label("","caption",true);scanInfo->setObjectName("hubScanStatus");
    scanInfo->setProperty("caption",true);camera->addWidget(scanInfo);
    camera->addStretch();
    auto local=newMode();
    wideChoice(local,"截图方式",originalCapture_);
    line(local,"识别分辨率",editors.choice(originalResolution_));
    line(local,"OCR 线程",editors.choice(ocrThreadsOriginal_));
    local->addWidget(label("原版单机的输入方式在「键鼠控制」里设置。","caption",true));
    local->addStretch();
    auto remote=newMode();
    line(remote,"显示器",editors.choice(dxgiMonitor_));
    line(remote,"采集帧率",editors.choice(dxgiCaptureFps_));
    line(remote,"OCR 线程",editors.choice(ocrThreadsDxgiRemote_));
    auto displays=forward("刷新显示器","refreshDxgiDisplays","Sync");
    wideChoice(remote,"指定窗口",localCaptureTarget_);
    auto refreshCapture=forward("刷新采集窗口","refreshLocalCapture","Sync");
    auto refreshRow=row(6);
    for(auto action:{displays,refreshCapture}){
        action->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        refreshRow->addWidget(action,1);
    }
    remote->addLayout(refreshRow);
    auto hz=label("","caption",true);remote->addWidget(hz);
    remote->addWidget(label("远程模式请确认目标显示器与窗口匹配。","caption",true));
    remote->addStretch();
    auto browser=newMode();
    line(browser,"浏览器",editors.choice(cloudBrowser_));
    line(browser,"OCR 线程",editors.choice(ocrThreadsBrowser_));
    auto cloud=forward("打开云游戏浏览器","openBrowserCloud","View");browser->addWidget(cloud);
    browser->addWidget(label("先登录并进入游戏，启动时复用专用窗口。","caption",true));
    browser->addStretch();
    capture->addStretch();

    auto input=addTab("input");
    auto protocol=editors.choice(protocol_);
    auto inputRow=new QWidget;auto inputRowLayout=box(inputRow,0,0);
    line(inputRowLayout,"输入方式",protocol);input->addWidget(inputRow);
    auto boxMode=new device_ui::EditingModes;boxMode->setObjectName("hubInputOptions");
    boxMode->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);input->addWidget(boxMode);
    auto netPage=new QWidget;auto network=box(netPage,0,6);boxMode->addWidget(netPage);
    line(network,"IP 地址",scalar("kmbox.host"));
    line(network,"端口",scalar("kmbox.port"));
    line(network,"UUID",scalar("kmbox.uuid"));
    network->addWidget(label("网络盒子 · UUID 为 8 位十六进制。","caption",true));
    auto calibration=new QToolButton;calibration->setObjectName("hubMouseCalibration");
    calibration->setText("鼠标定位与移动倍率");calibration->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    calibration->setProperty("teamSegment",true);calibration->setCheckable(true);
    calibration->setArrowType(Qt::RightArrow);calibration->setFixedHeight(32);
    calibration->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);network->addWidget(calibration);
    auto calibrationBody=new QWidget;auto calibrationFields=box(calibrationBody,0,6);
    network->addWidget(calibrationBody);calibrationBody->hide();
    connect(calibration,&QToolButton::toggled,calibrationBody,[=](bool open){
        calibration->setArrowType(open?Qt::DownArrow:Qt::RightArrow);
        calibrationBody->setVisible(open);
    });
    for(const auto &key:QStringList{"desktop_width","desktop_height","home_counts","move_chunk","home_wait","counts_per_pixel_x","counts_per_pixel_y"}) {
        const auto id="kmbox."+key;
        const auto source=settings_.value(id);
        auto control=scalar(id);auto title=source->accessibleName();
        if(title.isEmpty())title=key=="counts_per_pixel_x"?"横向移动倍率":"纵向移动倍率";
        auto heading=label(title,"caption",true);heading->setBuddy(control);calibrationFields->addWidget(heading);
        calibrationFields->addWidget(control);
    }
    network->addStretch();
    auto sendPage=new QWidget;auto sendInput=box(sendPage,0,6);boxMode->addWidget(sendPage);
    line(sendInput,"目标窗口",editors.choice(localInputTarget_));
    auto refreshInput=forward("刷新键鼠目标窗口","refreshLocalInput","Sync");sendInput->addWidget(refreshInput);
    sendInput->addWidget(label("SendInput 需要目标窗口在前台；失去焦点时暂停输入。","caption",true));
    sendInput->addStretch();
    auto originalPage=new QWidget;auto originalInput=box(originalPage,0,6);boxMode->addWidget(originalPage);
    line(originalInput,"单机输入",editors.choice(originalInput_));
    originalInput->addWidget(label("PostMessage 发给游戏窗口。Pynput 需游戏保持前台。","caption",true));
    originalInput->addStretch();
    auto cloudInputPage=new QWidget;auto cloudInput=box(cloudInputPage,0,6);boxMode->addWidget(cloudInputPage);
    cloudInput->addWidget(label("网页云游戏由当前浏览器管理键鼠，不使用外部盒子。","caption",true));
    cloudInput->addStretch();input->addStretch();

    auto advanced=addTab("advanced");
    auto originalHint=label("原版单机的识别分辨率和截图方式请在「视频采集」里修改。","caption",true);
    advanced->addWidget(originalHint);
    auto captureExtras=new QWidget;auto extra=box(captureExtras,0,6);advanced->addWidget(captureExtras);
    auto backendRow=new QWidget;auto backendFields=box(backendRow,0,0);
    auto backend=editors.choice(backendChoice_);line(backendFields,"采集后端",backend);extra->addWidget(backendRow);
    line(extra,"识别分辨率",editors.choice(inferenceResolution_));
    line(extra,"过期时间 / s",scalar("capture.stale_after"));
    auto manualGroup=new QWidget;auto manual=box(manualGroup,0,6);extra->addWidget(manualGroup);
    auto manualFlag=editors.toggle(manualCapture_,"手动输入采集参数");manual->addWidget(manualFlag);
    auto cropFlag=editors.toggle(cropCapture_,"裁剪采集画面");extra->addWidget(cropFlag);
    for(auto toggle:{manualFlag,cropFlag})toggle->setFixedHeight(toggle->sizeHint().height());
    auto manualBody=new QWidget;auto manualFields=box(manualBody,0,6);extra->addWidget(manualBody);
    for(const auto &entry:QList<QPair<QString,QString>>{{"设备名称","device_name"},{"设备编号","device_index"},
        {"采集宽度","width"},{"采集高度","height"},{"请求帧率","fps"}})
        line(manualFields,entry.first,scalar("capture."+entry.second));
    auto cropBody=new QWidget;auto cropFields=box(cropBody,0,6);extra->addWidget(cropBody);
    auto cropNames=QStringList{"左侧起点","顶部起点","裁剪宽度","裁剪高度"};
    for(int i=0;i<4;++i)line(cropFields,cropNames.at(i),editors.scalar(cropSpins_.at(i)));
    extra->addStretch();advanced->addStretch();

    auto refreshMode=[=,this] {
        const auto source=captureSource_->currentData().toString();
        const bool isCard=source=="card",isLocal=source=="DXGI_LOCAL",isBrowser=source=="browser";
        modes->setCurrentIndex(captureSource_->currentIndex());
        inputRow->setVisible(!isLocal&&!isBrowser);
        boxMode->setCurrentIndex(isLocal?2:isBrowser?3:protocol_->currentData()=="sendinput"?1:0);
        originalHint->setVisible(isLocal);captureExtras->setVisible(!isLocal);
        backendRow->setVisible(isCard);manualGroup->setVisible(isCard);
        // Both switches stay above the optional fields. Hiding unused fields
        // must not reset the draft or move the other switch or launch action.
        manualBody->setVisible(isCard&&manualCapture_->isChecked());
        cropBody->setVisible(cropCapture_->isChecked());
        editors.sync();
    };
    auto resetScroll=[editor]{
        for(int i=0;i<editor->count();++i)
            if(auto area=qobject_cast<QScrollArea*>(editor->widget(i)))area->verticalScrollBar()->setValue(0);
    };
    connect(captureSource_,&QComboBox::currentIndexChanged,page,[=]{refreshMode();resetScroll();});
    connect(protocol_,&QComboBox::currentIndexChanged,page,[=]{refreshMode();resetScroll();});
    connect(manualCapture_,&QCheckBox::toggled,page,refreshMode);
    connect(cropCapture_,&QCheckBox::toggled,page,refreshMode);
    refreshMode();
    auto full=button("完整设备参数与校准",page,[this]{navigate("dualpc");},"Setting");
    full->setObjectName("hubFullSettings");full->setFixedHeight(32);
    auto links=row();
    auto preview=button("仅连接预览",page,[this]{startConnection_->click();},"Connect");
    preview->setObjectName("hubPreviewConnection");
    auto stop=button("断开设备",page,[this]{stopDevices();});stop->setProperty("danger",true);
    stop->setObjectName("hubDisconnect");
    for(auto action:{preview,stop}){
        action->setFixedHeight(32);action->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        links->addWidget(action,1);
    }
    l->addLayout(links);body->addWidget(left,1);
    auto center=panel();auto mid=box(center);
    auto session=row(7);auto heading=new device_ui::PreviewHeading;
    session->addWidget(heading,1);
    auto phase=label(deviceThreadState().description());phase->setObjectName("hubThreadStatus");
    phase->setFixedSize(114,34);phase->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    session->addWidget(phase);
    auto start=deviceThreadButton(center);start->setObjectName("hubThreadStart");
    start->setProperty("primary",true);classic::setFluentIcon(start,"Play",true);
    session->addWidget(start);mid->addLayout(session);
    devicePreview_=new Preview;devicePreview_->setObjectName("deviceLivePreview");devicePreview_->setMinimumSize(250,135);
    mid->addWidget(devicePreview_,1);
    auto monitor=new TextSwitch("显示识别监控");monitor->setFixedWidth(151);
    if(auto c=devices->findChild<QCheckBox *>("previewRecognitionToggle")) {
        monitor->setChecked(c->isChecked());connect(monitor,&QCheckBox::toggled,c,&QCheckBox::setChecked);
        connect(c,&QCheckBox::toggled,monitor,&QCheckBox::setChecked);
    }
    auto sample=label("单击画面取色","caption",true);sample->setAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    connect(devicePreview_,&Preview::sampleRequested,this,[=,this](QPointF pt){
        samplePreview(pt,true); if(previewSampleLabel_)sample->setText(previewSampleLabel_->text());
    });
    auto captureTools = row();
    captureTools->addWidget(manualScreenshotButton("devicePreviewScreenshot", center));
    captureTools->addWidget(monitor);
    captureTools->addStretch();
    mid->addLayout(captureTools);
    mid->addWidget(sample);
    body->addWidget(center,2);

    // These pages only change what is shown. Keep the connection buttons, preview
    // and the single thread owner outside either stack, even while editing.
    auto right=panel();right->setMinimumWidth(285);auto r=box(right,14,8);
    r->addWidget(label("状态与调试","detailTitle"));
    auto sections=row(5);r->addLayout(sections);
    auto tools=new QStackedWidget;tools->setObjectName("hubTools");
    tools->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);tools->setMinimumHeight(120);
    auto toolGroup=new QButtonGroup(right);
    auto addTool=[&](const QString &id,const QString &text) {
        auto content=new QWidget;auto layout=box(content,0,10);
        auto scroll=aurora::scroll(content);scroll->setObjectName("hubToolsScroll-"+id);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        const int index=tools->addWidget(scroll);
        auto tab=segment(text,page,[tools,index]{tools->setCurrentIndex(index);});
        tab->setObjectName("hubPanel-"+id);tab->setFixedHeight(31);
        tab->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        toolGroup->addButton(tab,index);tab->setChecked(index==0);sections->addWidget(tab,1);
        return layout;
    };
    r->addWidget(tools,1);
    auto status=addTool("status","连接状态");
    auto timing=addTool("timing","输入时序");
    auto restore=addTool("recovery","异常恢复");
    auto addMetric=[status](const QString &title,const QString &icon){
        auto metric=row(10);
        auto glyph=new QLabel;glyph->setFixedSize(18,18);glyph->setProperty("fluentIconLabel",icon);
        metric->addWidget(glyph);metric->addWidget(label(title));
        auto number=label("—","cardTitle",true);number->setAccessibleName(title);
        number->setAlignment(Qt::AlignRight|Qt::AlignVCenter);number->setMinimumHeight(38);
        metric->addWidget(number,1);status->addLayout(metric);
        auto rule=new QFrame;rule->setObjectName("hairline");rule->setFixedHeight(1);status->addWidget(rule);
        return number;
    };
    auto frames=addMetric("视频采集","Play");
    auto answer=addMetric("键鼠通信","Game");
    auto age=addMetric("采集帧龄","StopWatch");
    auto previewRate=addMetric("预览帧率","View");
    status->addStretch();

    auto ratePanel=new QWidget;auto rates=box(ratePanel,0,7);
    for(const auto &it:QList<QPair<QString,QString>>{{"定位结束等待","kmbox.position_settle"},{"移动间隔","kmbox.move_interval"},{"界面点击按住","kmbox.ui_click_hold"},{"应答超时","kmbox.timeout"}}) {
        auto source=qobject_cast<QDoubleSpinBox *>(settings_.value(it.second));if(!source) continue;
        auto timingRow=row();timingRow->addWidget(label(it.first,"cardTitle"));timingRow->addStretch();auto value=label("","accentText");timingRow->addWidget(value);rates->addLayout(timingRow);
        auto slider=new QSlider(Qt::Horizontal);slider->setObjectName("rate-"+it.second);slider->setAccessibleName(it.first);
        slider->setRange(qRound(source->minimum()*1000),qRound(source->maximum()*1000));slider->setToolTip(source->toolTip());
        auto reflect=[=](double v){QSignalBlocker guard(slider);slider->setRange(qRound(source->minimum()*1000),qRound(source->maximum()*1000));slider->setValue(qRound(v*1000));value->setText(QString::number(v*1000,'f',0)+" ms");};
        reflect(source->value()); connect(source,&QDoubleSpinBox::valueChanged,slider,reflect);
        connect(slider,&QSlider::valueChanged,page,[=](int ms){source->setValue(ms/1000.);reflect(source->value());});
        rates->addWidget(slider);
    }
    timing->addWidget(ratePanel);
    auto repairSource=devices->findChild<QPushButton *>("deviceTimingRepair");
    auto timingFooter=new QWidget;timingFooter->setMinimumHeight(38);
    auto timingNote=label("仅适用于 KMBox Net。时序随设备参数自动保存，下次连接时应用。","caption",true);
    auto repair=button("旧时长无效 · 恢复默认值",page,[=]{
        if (repairSource && !repairSource->isHidden() && repairSource->isEnabled()) repairSource->click();
    });
    repair->setObjectName("hubTimingRepair");
    repair->setToolTip("只修正超出原配置校验范围的等待或按住时长。不会连接设备。");
    repair->setFixedHeight(32);
    auto timingStack=new QStackedLayout(timingFooter);
    timingStack->addWidget(timingNote);timingStack->addWidget(repair);
    auto refreshTiming=[=]{
        timingStack->setCurrentIndex(repairSource&&!repairSource->isHidden()?1:0);
    };
    refreshTiming();timing->addWidget(timingFooter);timing->addStretch();

    auto recovery=new TextSwitch("中断后自动继续");recovery->setObjectName("deviceResumeInterrupted");
    auto retries=new TextSwitch("任务报错后自动重试");retries->setObjectName("deviceRestartFailed");
    auto caps=label("读取任务恢复参数…","caption",true);
    restore->addWidget(recovery);restore->addWidget(retries);restore->addWidget(caps);
    const auto recoveryItems=QList<QPair<TextSwitch*,QString>>{{recovery,"Resume Interrupted Tasks"},{retries,"Restart Failed Tasks"}};
    auto syncRecovery=[=,this]{
        for(auto entry:catalog_["globals"].toArray()){
            const auto group=entry.toObject();if(group["id"]!="Task Recovery")continue;
            for(auto const &[toggle,key]:recoveryItems){
                QSignalBlocker block(toggle);
                const auto field=aurora::value(group,key,QJsonValue::Undefined);
                toggle->setEnabled(field.isBool()&&!busy_&&!pendingFieldWrites_&&engineReady_);
                if(field.isBool())toggle->setChecked(field.toBool());
            }
            const auto limit=aurora::value(group,"Failure Restart Limit").toInt(-1);
            const auto delay=aurora::value(group,"Failure Restart Delay").toInt(-1);
            caps->setText(limit<0||delay<0?"可在中断恢复页查看完整参数。":QString("报错后等待 %1 秒  ·  %2").arg(delay).arg(limit>0?QString("最多重试 %1 次").arg(limit):QString("无次数上限")));
            return;
        }
        recovery->setEnabled(false);retries->setEnabled(false);
    };
    for(const auto &[toggle,key]:recoveryItems)connect(toggle,&QCheckBox::clicked,page,[=,this](bool on){
        if(!engineReady_||busy_||pendingFieldWrites_){syncRecovery();return;}
        ++pendingFieldWrites_;toggle->setEnabled(false);
        send({{"op","global_config"},{"group","Task Recovery"},{"key",key},{"value",on}},
            [=,this](auto c){--pendingFieldWrites_;setCatalog(c);syncRecovery();},
            [=,this](const QString &error){--pendingFieldWrites_;syncRecovery();log("恢复设置未保存："+error);});
    });
    syncRecovery();
    restore->addWidget(button("中断恢复与重试上限",page,[this]{navigate("Task Recovery");},"Sync"));
    restore->addStretch();
    auto saveInfo=label("","caption",true);saveInfo->setMinimumHeight(22);r->addWidget(saveInfo);
    r->addWidget(full);
    auto hotkeys=button("游戏快捷键映射",page,[this]{navigate("Game Hotkey");},"Game");
    hotkeys->setFixedHeight(32);r->addWidget(hotkeys);
    body->addWidget(right,1);
    // Keep a long device or window name readable without widening its column.
    for(auto choice:editor->findChildren<QComboBox *>()){
        if(choice==backend)continue;
        const auto tip=choice->toolTip();
        auto showChoice=[choice,tip](const QString &text){
            choice->setToolTip((text+"\n"+tip).trimmed());
        };
        showChoice(choice->currentText());
        connect(choice,&QComboBox::currentTextChanged,choice,showChoice);
    }
    auto timer=new QTimer(page);timer->setInterval(350);
    auto sync=[=,this]{
        if(!page->isVisible())return;
        for (auto item:{qMakePair(age,frameAge_),qMakePair(frames,captureConnection_),qMakePair(answer,boxConnection_),qMakePair(previewRate,previewRate_)}) {
            if(item.second){item.first->setText(item.second->text()); item.first->setToolTip(item.second->text()+"\n"+item.second->toolTip());}
        }
        if(!pendingFieldWrites_)syncRecovery();
        editors.sync();
        drawer->sync();
        if(modes->currentIndex()!=captureSource_->currentIndex())refreshMode();
        for(auto action:{scan,displays,refreshCapture,refreshInput,cloud}){
            auto original=devices->findChild<QPushButton *>(action->objectName().mid(13));
            if(!original)continue;
            action->setEnabled(original->isEnabled());
            action->setToolTip(original->toolTip());
        }
        backend->setEnabled(backendChoice_->isEnabled()&&!devicesRunning_&&!pendingStart_&&!busy_);
        backend->setToolTip(devicesRunning_?"请先停止连接，再切换采集后端。":backendChoice_->toolTip());
        scanInfo->setText(captureScanStatus_->text());scanInfo->setToolTip(captureScanStatus_->text());
        hz->setText(dxgiRefresh_->text());hz->setToolTip(dxgiRefresh_->text());
        refreshTiming();
        if(repairSource)repair->setEnabled(repairSource->isEnabled());
        preview->setText(devicesRunning_?"应用参数":"仅连接预览");
        saveInfo->setText(deviceSaveStatus_->text());saveInfo->setToolTip(deviceSaveStatus_->toolTip());
        const auto state=deviceThreadState();
        device_ui::reflect(start,state);
        phase->setText(state.description());phase->setToolTip(state.hint());
        preview->setEnabled(startConnection_->isEnabled()&&state.canLaunch());
        preview->setToolTip(preview->isEnabled()?"仅连接或应用设备配置，不运行任务。":state.hint());
        stop->setEnabled(!state.stopping && (state.connected||state.preparing||state.active));
        stop->setToolTip(stop->isEnabled()?"停止当前线程并断开设备":"尚未连接设备");
        ratePanel->setEnabled(protocol_->currentData()=="kmbox_net" && (captureSource_->currentData()=="card" || captureSource_->currentData()=="DXGI_REMOTE") && deviceSettings_->isEnabled());
        ratePanel->setToolTip(ratePanel->isEnabled()?QString{}:QString("采集卡或 DXGI 远程模式选择 KMBox Net 后可调整"));
    };
    connect(pages_,&QStackedWidget::currentChanged,page,[=]{QTimer::singleShot(0,page,sync);});
    connect(timer,&QTimer::timeout,page,sync);timer->start();
    auto noWheel=new NoWheel(page);
    for(auto child:page->findChildren<QWidget *>())
        if(qobject_cast<QComboBox *>(child)||qobject_cast<QAbstractSpinBox *>(child)||qobject_cast<QSlider *>(child))child->installEventFilter(noWheel);
    return aurora::scroll(page);
}

QWidget *Window::dungeonIndexPage() {
    auto page=new QWidget;auto root=box(page,14,8);root->setContentsMargins(16,0,16,4);
    root->addWidget(guideHeader("副本配置  /  全部副本","日常与高难分组。选择一项进入原来的专属配置页。"));
    auto body=row(14);root->addLayout(body,1);
    auto side=panel();auto left=box(side,13,9);left->addWidget(label("副本与脚本选择","detailTitle"));
    auto rail=new aurora::DungeonCategories(side);rail->setObjectName("categoriesBar");rail->setAttribute(Qt::WA_StyledBackground);
    auto railLayout=row(1);railLayout->setContentsMargins(3,3,3,3);rail->setLayout(railLayout);
    auto daily=segment("日常",page,[this]{navigate("daily");});
    auto hard=segment("高难",page,[this]{navigate("endgame");});
    auto all=segment("全部",page,[]{});all->setChecked(true);
    connect(all,&QToolButton::clicked,page,[all]{all->setChecked(true);});
    daily->setCheckable(false);hard->setCheckable(false);
    for(auto item:{daily,hard,all}){
        item->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);railLayout->addWidget(item,1);
    }
    left->addWidget(rail);
    left->addWidget(label("日常与高难各自保持固定顺序；在这里查看两组，不会打乱列表。","caption",true));
    left->addStretch();
    left->addWidget(button("完整任务列表",page,[this]{navigate("tasks");},"BookShelf"));
    side->setMinimumWidth(227);side->setMaximumWidth(390);body->addWidget(side,2);
    auto makeGroup=[&](const QString &name,const QString &hint){
        auto panel=aurora::panel();auto column=box(panel,14,8);
        column->addWidget(label(name,"detailTitle"));column->addWidget(label(hint,"caption",true));
        body->addWidget(panel,3);return column;
    };
    auto dailyGroup=makeGroup("日常","活跃度、体力与声骸后勤");
    auto raidGroup=makeGroup("高难","分队、体力、增益与矩阵协议");
    const QList<QPair<QString,QString>> raids{{"逆境深塔","TowerTask"},{"冥歌海墟","WastesTask"},{"终焉矩阵","MatrixTask"}};
    auto dailyItems=new QWidget; auto dailyRows=box(dailyItems,0,6);
    for(int i=0;i<daily_routes::ids.size();++i){
        const auto id=daily_routes::ids[i];
        auto control=button(daily_routes::names[i],page,[this,id]{showDaily(id);},"BookShelf");
        control->setObjectName("allDungeon-"+id);control->setProperty("dailyHop",true);dailyRows->addWidget(control);
    }
    dailyRows->addStretch();
    auto dailyScroll=aurora::scroll(dailyItems);dailyScroll->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
    dailyGroup->addWidget(dailyScroll,1);
    for(const auto &[name,id]:raids){
        auto control=button(name,page,[this,id]{
            navigate("endgame");
            if(auto modes=findChild<QListWidget*>("endgameModes")){
                for(int row=0;row<modes->count();++row)
                    if(modes->item(row)->data(Qt::UserRole).toString()==id){modes->setCurrentRow(row);break;}
            }
        },"Game");
        control->setObjectName("allDungeon-"+id);control->setProperty("dailyHop",true);raidGroup->addWidget(control);
    }
    raidGroup->addStretch();
    return aurora::scroll(page);
}

QWidget *Window::teamWorkspace() {
    auto page=new QWidget;
    auto root=box(page,14,8);root->setContentsMargins(16,0,16,4);
    root->addWidget(guideHeader("队伍与工坊  /  队伍配置","管理本地队伍、角色代码和工坊导入","teamHub"));
    auto split=new QSplitter(Qt::Horizontal,page);
    split->setObjectName("teamWorkshopSplit");
    split->setHandleWidth(12);
    split->setStyleSheet("QSplitter#teamWorkshopSplit::handle:horizontal { width:12px; background:transparent; }");
    split->setChildrenCollapsible(false);
    auto rosterFrame=panel();rosterFrame->setObjectName("classicCard");rosterFrame->setProperty("classicCard",true);
    auto roster=box(rosterFrame,9,6);
    roster->addWidget(label("队伍","detailTitle"));
    teamEditorHomeLeft_=new QWidget(rosterFrame);roster->addWidget(teamEditorHomeLeft_,1);
    teamEditorHomeRight_=new QWidget(split);
    box(teamEditorHomeLeft_,0,0);
    box(teamEditorHomeRight_,0,0);
    rosterFrame->setMinimumWidth(290);
    teamEditorHomeRight_->setMinimumWidth(420);
    split->addWidget(rosterFrame);
    split->addWidget(teamEditorHomeRight_);
    split->setSizes({296,960});
    split->setStretchFactor(0,0);split->setStretchFactor(1,1);
    root->addWidget(split,1);
    return aurora::scroll(page);
}
} // namespace okww
