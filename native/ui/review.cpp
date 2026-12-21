#include "aurora.hpp"
#include "action_inventory.hpp"
#include "role_archive.hpp"
#include "portrait_fit.hpp"
#include "../host/runtime/endgame_plan.hpp"
#include "../host/runtime/seasonal_intel.hpp"
#include <QSaveFile>
#include <QCheckBox>
#include <QScreen>
#include <QThread>
#include <opencv2/videoio.hpp>
#include <opencv2/imgproc.hpp>

namespace okww {
namespace {
// A generated timecode is intentionally unlike gameplay or a live capture.
// Feeding it through the actual video reader also checks the packaged codec.
void makeClockFixture(const QString &path) {
    const QSize size(640,360);
    cv::VideoWriter stream(path.toStdString(),cv::CAP_FFMPEG,
        cv::VideoWriter::fourcc('M','J','P','G'),10.,cv::Size(size.width(),size.height()));
    if(!stream.isOpened())fail("无法生成离线录像时码");
    for(int frame=0;frame<130;++frame){
        QImage image(size,QImage::Format_RGB888);image.fill(QColor("#131629"));
        QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient back(0,0,640,360);
        back.setColorAt(0,QColor("#352362"));back.setColorAt(.6,QColor("#171933"));back.setColorAt(1,QColor("#122942"));p.fillRect(image.rect(),back);
        auto font=p.font();font.setPixelSize(20);font.setBold(true);p.setFont(font);p.setPen(QColor("#c8b4ff"));
        p.drawText(QRect(24,26,592,36),Qt::AlignCenter,"离线测试录像   /   时间同步校验");
        font.setPixelSize(74);p.setFont(font);p.setPen(Qt::white);
        p.drawText(QRect(24,92,592,106),Qt::AlignCenter,QString("00:%1.%2").arg(frame/10,2,10,QChar('0')).arg(frame%10));
        font.setPixelSize(18);p.setFont(font);p.setPen(QColor("#bcc2da"));
        p.drawText(QRect(24,194,592,34),Qt::AlignCenter,QString("MJPEG   ·   10 FPS   ·   FRAME %1").arg(frame,3,10,QChar('0')));
        p.setPen(Qt::NoPen);p.setBrush(QColor("#40415d"));p.drawRoundedRect(50,265,540,7,3,3);
        p.setBrush(QColor("#a88afc"));p.drawRoundedRect(50,265,540*frame/129,7,3,3);
        p.setPen(QColor("#c6cadc"));p.drawText(QRect(24,296,592,36),Qt::AlignCenter,"合成时码，非游戏实录");p.end();
        cv::Mat rgb(image.height(),image.width(),CV_8UC3,image.bits(),image.bytesPerLine()),bgr;
        cv::cvtColor(rgb,bgr,cv::COLOR_RGB2BGR);stream.write(bgr);
    }
}
} // namespace
// Review captures use the production window, catalog, native task bindings and
// navigation. The entry point enforces an ephemeral profile and no input path.
void Window::captureReview(const QString &report) {
    if(!qApp->property("offlineReview").toBool())return;
    auto timer=new QTimer(this);timer->setInterval(120);
    auto start=std::make_shared<QElapsedTimer>();start->start();
    connect(timer,&QTimer::timeout,this,[this,report,timer,start]{
        if(!engineReady_ && start->elapsed()<40000)return;
        timer->stop();
        try {
            if(!engineReady_)fail("验收失败：本地引擎未就绪 "+engineLoadError_);
            auto folder=QFileInfo(report).absolutePath();QDir().mkpath(folder);
            QJsonObject findings{{"platform",QGuiApplication::platformName()},{"source","OKWWNativeDev / actual Window::grab"},
                {"profile","temporary fixture: example teams, queue and recorded event sequence; no gameplay, capture device or HID"},
                {"engineReady",engineReady_},{"catalogSize",catalog_["tasks"].toArray().size()},
                {"devicesRunning",devicesRunning_},{"size",QString("%1x%2").arg(width()).arg(height())}};
            QJsonArray views;QJsonObject actions;
            auto flush=[this] {
                QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                QCoreApplication::sendPostedEvents(nullptr,QEvent::LayoutRequest);
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                if(centralWidget()&&centralWidget()->layout())centralWidget()->layout()->activate();
            };
            if(qEnvironmentVariableIntValue("OKWW_UI_REVIEW_AUTO_VIDEO")==1){
                navigate("axis");flush();
                QElapsedTimer wait;
                auto display=findChild<QWidget*>("axisReplay");
                auto pin=findChild<QPushButton*>("axisSaveVideo");
                auto automatic=findChild<QCheckBox*>("axisAutoVideo");
                auto seek=findChild<QSlider*>("axisSeek");
                if(!display||!pin||!pin->isEnabled()||!automatic||!automatic->isChecked()||!seek)
                    fail("自动录像入口未就绪");
                seek->setValue(1600);
                wait.restart();
                while(!display->property("hasDecodedFrame").toBool()&&wait.elapsed()<5000)
                    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,30);
                if(!display->property("hasDecodedFrame").toBool())fail("无法自动关联录像");
                pin->click();
                if(pin->isEnabled()||pin->text()!="录像已保存")fail("录像未保存到历史");
                automatic->click();
                if(automatic->isChecked())fail("自动录像开关未更新");
                findings["autoVideo"]="decoded automatic clip, saved from UI, disabled recording";
                if(qEnvironmentVariableIntValue("OKWW_UI_REVIEW_TASK_TRACE")==1){
                    auto pane=findChild<QWidget*>("axisTaskDiagnostics");
                    auto tabs=findChild<QTabWidget*>("axisInspector");
                    auto states=findChild<QListWidget*>("axisTaskTraceRows");
                    auto runCheck=findChild<QPushButton*>("axisOfflineCurrent");
                    auto report=findChild<QPlainTextEdit*>("axisTaskTraceDetails");
                    if(!pane||!tabs||!states||!runCheck||!report)fail("任务诊断控件缺失");
                    tabs->setCurrentWidget(pane);flush();
                    if(states->count()!=5)fail("任务状态数量不匹配");
                    runCheck->click();wait.restart();
                    while(!report->property("axisProbeOk").isValid()&&wait.elapsed()<20000)
                        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,30);
                    if(!report->property("axisProbeOk").toBool())fail("跑轴录像离线识别未通过："+report->toPlainText());
                    findings["taskTrace"]="task states shown; selected video frame replayed without input";
                }
                flush();
                if(!grab().save(folder+"/12-auto-video.png"))fail("跑轴录像验收截图保存失败");
                findings["exitDeviceState"]=backend_.snapshot()["running"].toBool();
                writeJson(report,findings);
                QCoreApplication::exit(0);
                return;
            }
            auto take=[&](int n,QString route,QString title) {
                if(!route.isEmpty())navigate(route);
                flush();
                const auto name=QString("%1.png").arg(n,2,10,QChar('0'));
                actions[name]=review::inventory(this,pages_->currentWidget(),dockPanel_);
                if(dockPanel_->isVisible()){
                    const auto *rail=findChild<QWidget*>("navigationPanel");
                    const int left=dockPanel_->mapTo(this,QPoint{}).x();
                    if(!rail||left<rail->mapTo(this,QPoint{}).x()+rail->width()||
                       left!=pages_->mapTo(this,QPoint{}).x()||dockPanel_->width()!=pages_->width())
                        fail("任务队列挤占左侧导航");
                    if(workspaceId_=="endgame"||workspaceId_=="daily")findings["dungeonDockOutsideSidebar"]=true;
                }
                const auto image=grab();
                if(image.isNull()||!image.save(folder+"/"+name)) fail("截图保存失败："+name);
                QJsonObject view{{"file",name},{"route",workspaceId_},{"title",title},{"width",image.width()},{"height",image.height()},
                                 {"dock",dockPanel_->isVisible()}};
                QJsonArray overflow;
                auto areas=pages_->currentWidget()->findChildren<QScrollArea*>();
                if(auto rootArea=qobject_cast<QScrollArea*>(pages_->currentWidget()))areas.prepend(rootArea);
                for(auto w:areas) {
                    if(!w->isVisible())continue;
                    if(w->horizontalScrollBar()->maximum()>0 || w->verticalScrollBar()->maximum()>0)
                        overflow.append(QJsonObject{{"name",w->objectName()},{"x",w->horizontalScrollBar()->maximum()},{"y",w->verticalScrollBar()->maximum()}});
                }
                QJsonArray panels;
                for(auto widget:pages_->currentWidget()->findChildren<QWidget*>()){
                    const auto id=widget->objectName();
                    if(!widget->isVisible()||!(id=="classicCard"||id=="workspaceBanner"||id=="endgameTeamSlots"||id=="endgameCharacter11"||id=="queueItems"||id=="dailyCardGrid"||id=="sideTeams"||id=="endgameModes"||id=="sectionRail"||id=="queuePlans"))continue;
                    const auto where=widget->mapTo(this,QPoint{});
                    panels.append(QJsonObject{{"id",id},{"x",where.x()},{"y",where.y()},{"w",widget->width()},{"h",widget->height()},{"min",widget->minimumSizeHint().height()}});
                }
                view["panels"]=panels;view["scroll"]=overflow;view["sampleRows"]=taskQueue_.items().size();views.append(view);
                log(QString("[UI]  离线验收  ·  %1   %2   |   %3 × %4  ·  窗口图已保存")
                        .arg(n,2,10,QChar('0')).arg(title).arg(image.width()).arg(image.height()));
            };
            auto takeDialog=[&](const QString &entry,const QString &imageName,const std::function<void(QDialog*)> &prepare={}) {
                auto button=findChild<QPushButton*>(entry);
                if(!button || !button->isVisible() || !button->isEnabled())return false;
                bool saved=false;
                QTimer captureTimer; captureTimer.setSingleShot(true);
                connect(&captureTimer,&QTimer::timeout,this,[&]{
                    auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!dialog)return;
                    if(prepare)prepare(dialog);
                    if(dialog->layout())dialog->layout()->activate();
                    saved=dialog->grab().save(folder+"/"+imageName);
                    dialog->reject();
                });
                captureTimer.start(120);button->click();captureTimer.stop();flush();
                return saved;
            };
            auto status=centralWidget()->findChild<QToolButton*>("dockToggle");
            if(status) {
                auto *outer=centralWidget()->layout();
                auto *statusArea=outer->itemAt(outer->count()-1)->layout();
                if(auto line=qobject_cast<QHBoxLayout*>(statusArea))line->insertWidget(0,aurora::label("   离线验收  ·  示例编队、队列及事件  ·  未连接游戏","accentText"));
            }
            for(const auto &id:QStringList{"DailyTask2","TowerTask","WastesTask","ForgeryTask2"}) {
                if(!enqueueTask(id))fail("示例队列无法加载："+id);
            }
            const auto last=taskQueue_.items().last().id;
            taskQueue_.configure(last,2,runtime::TaskQueue::Prerequisite::PreviousSucceeded);
            refreshQueue_();
            // Save an example via the same serialization as a local plan, only
            // in this review's ephemeral profile; no remote templates implied.
            QJsonArray plans;
            const auto all=taskQueue_.toJson();
            for(auto pair:{qMakePair(0,4),qMakePair(1,2),qMakePair(3,1)}){
                auto plan=all;QJsonArray tasks;auto items=all["items"].toArray();
                for(int i=pair.first;i<pair.first+pair.second;++i) {
                    auto item=items[i].toObject();if(tasks.isEmpty())item["prerequisite"]=0;tasks.append(item);
                }
                plan["items"]=tasks;
                const auto name=pair.first==0?"示例 · 日常与副本":pair.first==1?"示例 · 高难挑战":"示例 · 领域刷取";
                plans.append(QJsonObject{{"name",name},{"queue",plan}});
            }
            uiPreferences_["queue_plans"]=plans;
            if(refreshSavedPlans_)refreshSavedPlans_();
            if(auto list=findChild<QListWidget*>("queueItems"))list->setCurrentRow(1);
            log("离线验收 · 已加载本地任务目录和示例队列，未执行任务。");
            {
                // Real controls, catalog replies and disk writes in this
                // ephemeral review profile. Never dispatch the staged queue.
                const auto originalQueue=taskQueue_.toJson();
                const auto effective=[this](const QString &id){
                    return runtime::raid::values(taskById(id)).value("Battle Start Mode").toString();
                };
                const auto clickBattle=[&](const QString &name){
                    auto b=pages_->currentWidget()->findChild<QAbstractButton*>(name);
                    if(!b||!b->isEnabled()||!b->isVisible())fail("未找到可用战斗设置："+name);
                    b->click();
                    QElapsedTimer timeout;timeout.start();
                    while(pendingFieldWrites_>0&&timeout.elapsed()<6500)
                        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,25);
                    flush();
                    if(pendingFieldWrites_>0)fail("战斗设置未写入："+name);
                };
                navigate("triggers");flush();if(refreshTriggerBattle_)refreshTriggerBattle_();
                if(findChild<QComboBox*>("quickBattleTarget"))fail("实时触发不应出现副本选择");
                clickBattle("quickRecognition");
                if(taskById("AutoCombatTask").value("enabled").toBool())fail("全局关闭未同步实时触发");
                for(const auto &id:QStringList{"TowerTask","WastesTask","MatrixTask"})
                    if(effective(id)!="off")fail("副本未继承全局关闭："+id);
                navigate("endgame");flush();
                auto picker=findChild<QListWidget*>("endgameModes");
                if(!picker)fail("未找到高难副本入口");
                picker->setCurrentRow(0);flush();
                auto add=findChild<QPushButton*>("endgameEnqueue");
                if(!add||add->isEnabled())fail("全局关闭后仍可入队");
                clickBattle("endgameForcedMode");
                if(!add->isEnabled()||effective("TowerTask")!="forced_f"||effective("MatrixTask")!="off")
                    fail("副本独立战斗设置未生效");
                navigate("triggers");flush();if(refreshTriggerBattle_)refreshTriggerBattle_();
                clickBattle("quickRecognition");
                if(!taskById("AutoCombatTask").value("enabled").toBool()||effective("TowerTask")!="forced_f"||
                   effective("WastesTask")!="recognition")fail("实时触发全局模式覆盖了副本独立设置");
                navigate("endgame");flush();picker->setCurrentRow(0);flush();
                clickBattle("endgameInheritMode");
                if(effective("TowerTask")!="recognition"||taskQueue_.toJson()!=originalQueue)
                    fail("恢复继承或队列快照隔离失败");
                findings["globalBattleOverrides"]=true;
                findings["battleQueueFrozen"]=true;
            }
            take(1,"triggers","原版实时触发与全局战斗");
            auto sidebar=findChild<QWidget*>("navigationPanel");
            QStringList visibleNav;
            for(auto list:{navigation_,bottomNavigation_})for(int i=0;i<list->count();++i)
                if(!list->item(i)->isHidden())visibleNav<<list->item(i)->text();
            if(!sidebar||!sidebar->isVisible()||sidebar->width()!=200||visibleNav!=QStringList{"双机设置","实时触发","任务队列","副本配置","队伍与工坊","游戏快捷键","角色设置","中断恢复","设置","关于"})
                fail("左侧纵向主导航项目或宽度不符");
            for(auto b:findChildren<QToolButton*>())
                if(b->isVisible()&&b->property("topPage").isValid())fail("顶部还有重复主导航");
            findings["classicLeftNavigation"]=true;
            findings["visibleNavigation"]=QJsonArray::fromStringList(visibleNav);
            auto *title=findChild<QWidget*>("titleBar");auto *close=findChild<QToolButton*>("closeButton");
            if(!title||!close||title->height()!=42||close->height()!=42||
               close->mapTo(title,QPoint{}).x()+close->width()!=title->width())
                fail("右上角系统按钮未贴边");
            findings["flushCaptionButtons"]=true;
            if(findChild<QToolButton*>("navigationToggle"))fail("右上角仍显示已移除的展开按钮");
            auto *live=pages_->currentWidget();
            auto *battleCard=live->findChild<QFrame*>("task-AutoCombatTask");
            if(pageIndices_.contains("home")||!pageIndices_.contains("Task Recovery")||!battleCard||
                !battleCard->findChild<QPushButton*>("quickRecognition")||
                !battleCard->findChild<QPushButton*>("quickForcedF")||dockPanel_->isVisible())
                fail("原版实时触发页面、自动战斗模式或左侧入口未恢复");
            for (auto *task : live->findChildren<QFrame *>()) {
                if (!task->isVisible() || !task->objectName().startsWith("task-")) continue;
                auto *label = task->findChild<QLabel *>("cardTitle");
                if (label && (label->text().startsWith("⚔") || label->text().startsWith("✈") || label->text().startsWith("⏭")))
                    fail("任务标题出现重复图标");
            }
            findings["originalLiveTriggers"]=true;
            take(2,"dualpc","双机设置 · 单列");
            auto device=pages_->currentWidget();
            auto connections=device->findChild<QPushButton*>("deviceThreadStart");
            auto capture=device->findChild<QWidget*>("deviceCaptureCard");
            auto input=device->findChild<QWidget*>("deviceInputCard");
            if(!connections||!connections->parentWidget()->findChild<QLabel*>("deviceThreadStatus")||
               !capture||!input||capture->x()!=input->x()||input->y()<=capture->y())
                fail("启动按钮或单列采集、输入设置位置不对");
            findings["deviceSingleColumn"]=true;
            for(int i=0;i<navigation_->count();++i)if(auto *nav=navigation_->item(i);nav->data(Qt::UserRole).toString()=="dualpc"){
                QMetaObject::invokeMethod(navigation_,"itemDoubleClicked",Qt::DirectConnection,Q_ARG(QListWidgetItem*,nav));
                flush();
                auto *floating=findChild<QDialog*>("dualpcStandalone");
                if(!floating||!floating->isVisible()||!floating->windowFlags().testFlag(Qt::WindowStaysOnTopHint)||
                   !floating->findChild<QPushButton*>("deviceThreadStart")||floating->findChild<QWidget*>("deviceLivePreview"))
                    fail("双机不是独立置顶配置窗口或带入了预览");
                if(!floating->grab().save(folder+"/02-dualpc-standalone.png"))fail("双机独立窗口截图失败");
                floating->close();flush();findings["deviceStandalone"]=true;break;
            }
            QWidget *host=input;
            while(host&&!qobject_cast<QScrollArea*>(host))host=host->parentWidget();
            if(auto sc=qobject_cast<QScrollArea*>(host)){
                sc->ensureWidgetVisible(input,0,18);flush();
                if(!grab().save(folder+"/02-device-input.png"))fail("输入设置截图保存失败");
            }
            navigate("queue");flush();
            {
                QScopedValueRollback<runtime::TaskQueue> queue(taskQueue_,runtime::TaskQueue{});
                QScopedValueRollback<QJsonObject> prefs(uiPreferences_);
                uiPreferences_.remove("queue_plans");uiPreferences_.remove("queue_active_plan");
                if(refreshSavedPlans_)refreshSavedPlans_();
                refreshQueue_();flush();
                auto *plans=findChild<QListWidget*>("queuePlans");auto *items=findChild<QListWidget*>("queueItems");
                if(!plans||!items||plans->count()!=0||items->count()!=0||
                   plans->frameWidth()<1||items->frameWidth()<1)
                    fail("空队列没有可辨识的方案和执行列表");
                auto *emptyDetail=findChild<QWidget*>("queueTaskSettingsPane");
                if(!emptyDetail||!emptyDetail->isVisible()||!emptyDetail->findChild<QLabel*>("queueSelectedTitle")||
                   findChild<QPushButton*>("queueSettingsToggle"))
                    fail("空队列仍须常驻三栏，不应隐藏任务设置");
                if(!grab().save(folder+"/03-queue-empty.png"))fail("空队列截图失败");
                findings["queueEmptyFrames"]=true;
            }
            if(refreshSavedPlans_)refreshSavedPlans_();
            refreshQueue_();flush();
            // Exercise the editor with an extra task, then return to the same
            // four samples seen in the Dock throughout the remaining routes.
            if(!enqueueTask("TacetTask2"))fail("示例队列无法加载额外的无音区任务");
            const auto example=taskQueue_.items().last().id;
            if(auto list=findChild<QListWidget*>("queueItems"))list->setCurrentRow(1);
            take(3,"queue","任务队列");
            auto *stableQuick=findChild<QPushButton*>("queueQuick-MatrixStable");
            auto *expandQuick=findChild<QPushButton*>("queueQuick-MatrixTask");
            if(!stableQuick||!expandQuick||stableQuick->mapTo(this,QPoint()).x()>=expandQuick->mapTo(this,QPoint()).x())
                fail("任务队列中间未按稳态、奇点排序");
            findings["queueStableFirst"]=true;
            const auto *planColumn=findChild<QWidget*>("queuePlansColumn");
            const auto *orderColumn=findChild<QWidget*>("queueOrderColumn");
            const auto *configColumn=findChild<QWidget*>("queueTaskSettingsPane");
            if(!planColumn||!orderColumn||!configColumn||!configColumn->isVisible()||
               planColumn->width()<232||qAbs(planColumn->width()-configColumn->width())>1||
               configColumn->mapTo(this,QPoint()).x()+configColumn->width()>width()||
               findChild<QPushButton*>("queueSettingsToggle")||
               orderColumn->width()<=qMax(planColumn->width(),configColumn->width())||
               planColumn->geometry().right()>=orderColumn->geometry().left()||
               orderColumn->geometry().right()>=configColumn->geometry().left())
                fail("任务队列未保留两侧适度加宽且中间最宽的三栏布局");
            findings["queueColumnWidths"]=QJsonArray{planColumn->width(),orderColumn->width(),configColumn->width()};
            const auto leftGap = planColumn->mapTo(pages_,QPoint{}).x();
            const auto rightGap = pages_->width()-configColumn->mapTo(pages_,QPoint{}).x()-configColumn->width();
            if (qAbs(leftGap-rightGap)>1) fail("任务队列页边距不对称");
            findings["queueMargins"]=QJsonArray{leftGap,rightGap};
            if(auto shortcut = findChild<QPushButton *>("queueQuick-DailyTask2")) {
                findings["queueQuickHeight"]=shortcut->height();
                if (shortcut->height()<30) fail("队列快捷按钮过矮");
            }
            if(width()>=1500){
                auto begin=findChild<QPushButton*>("queueSavePlan");
                auto name=findChild<QLineEdit*>("queuePlanName");
                auto cancel=findChild<QPushButton*>("queuePlanCancel");
                if(!begin||!name||!cancel)fail("验收未找到队列方案编辑器");
                begin->click();name->setText("示例 · 日常与无音区");flush();
                const QString editorFile="03-plan-editor.png";
                if(!name->isVisible()||!grab().save(folder+"/"+editorFile))fail("验收未能保存队列编辑界面");
                auto confirm=findChild<QPushButton*>("queuePlanConfirm");
                if(!confirm||findChild<QPushButton*>("queueDraft"))fail("任务队列仍有临时队列或没有保存确认");
                const int oldTotal=uiPreferences_["queue_plans"].toArray().size();
                confirm->click();flush();
                const auto saved=uiPreferences_["queue_plans"].toArray();
                if(saved.size()!=oldTotal+1||uiPreferences_["queue_active_plan"]!=QString("示例 · 日常与无音区"))
                    fail("新名称未另存为独立方案");
                begin->click();flush();
                if(name->text()!=QString("示例 · 日常与无音区"))fail("保存未默认填入当前方案名");
                confirm->click();flush();
                if(uiPreferences_["queue_plans"].toArray().size()!=oldTotal+1)fail("同名保存错误地创建了副本");
                findings["namedQueueSave"]=true;
                findings["editorDemo"]=editorFile;
            }
            if(auto leftPlans=findChild<QListWidget*>("queuePlans");leftPlans&&leftPlans->count()){
                auto rect=leftPlans->visualItemRect(leftPlans->item(0));
                QMetaObject::invokeMethod(leftPlans,"customContextMenuRequested",Qt::DirectConnection,Q_ARG(QPoint,rect.center()));
                if(auto menu=leftPlans->findChild<QMenu*>("queuePlanMenu")){
                    findings["queueLeftContextMenu"]=menu->actions().size()>=5;menu->hide();menu->deleteLater();
                }
                if(!findings["queueLeftContextMenu"].toBool())fail("队列方案没有弹出右键操作");
            }
            taskQueue_.remove(example);refreshQueue_();
            navigate("endgame");flush();
            auto *highPage=pages_->currentWidget();
            auto *highTabs=highPage->findChild<QWidget*>("dungeonTopTabs");
            if(!highTabs||qAbs(highTabs->mapTo(highPage,highTabs->rect().center()).x()-highPage->width()/2)>27)
                fail("高难顶部切换受方案行影响，未居中");
            auto modes=findChild<QListWidget*>("endgameModes");
            auto part=findChild<QComboBox*>("towerPart");auto group=findChild<QComboBox*>("endgameTeamGroup");
            if(!modes||!part||!group)fail("未找到副本楼层控件");
            modes->setCurrentRow(0);
            QElapsedTimer wait;
            for(int tower=0;tower<3;++tower){
                group->setCurrentIndex(tower);flush();
                for(int floor=0;floor<4;++floor){
                    auto button=pages_->currentWidget()->findChild<QPushButton*>("formationPreview"+QString::number(floor));
                    if(!button||!button->isVisible())fail("未找到逐层配队入口");
                    button->click();flush();
                    if(part->currentIndex()!=floor)fail("逐层配队切换不正确");
                }
            }
            findings["towerFloorRoutes"]=12;
            {
                QPushButton *run=nullptr;
                for(auto *button: highPage->findChildren<QPushButton*>())
                    if(button->property("auditId").toString()=="endgameStart"){run=button;break;}
                if(!run)fail("未找到高难开始按钮");
                QScopedValueRollback<bool> active(automation_,false);
                QScopedValueRollback<bool> stopped(taskStopped_,false);
                QScopedValueRollback<QString> current(currentTask_,QString{});
                QScopedValueRollback<QString> confirmed(confirmedTask_,QString{});
                QScopedValueRollback<QString> launch(engineLaunchTask_,QString{});
                QScopedValueRollback<QString> stopping(endgameStoppingTask_,QString{});
                QScopedValueRollback<std::optional<StartRequest>> request(pendingStart_,std::nullopt);
                for(int i=0;i<modes->count();++i){
                    modes->setCurrentRow(i);
                    const auto id=modes->currentItem()->data(Qt::UserRole).toString();
                    pendingStart_=StartRequest{id,false,0.,config_};
                    refreshEndgameRun_();
                    if(run->text()!="启动中 · 点击取消"||!run->isEnabled())fail("高难启动中不可取消："+id);
                    run->click();
                    if(!pendingStart_||!pendingStart_->task.isEmpty()||run->text()!="开始副本任务")fail("高难取消未清除副本启动："+id);
                    pendingStart_.reset();
                    confirmedTask_=id;currentTask_=id;automation_=true;
                    refreshEndgameRun_();
                    if(run->text()!="停止任务"||!run->isEnabled())fail("已运行高难副本不能停止："+id);
                    endgameStoppingTask_=id;refreshEndgameRun_();
                    if(run->text()!="正在停止…"||run->isEnabled())fail("停止确认前状态错误："+id);
                    endgameStoppingTask_.clear();confirmedTask_.clear();currentTask_.clear();refreshEndgameRun_();
                    if(run->text()!="开始副本任务")fail("实时触发恢复后仍显示副本运行："+id);
                    automation_=false;
                }
                findings["endgameRunStop"]=true;
            }
            modes->setCurrentRow(0);refreshEndgameRun_();
            namespace intel=runtime::raid::intel;
            auto loadEncounterFixture=[&](const QString &mode,const char *env){
                const auto source=qEnvironmentVariable(env);
                if(source.isEmpty())return false;
                const auto path=intel::path(data_,mode);
                if(!QDir().mkpath(QFileInfo(path).absolutePath())||!QFile::copy(source,path)||
                   !intel::read(data_,mode).active())fail("本期敌人验收夹具不可用："+mode);
                return true;
            };
            const bool towerIntel=loadEncounterFixture("toa","OKWW_TOWER_INTEL_REVIEW");
            const bool seaIntel=loadEncounterFixture("whiwa","OKWW_SEA_INTEL_REVIEW");
            auto checkEncounter=[&](const QString &mode,int a,int b){
                const auto ref=intel::read(data_,mode);
                const auto known=ref.confirmedHigh(intel::key(a,b));
                const auto scope=findChild<QLabel*>("raidEncounterTitle");
                const auto high=findChild<QLabel*>("raidEncounterResistance");
                const auto rec=findChild<QLabel*>("raidEncounterSuggestion");
                if(!scope||!high||!rec||!high->isVisible()||!rec->isVisible())return false;
                const auto detail=intel::describe(ref.enemies(intel::key(a,b)));
                if(detail.isEmpty()||!high->accessibleDescription().contains(detail))return false;
                if(!known)return rec->text().contains("配队");
                return rec->text().contains("配队")&&
                    (known->isEmpty()||high->text().contains(intel::names(*known)));
            };
            group->setCurrentIndex(0);part->setCurrentIndex(2);flush();
            const auto checkTower=[&]{
                auto cfg=runtime::raid::values(taskById("TowerTask"));
                return std::make_pair(runtime::raid::Plan::read("TowerTask",cfg.value(runtime::raid::planKey).toString()),cfg);
            };
            auto [beforeTower,beforeCfg]=checkTower();
            const auto oldCrew=runtime::raid::members(beforeTower.towerCrew(beforeCfg,0,2));
            const auto oldOther=beforeTower.towerCrew(beforeCfg,0,3);
            auto teamView=findChild<QListWidget*>("endgameTeamSlots");
            if(!teamView||oldCrew.size()!=3)fail("逐层自动保存夹具未加载");
            {
                // Check the actual three cells, and the same floating point fit
                // used by both palettes and the gallery, with cached body art.
                const auto state=qEnvironmentVariable("OKWW_UI_REVIEW_STATE");
                if((state=="maximized"&&!isMaximized())||(state=="fullscreen"&&!isFullScreen()))
                    fail("窗口没有进入请求的最大化或全屏状态");
                if(state=="default"){
                    const auto work=property("startupWorkArea").toRect();
                    if(size()!=property("startupLayoutSize").toSize()||!work.contains(geometry()))
                        fail("默认启动尺寸未适配桌面工作区");
                    if(width()>=1280&&height()>=950){
                        const auto *raidArea=findChild<QScrollArea*>("endgameScroller");
                        const auto *enqueue=findChild<QPushButton*>("endgameEnqueue");
                        if(!raidArea||!enqueue||!raidArea->viewport()->rect().contains(
                            QRect(enqueue->mapTo(raidArea->viewport(),QPoint{}),enqueue->size())))
                            {grab().save(folder+"/04-layout-diagnostic.png");fail("默认尺寸下队列栏遮挡副本操作区");}
                    }
                }
                QJsonArray cards;
                int loaded=0;
                const auto clip=teamView->viewport()->rect();
                for(int i=0;i<3;++i){
                    const auto *item=teamView->item(i);
                    if(!item)fail("缺少角色槽位");
                    const auto cell=teamView->visualItemRect(item);
                    if(cell.isEmpty()||!clip.contains(cell))fail(QString("角色槽 %1 在窗口边缘被裁掉 (%2/%3)").arg(i+1).arg(cell.right()).arg(clip.right()));
                    const auto card=art::stageCard(cell);
                    if(card.isEmpty()||qAbs(card.width()/card.height()-.75)>0.0001)fail("角色卡片变形");
                    const auto bounds=card.adjusted(3,4,-3,-23);
                    const auto sprite=roleAtlas_?roleAtlas_->figure(item->data(Qt::UserRole+1).toString()):QPixmap{};
                    if(!sprite.isNull())++loaded;
                    for(const auto src:{QSizeF(180,560),QSizeF(570,260),sprite.isNull()?QSizeF(604,660):QSizeF(sprite.size())}){
                        const auto target=art::contain(src,bounds,true);
                        if(target.isEmpty()||qAbs(target.width()/target.height()-src.width()/src.height())>0.0001||
                           target.left()<bounds.left()-.001||target.top()<bounds.top()-.001||
                           target.right()>bounds.right()+.001||qAbs(target.bottom()-bounds.bottom())>.001)
                            fail("角色立绘宽高比、显示边界或落脚位置不正确");
                    }
                    cards.append(QJsonObject{{"cellWidth",cell.width()},{"cellHeight",cell.height()},{"cardWidth",card.width()},{"cardHeight",card.height()}});
                }
                findings["portraitLayout"]=QJsonObject{{"state",state},{"loadedFullFigures",loaded},{"cards",cards},
                    {"windowWidth",width()},{"windowHeight",height()}};
                if(qApp->property("previewRoleAtlas").toBool()&&loaded==0)fail("离线缓存没有实际立绘可验证");
                if(!grab().save(folder+"/04-tower-portrait-fit.png"))fail("立绘比例截图失败");
            }
            teamView->setCurrentRow(0);
            QString replacement;
            for(auto choice:pages_->currentWidget()->findChildren<QToolButton*>()){
                const auto name=choice->property("characterName").toString();
                if(choice->isVisible()&&choice->isEnabled()&&!name.isEmpty()&&!oldCrew.contains(name)){
                    replacement=name;choice->click();break;
                }
            }
            if(replacement.isEmpty())fail("没有可用于模拟的候选角色");
            wait.start();
            bool savedTower=false;
            while(wait.elapsed()<6500){
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,30);
                auto [saved,cfg]=checkTower();
                if(runtime::raid::members(saved.towerCrew(cfg,0,2)).value(0)==replacement){
                    if(saved.towerCrew(cfg,0,3)!=oldOther)fail("保存第三层改变了第四层队伍");
                    savedTower=true;break;
                }
            }
            if(!savedTower)fail("逐层配队未自动保存");
            part->setCurrentIndex(3);flush();part->setCurrentIndex(2);flush();
            if(!teamView->item(0)||teamView->item(0)->data(Qt::UserRole).toString()!=replacement)fail("逐层队伍重新打开时未保留");
            const auto removeOne=[&](int slot,qsizetype remaining){
                const auto target=teamView->item(slot)->data(Qt::UserRole).toString();
                if(target.isEmpty())return false;
                for(auto button:pages_->currentWidget()->findChildren<QToolButton*>()){
                    if(!button->isVisible()||!button->isEnabled()||button->property("characterName").toString()!=target)continue;
                    button->click();break;
                }
                QElapsedTimer timer;timer.start();
                while(timer.elapsed()<4500){
                    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,25);
                    auto [saved,cfg]=checkTower();
                    if(runtime::raid::members(saved.towerCrew(cfg,0,2)).size()==remaining&&!pendingFieldWrites_)
                        return teamView->item(slot)->data(Qt::UserRole).toString().isEmpty();
                }
                return false;
            };
            if(!removeOne(0,2)||!removeOne(1,1)||teamView->item(2)->data(Qt::UserRole).toString().isEmpty())
                fail("重复点击角色后，单人队未保存或其他槽位移位");
            findings["soloTowerAndDeselect"]=true;
            if(!grab().save(folder+"/04-tower-solo.png"))fail("单人深塔截图未保存");
            if(teamView->currentRow()!=1)fail("取消角色后光标没有停留在该槽");
            teamView->setCurrentRow(0);
            bool added=false;
            for(auto choice:pages_->currentWidget()->findChildren<QToolButton*>()){
                if(choice->isVisible()&&choice->isEnabled()&&!choice->isChecked()&&!choice->property("characterName").toString().isEmpty()){
                    choice->click();added=true;break;
                }
            }
            wait.start();
            while(wait.elapsed()<4500){
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,25);
                auto [saved,cfg]=checkTower();
                if(runtime::raid::members(saved.towerCrew(cfg,0,2)).size()==2&&!pendingFieldWrites_)break;
            }
            if(!added||wait.elapsed()>=4500||teamView->currentRow()!=1||
               !teamView->item(1)->data(Qt::UserRole).toString().isEmpty()||
               teamView->item(0)->data(Qt::UserRole).toString().isEmpty()||
               teamView->item(2)->data(Qt::UserRole).toString().isEmpty())
                fail("自动保存后没有停在下一空角色位");
            findings["dungeonSlotFocusAfterAutosave"]=true;
            if(!grab().save(folder+"/04-tower-next-slot.png"))fail("自动选位截图未保存");
            findings["towerAutosave"]=true;
            take(4,{},"深塔 · 左塔逐层配队");
            if(towerIntel){
                if(!checkEncounter("toa",1,3))fail("深塔主界面楼层抗性未绑定");
                part->setCurrentIndex(3);flush();
                if(!checkEncounter("toa",1,4))fail("切层后深塔抗性未刷新");
                part->setCurrentIndex(2);flush();
                findings["towerEncounterByFloor"]=true;
                if(qEnvironmentVariableIsSet("OKWW_ADVICE_REVIEW_FIXTURES")){
                    const auto *button=findChild<QPushButton*>("towerCurrentBuffs");
                    if(!button||!button->property("raidAdviceText").toString().contains("气动抗性降低10%"))
                        fail("深塔配队参考未显示楼层增益");
                    findings["towerBuffAdvice"]=true;
                }
            }
            findings["towerPlanner"]=takeDialog("raidPlanner","04-tower-plan.png",[&](QDialog *d){
                auto scope=d->findChild<QComboBox*>("raidTowerSkipScope");
                if(!scope||scope->count()!=4||d->findChild<QComboBox*>("raidTowerCopy"))return;
                const auto previous=scope->currentIndex();
                QJsonArray rows;
                for(int option=0;option<3;++option){
                    scope->setCurrentIndex(option);flush();
                    int skipped=0;
                    for(int n=0;n<12;++n)if(auto crew=d->findChild<QLabel*>("raidFloorCrew"+QString::number(n))){
                        const bool excluded=crew->text().startsWith("跳过");
                        if(n>=4&&n<8&&excluded)fail("切换深塔跳层范围影响中塔");
                        skipped+=excluded;
                    }
                    rows<<skipped;
                }
                findings["towerScopeOptions"]=rows;
                findings["towerSkippedBudgetRows"]=rows.at(2);
                scope->setCurrentIndex(3);flush();
                const auto *label=d->findChild<QLabel*>("raidFloorCrew4");
                auto *first=d->findChild<QAbstractButton*>("raidTowerFloorSwitch0");
                auto *middle=d->findChild<QAbstractButton*>("raidTowerFloorSwitch4");
                if(!first||!middle||!label||!first->isEnabled()||first->isChecked()||!middle->isChecked())
                    fail("进入自定义后未继承原挑战范围");
                first->click();middle->click();flush();
                if(!first->isChecked()||middle->isChecked()||!label->text().startsWith("跳过"))
                    fail("自定义开关未同步所选楼层");
                scope->setCurrentIndex(0);flush();
                if(first->isEnabled()||!middle->isChecked())fail("预设范围下的楼层开关没有锁定");
                scope->setCurrentIndex(3);flush();
                if(!first->isChecked()||middle->isChecked())fail("切回自定义丢失楼层选择");
                findings["towerCustomFloorSwitches"]=true;
                scope->setCurrentIndex(previous);flush();
                const auto large=d->size();
                d->resize(760,480);flush();
                auto *scroll=d->findChild<QScrollArea*>("raidTowerScroll");
                auto *enemy=d->findChild<QLabel*>("raidFloorEnemy0");
                auto *last=d->findChild<QLabel*>("raidFloorEnemy11");
                auto *apply=d->findChild<QPushButton*>("raidCancel");
                const bool framed=scroll&&enemy&&last&&apply&&scroll->isAncestorOf(last)&&
                    !d->findChild<QLineEdit*>("raidEffect0")&&scroll->verticalScrollBar()->maximum()>0&&
                    scroll->mapTo(d,QPoint{}).y()+scroll->height()<=apply->mapTo(d,QPoint{}).y()&&
                    apply->mapTo(d,QPoint{}).y()+apply->height()<=d->height();
                if(framed&&(!towerIntel||enemy->text().contains("惊蛰猎手")))
                    findings["towerCompactReadable"]=d->grab().save(folder+"/04-tower-plan-compact.png");
                d->resize(large);flush();
            });
            if(!findings["towerCompactReadable"].toBool())fail("楼层与体力小窗口遮挡、缺敌情或仍显示备注");
            if(findings["towerScopeOptions"].toArray()!=QJsonArray{0,4,6})fail("深塔三种跳层范围未按预期显示");
            group->setCurrentIndex(1);part->setCurrentIndex(0);
            take(5,{},"深塔 · 中塔逐层配队");
            modes->setCurrentRow(1);group->setCurrentIndex(1);
            if(seaIntel){
                auto *level=findChild<QComboBox*>("raidEncounterSeaLevel");
                if(!level)fail("缺少海墟敌情楼层切换");
                level->setCurrentIndex(level->findData(9));flush();
                if(!checkEncounter("whiwa",9,2))fail("海墟第9层下半敌情不匹配");
                group->setCurrentIndex(0);flush();
                if(!checkEncounter("whiwa",9,1))fail("海墟第9层上半敌情不匹配");
                level->setCurrentIndex(level->findData(10));flush();
                if(!checkEncounter("whiwa",10,1))fail("海墟第10层切换敌情不匹配");
                findings["wastesEncounterByFloorAndHalf"]=true;
                if(qEnvironmentVariableIsSet("OKWW_ADVICE_REVIEW_FIXTURES")){
                    const auto *button=findChild<QPushButton*>("towerCurrentBuffs");
                    const auto msg=button?button->property("raidAdviceText").toString():QString{};
                    if(!msg.contains("协奏能量回复至100%")||!msg.contains("额外增抗：冷凝"))
                        fail("海墟未分别使用半场的能量增益与额外抗性");
                    findings["seaBuffAdvice"]=true;
                }
                level->setCurrentIndex(level->findData(9));
                group->setCurrentIndex(1);
            }
            take(6,{},"冥歌海墟");
            if(const auto supplied=qEnvironmentVariable("OKWW_WASTES_REVIEW_CACHE");!supplied.isEmpty()){
                const QFileInfo info(supplied);
                const auto cache=data_+"/cache/seasonal/encore-zh-Hans-Live-v1";
                if(!info.isFile()||info.size()<=0||info.size()>512*1024||
                   !QDir().mkpath(cache)||!QFile::copy(supplied,cache+"/whiwa.json"))
                    fail("无法载入经核验的海墟离线目录");
                const QDir verifiedIcons(info.absolutePath()+"/icons");
                const auto files=verifiedIcons.entryInfoList(QDir::Files|QDir::NoSymLinks);
                if(!files.isEmpty()&&files.size()<=80&&QDir().mkpath(cache+"/icons"))
                    for(const auto &icon:files)
                        if(icon.size()>0&&icon.size()<256*1024)
                            QFile::copy(icon.absoluteFilePath(),cache+"/icons/"+icon.fileName());
            }
            findings["wastesPlanner"]=takeDialog("raidPlanner","06-wastes-plan.png",[&](QDialog *d){
                findings["wastesPriorityOnly"]=!d->findChild<QComboBox*>("wastesToken0")&&
                    !d->findChild<QLineEdit*>("raidToken0")&&d->findChild<QPushButton*>("wastesPriority0")&&
                    d->findChild<QPushButton*>("wastesPriority1");
                auto upper=d->findChild<QLabel*>("wastesSquad0");
                auto lower=d->findChild<QLabel*>("wastesSquad1");
                findings["wastesLineupsReadOnly"]=upper&&lower&&upper->text().contains(" / ")&&lower->text().contains(" / ")&&
                    !d->findChild<QComboBox*>("wastesTeamMode0")&&!d->findChild<QComboBox*>("wastesMember0_0")&&
                    !d->findChild<QPushButton*>("wastesPool");
            });
            if(!findings["wastesPriorityOnly"].toBool()||!findings["wastesLineupsReadOnly"].toBool())
                fail("海墟信物入口或只读队伍展示不正确");
            if(const auto supplied=qEnvironmentVariable("OKWW_WASTES_REVIEW_CACHE");!supplied.isEmpty()){
                int goldFilled=0;
                findings["wastesGoldDialog"]=takeDialog("raidPlanner","06-wastes-plan.png",[&](QDialog *d){
                    if(auto stock=d->findChild<QPushButton*>("wastesInventory")){
                        QTimer callback;
                        callback.setSingleShot(true);
                        connect(&callback,&QTimer::timeout,this,[&]{
                            auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                            if(!dialog||dialog==d)return;
                            for(int i=0;i<3;++i)if(auto *input=dialog->findChild<QLineEdit*>("wastesGold"+QString::number(i)))
                                goldFilled+=!input->text().trimmed().isEmpty();
                            dialog->grab().save(folder+"/06-wastes-gold.png");
                            dialog->reject();
                        });
                        callback.start(180);stock->click();
                    }
                });
                if(goldFilled!=3)fail("当期 3 个黄金信物未自动带入库存");
                findings["wastesGoldAutofilled"]=goldFilled;
                int visibleBuffs=0,addedPriority=0;
                findings["wastesFixturePlanner"]=takeDialog("raidPlanner","06-wastes-verified.png",[&](QDialog *d){
                    if(auto priority=d->findChild<QPushButton*>("wastesPriority0")){
                        auto toggle=d->findChild<QCheckBox*>("wastesPriorityPerFloor");
                        if(!toggle||toggle->isChecked()||!priority->text().contains("全局"))fail("海墟默认应沿用全局优先级");
                        toggle->setChecked(true);
                        if(!priority->text().contains("本层"))fail("海墟按层编辑未切换作用范围");
                        toggle->setChecked(false);
                        if(!priority->text().contains("全局"))fail("关闭按层编辑未恢复全局");
                        QTimer callback;callback.setSingleShot(true);
                        connect(&callback,&QTimer::timeout,this,[&]{
                            auto picker=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                            if(!picker||picker==d)return;
                            if(auto list=picker->findChild<QListWidget*>("wastesRankAll")){
                                visibleBuffs=list->count();list->setCurrentRow(-1);
                                // Select a known unlimited coin verified in the live test.
                                for(int n=0;n<list->count();++n){
                                    if(list->item(n)->text().contains("锈蚀古币")){
                                        list->setCurrentRow(n);break;
                                    }
                                }
                            }
                            if(auto add=picker->findChild<QPushButton*>("wastesRankAdd")){
                                if(auto verified=picker->findChild<QCheckBox*>("wastesRankVerify");
                                   verified&&verified->isVisible()){
                                    if(!add->isEnabled())verified->setChecked(true);
                                }
                                if(add->isEnabled())add->click();
                            }
                            if(auto order=picker->findChild<QListWidget*>("wastesRankOrder"))addedPriority=order->count();
                            if(picker->layout())picker->layout()->activate();
                            picker->grab().save(folder+"/06-wastes-priority.png");
                            if(addedPriority>0){
                                if(auto done=picker->findChild<QPushButton*>("wastesRankDone"))done->click();
                                else picker->reject();
                            }else picker->reject();
                        });
                        callback.start(300);
                        priority->click();
                    }
                });
                if(visibleBuffs<21)fail("海墟核验目录未显示完整的 21 个信物");
                if(addedPriority<1)fail("海墟优先级未接受信物条目");
                findings["wastesVerifiedCatalogRows"]=visibleBuffs;
                findings["wastesPriorityEditable"]=true;
                const auto cfg=runtime::raid::values(taskById("WastesTask"));
                const auto saved=runtime::raid::Plan::read("WastesTask",cfg.value(runtime::raid::planKey).toString());
                const bool persisted=saved.wastes&&saved.wastes->sharing&&
                    saved.wastes->sharedTokens[0].ranks()&&saved.wastes->effective(7)[0].ranks();
                if(!persisted)fail("海墟全局信物优先级未自动保存并继承");
                findings["wastesPriorityAutosaved"]=true;
            }
            int locks=0;
            for(auto choice:pages_->currentWidget()->findChildren<QToolButton*>())if(choice->property("usedBy").toString()=="上半已用"&&!choice->isEnabled())++locks;
            findings["upperHalfLocks"]=locks;
            modes->setCurrentRow(2);group->setCurrentIndex(1);take(7,{},"终焉矩阵");
            if(qEnvironmentVariableIsSet("OKWW_ADVICE_REVIEW_FIXTURES")){
                const auto *button=findChild<QPushButton*>("raidMatrixAdvice");
                const auto *round=findChild<QComboBox*>("raidMatrixPreviewRound");
                const auto msg=button?button->property("raidAdviceText").toString():QString{};
                if(!round||!round->isVisible()||!msg.contains("通用强化")||!msg.contains("未选回路"))
                    fail("矩阵配队参考未加载当前轮次及可选增益");
                findings["matrixBuffAdvice"]=true;
                findings["views"]=views;findings["ok"]=true;
                writeJson(report,findings);QCoreApplication::exit(0);return;
            }
            {
                auto *raidScroll=findChild<QScrollArea*>("endgameScroller");
                auto *matrixRail=findChild<QWidget*>("matrixPlanRail");
                auto *side=findChild<QWidget*>("sideTeams");
                auto geometry=[&]{
                    QList<QRect> live{QRect(teamView->mapTo(this,QPoint{}),teamView->size())};
                    for(int i=0;i<3;++i){
                        const auto r=teamView->visualItemRect(teamView->item(i));
                        live.append(QRect(teamView->viewport()->mapTo(this,r.topLeft()),r.size()));
                    }
                    return live;
                };
                if(!raidScroll||!matrixRail||!side)fail("三副本共用编队布局缺失");
                raidScroll->verticalScrollBar()->setValue(0);flush();
                const auto baseline=geometry();
                for(const int idx:{0,1,2,1,0,2}){
                    modes->setCurrentRow(idx);flush();
                    raidScroll->verticalScrollBar()->setValue(0);flush();
                    const auto current=geometry();
                    if(current!=baseline){
                        const auto a=baseline.first(),b=current.first();
                        fail(QString("副本切换后角色槽几何不一致 %1: %2,%3 %4x%5 vs %6,%7 %8x%9").arg(idx)
                           .arg(a.x()).arg(a.y()).arg(a.width()).arg(a.height()).arg(b.x()).arg(b.y()).arg(b.width()).arg(b.height()));
                    }
                    if(idx==2){
                        if(!matrixRail->isVisible()||!side->isAncestorOf(matrixRail)||matrixRail->height()<115)
                            fail("矩阵出战顺序未利用原左侧空间");
                        auto *select=matrixRail->findChild<QPushButton*>("formationPreview0");
                        if(!select||!select->isVisible())fail("矩阵左侧缺少可点选的队伍");
                        select->click();flush();
                        if(group->currentIndex()!=0||geometry()!=baseline)fail("矩阵选队后槽位发生移动");
                    }
                    const auto file=QStringList{"04-stage-tower.png","06-stage-sea.png","07-stage-matrix.png"}.value(idx);
                    if(!grab().save(folder+"/"+file))fail("无法保存统一布局截图");
                }
                group->setCurrentIndex(1);flush();
                findings["formationSlotsIdentical"]=true;
                findings["matrixQueueLeft"]=true;
                auto *stable=findChild<QPushButton*>("matrixProtocolStable");
                auto *expand=findChild<QPushButton*>("matrixProtocolExpand");
                auto *protocol=findChild<QComboBox*>("matrixProtocol");
                if(!stable||!expand||!protocol||stable->mapTo(this,QPoint()).x()>=expand->mapTo(this,QPoint()).x()||
                    !protocol->itemData(0).toBool()||protocol->itemData(1).toBool())fail("矩阵配置未保留稳态先于奇点的顺序与协议标识");
                findings["matrixStableFirst"]=true;
            }
            if(!pages_->currentWidget()->findChild<QScrollArea*>("endgameInlineSettings")||
               pages_->currentWidget()->findChild<QTabBar*>("endgameConfigTabs"))
                fail("高难配置仍有旧页签");
            findings["endgameInlineSettings"]=true;
            findings["matrixPlanner"]=takeDialog("raidPlanner","07-matrix-plan.png",[&](QDialog *d){
                auto team=d->findChild<QLabel*>("matrixReadOnlyTeam0");
                auto config=d->findChild<QPushButton*>("matrixConfigureCircuit0");
                auto def=d->findChild<QPushButton*>("raidDefaultCircuitCard2");
                if(!team||!config||!def||!def->isVisible())return;
                def->click();
                auto defaultChoice=d->findChild<QComboBox*>("raidCircuit");
                findings["matrixDefaultCard"]=defaultChoice&&defaultChoice->currentIndex()==1;
                QTimer callback;callback.setSingleShot(true);
                connect(&callback,&QTimer::timeout,this,[&]{
                    auto chooser=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!chooser||chooser==d)return;
                    if(auto choice=chooser->findChild<QPushButton*>("matrixTeamCard3"))choice->click();
                    chooser->grab().save(folder+"/07-matrix-circuits.png");
                    auto buttons=chooser->findChild<QDialogButtonBox*>();
                    if(buttons)buttons->button(QDialogButtonBox::Ok)->click();
                    else chooser->reject();
                });
                callback.start(160);config->click();
                auto position=d->findChild<QComboBox*>("raidTeamCircuit0");
                findings["matrixTeamCard"]=position&&position->currentIndex()==3;
            });
            if(!findings["matrixDefaultCard"].toBool()||!findings["matrixTeamCard"].toBool())
                fail("矩阵默认位置和独立回路测试未通过");
            const auto matrixCfg=runtime::raid::values(taskById("MatrixTask"));
            const auto savedMatrix=runtime::raid::Plan::read("MatrixTask",matrixCfg.value(runtime::raid::planKey).toString());
            if(savedMatrix.circuit!=2||savedMatrix.byTeam[0]!=3)fail("矩阵默认回路与队伍回路未自动保存");
            findings["matrixCircuitAutosaved"]=true;
            findings["matrixAutomation"]=takeDialog("raidPlanner","07-matrix-automation.png",[](QDialog *d){
                if(auto tabs=d->findChild<QTabWidget*>("raidMatrixTabs"))tabs->setCurrentIndex(tabs->count()-1);
            });
            {
                const auto previous=runtime::raid::values(taskById("MatrixTask"));
                const auto protocolValue=[this]{return runtime::raid::values(taskById("MatrixTask"));};
                const auto await=[&](auto predicate){
                    QElapsedTimer timeout;timeout.start();
                    while(timeout.elapsed()<6500){
                        flush();if(!pendingFieldWrites_&&predicate())return true;
                        QThread::msleep(10);
                    }
                    return false;
                };
                auto *stable=findChild<QPushButton*>("matrixProtocolStable");
                auto *expand=findChild<QPushButton*>("matrixProtocolExpand");
                if(!stable||!expand)fail("找不到矩阵协议入口");
                stable->click();
                if(!await([&]{return protocolValue()["Run Stable Protocol"].toBool();}))fail("未切换到稳态验收配置");
                const auto saved=protocolValue()["Team List"].toString();
                if(!runtime::raid::rows(saved).isEmpty()||group->count()<4)fail("矩阵空协议预置四个配置位失败");
                auto *fourth=findChild<QPushButton*>("formationPreview3");
                if(!fourth||!fourth->isEnabled()||fourth->property("matrixTeamCreated").toBool())fail("第四个配置位未创建但应能直接切换");
                fourth->click();flush();
                if(group->currentIndex()!=3||protocolValue()["Team List"].toString()!=saved)fail("仅切换配置位不应创建队伍");
                if(!grab().save(folder+"/07-matrix-preview-slots.png"))fail("矩阵配置位截图失败");
                bool picked=false;
                for(auto *btn:pages_->currentWidget()->findChildren<QToolButton*>()){
                    if(btn->isEnabled()&&btn->isVisible()&&!btn->property("characterName").toString().isEmpty()){
                        btn->click();picked=true;break;
                    }
                }
                if(!picked||!await([&]{return runtime::raid::rows(protocolValue()["Team List"].toString()).size()==1;})||
                   group->currentIndex()!=0)fail("从第四配置位选人应创建第一支实际队伍，不写入空队伍");
                expand->click();
                if(!await([&]{return !protocolValue()["Run Stable Protocol"].toBool()&&protocolValue()["Team List"]==previous["Team List"];}))
                    fail("另一协议的队伍被新建操作改变");
                findings["matrixFourPreviewSlots"]=true;
            }

            navigate("daily");flush();
            auto *classicDaily=pages_->currentWidget();
            auto *tabs=classicDaily->findChild<QWidget*>("dungeonTopTabs");
            auto *list=classicDaily->findChild<QWidget*>("dailyRoutes");
            int cards=0;
            if(list)for(auto *child:list->findChildren<QFrame*>(Qt::FindDirectChildrenOnly))
                cards+=dynamic_cast<classic::ExpandCard*>(child)!=nullptr;
            if(!tabs||!tabs->isVisible()||tabs->findChildren<QToolButton*>().size()!=2||
               !list||cards<10||
               classicDaily->findChild<QWidget*>("categoriesBar"))fail("日常未恢复原版全宽任务卡和顶部切换");
            if(qAbs(tabs->mapTo(classicDaily,tabs->rect().center()).x()-classicDaily->width()/2)>27)
                fail("日常和高难切换没有居中");
            const auto tabButtons=tabs->findChildren<QToolButton*>();
            if(tabButtons.size()!=2||tabButtons.first()->size()!=QSize(78,29)||tabButtons.last()->size()!=QSize(78,29))
                fail("日常与高难未使用统一紧凑切换");
            if(!grab().save(folder+"/17-daily-classic-collapsed.png"))fail("日常列表截图失败");
            showDaily("DailyTask2");flush();
            auto *card=dynamic_cast<classic::ExpandCard*>(classicDaily->findChild<QFrame*>("daily-DailyTask2"));
            if(!card||!card->expanded()||!card->body()->findChild<QWidget*>("dailyInlineEditor"))
                fail("settings did not expand inside the original task card");
            auto *editor=card->body()->findChild<QWidget*>("dailyInlineEditor");
            auto *budget=editor->findChild<QLabel*>("dailyPlanBudget");
            if(!budget||!budget->isVisibleTo(editor)||
               editor->findChild<QPushButton*>("dailyStart")||
               editor->findChild<QPushButton*>("dailyEnqueue"))
                fail("日常展开表单仍残留底部重复按钮或布局异常");
            findings["dailyClassicExpanded"]=true;
            {
                auto panel=pages_->currentWidget();
                auto route=panel->findChild<QToolButton*>("dailyQuickStart-DailyTask2");
                auto routeQueue=panel->findChild<QToolButton*>("dailyQuickQueue-DailyTask2");
                if(!route||!routeQueue||!routeQueue->isVisible())fail("日常展开后顶部原有按钮未保持显示");
                auto logs=panel->findChild<QToolButton*>("dailyQuickStart-TacetTask2");
                QScopedValueRollback<bool> mode(automation_,true);
                QScopedValueRollback<QString> current(currentTask_,QString("DailyTask2"));
                QScopedValueRollback<QString> confirmed(confirmedTask_,QString("DailyTask2"));
                refreshDailyRun_();flush();
                if(!route->property("dailyQuickStop").toBool())
                    fail("日常顶部快捷停止状态未生效");
                if(!grab().save(folder+"/17-daily-running.png"))fail("日常运行中截图保存失败");
                showDaily("TacetTask2");
                if(!route->property("dailyQuickStop").toBool()||
                   !logs||logs->property("dailyQuickStop").toBool())fail("切换日常列表时显示了错误的运行任务");
                confirmedTask_="TacetTask2";currentTask_=confirmedTask_;
                refreshDailyRun_();
                if(route->property("dailyQuickStop").toBool()||!logs->property("dailyQuickStop").toBool())
                    fail("新脚本接管后未迁移快捷按钮状态");
                findings["dailyRunStopAndRunningBadge"]=true;
            }
            refreshDailyRun_();
            auto waitForSave=[&](const std::function<bool()> &ready){
                QElapsedTimer done;done.start();
                while(done.elapsed()<3200){
                    flush();
                    if(!pendingFieldWrites_&&ready())return true;
                    QThread::msleep(8);
                }
                return false;
            };
            showDaily("DailyTask2");flush();
            auto *spin=findChild<QSpinBox*>("dailyTacetF2");
            auto *scheme=findChild<QComboBox*>("dailyPresets");
            auto *extra=findChild<QAbstractButton*>("dailyExtra0");
            if(!spin||!scheme||scheme->currentText()!="默认方案"||!dynamic_cast<classic::Switch*>(extra)||
                findChild<QPushButton*>("dailyApply"))fail("每日默认方案或附加任务开关不正确");
            spin->setValue(15);
            if(!waitForSave([&]{return aurora::value(taskById("DailyTask2"),"Which Tacet Suppression to Farm").toInt()==15;}))
                fail("每日默认方案的行号未自动保存");
            const auto before=taskQueue_.items().size();
            auto *quickAdd=classicDaily->findChild<QToolButton*>("dailyQuickQueue-TacetTask2");
            if(!quickAdd||!quickAdd->isVisible()||!quickAdd->isEnabled())fail("折叠任务卡未显示可用的加入队列");
            const auto routeCard=classicDaily->findChild<QWidget*>("daily-TacetTask2");
            const auto routeButtons=routeCard ? routeCard->findChildren<QToolButton*>() : QList<QToolButton*>{};
            int aligned=0;
            for(const auto *btn:routeButtons){
                if(!btn->property("dailyHeaderAction").toBool())continue;
                if(!btn->isVisible()||btn->size()!=quickAdd->size()||
                   btn->mapTo(routeCard,QPoint()).y()!=quickAdd->mapTo(routeCard,QPoint()).y())
                    fail("日常任务卡按钮大小或垂直对齐不一致");
                ++aligned;
            }
            if(aligned!=4)fail("日常任务卡未显示四个等宽按钮");
            findings["dailyEqualActions"]=true;
            if(!grab().save(folder+"/17-daily-equal-actions.png"))fail("日常按钮截图失败");
            quickAdd->click();flush();
            if(taskQueue_.items().size()!=before+1||workspaceId_!="daily"||
               taskQueue_.items().last().task!="TacetTask2")fail("折叠任务未正确加入队列");
            showDaily("FarmEchoTask2");flush();
            auto *f2=findChild<QSpinBox*>("f2TargetRow");
            if(!f2||findChild<QPushButton*>("applyF2Target"))fail("挑战副本仍需手动应用行号");
            f2->setValue(17);
            if(!waitForSave([&]{return aurora::value(taskById("FarmEchoTask2"),"Which Boss Challenge to Teleport").toInt()==17;}))
                fail("挑战副本行号未自动保存");
            findings["dailyAutoAndQuickQueue"]=true;
            take(8,{},"4C 声骸讨伐");
            showDaily("TacetTask2");take(9,{},"无音区刷取");
            showDaily("ForgeryTask2");take(10,{},"凝素领域");
            showDaily("MergeEchoTask");
            if(auto quantity=findChild<QSpinBox*>("discardedCount"))quantity->setValue(342);
            if(auto input=findChild<QPlainTextEdit*>("echoReviewInput"))input->setPlainText("生命值\n防御力\n暴击伤害\n湮灭伤害加成");
            take(11,{},"声骸自动合成");
            navigate("axis");flush();
            if(auto seek=findChild<QSlider*>("axisSeek"))seek->setValue(4820);
            take(12,{},"跑轴专属台");
            findings["axisSettings"]=takeDialog("axisRecordSettings","12-axis-recording.png");
            if(qEnvironmentVariableIntValue("OKWW_UI_REVIEW_CLIP")==1) {
                const auto clip=data_+"/review-timecode.avi";
                makeClockFixture(clip);
                qApp->setProperty("reviewTestClip",clip);
                auto display=findChild<QWidget*>("axisReplay");
                auto link=findChild<QPushButton*>("linkLocalClip");
                if(!display || !link || !link->isEnabled())fail("未找到录像回放控件");
                link->click();wait.restart();
                while(!display->property("hasDecodedFrame").toBool() && wait.elapsed()<5000)
                    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,30);
                if(!display->property("hasDecodedFrame").toBool())fail("无法解码测试录像");
                flush();const auto extra=QString("12-video-demo.png");
                if(!grab().save(folder+"/"+extra))fail("录像验收截图保存失败");
                findings["demoClip"]=QJsonObject{{"file",extra},{"source","synthetic MJPEG timecode; local file via FFmpeg"}};
                link->click();qApp->setProperty("reviewTestClip",QVariant{});
            }
            navigate("teamHub");flush();
            if (teamList_ && teamList_->count()) {
                teamList_->setCurrentRow(0);
                QElapsedTimer codeWait;codeWait.start();
                while(code_->toPlainText().isEmpty() && codeWait.elapsed()<1500)QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,30);
                if(refreshTeamHub_)refreshTeamHub_();
            }
            // Optional downloaded index *metadata only*. This runs exclusively
            // inside the temporary review profile; never fetch or execute a ZIP.
            const auto publicIndex=qEnvironmentVariable("OKWW_WORKSHOP_REVIEW_INDEX");
            if (!publicIndex.isEmpty()) {
                QFile source(publicIndex);
                if(!source.open(QIODevice::ReadOnly)||source.size()>8'000'000)
                    fail("工坊验收索引无法读取");
                const auto snapshot=QJsonDocument::fromJson(source.readAll()).object();
                const auto rawRows=snapshot.value("entries").toArray();
                if(rawRows.isEmpty()||rawRows.size()>2000)fail("工坊验收索引无效");
                QJsonArray rows;
                for(auto item:rawRows){
                    const auto entry=item.toObject();
                    if (entry["id"].toString().size()!=64||entry["team"].toString().isEmpty())
                        fail("工坊验收条目无效");
                    QJsonObject sanitized;
                    for(auto k:{"id","name","team","description","author","version","timestamp"})
                        sanitized[k]=entry.value(k);
                    rows.append(sanitized);
                }
                const QString cache=data_+"/workshop-library";
                if(!QDir().mkpath(cache))fail("工坊验收临时目录不可用");
                writeJson(cache+"/index.json",{{"entries",rows},{"last_checked",snapshot["last_checked"]}});
                int renderCount=0;
                const auto dialogSaved=takeDialog("openWorkshop","13-workshop.png",[&](QDialog *dialog){
                    auto *split=dialog->findChild<QSplitter*>("workshopLibrarySplit");
                    if(split&&split->count()==2){
                        const int gap=split->widget(1)->x()-split->widget(0)->geometry().right()-1;
                        findings["workshopLibraryGap"]=gap;
                    }
                    auto *table=dialog->findChild<QTableWidget*>("workshopTable");
                    if(!table)return;
                    QElapsedTimer read;read.start();
                    while(!table->rowCount()&&read.elapsed()<20000)
                        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents,30);
                    renderCount=table->rowCount();
                    if(renderCount>0)table->selectRow(0);
                });
                if(!dialogSaved||renderCount!=rows.size()||!teamList_||!code_||findChild<QListWidget*>("workshopSummaries"))
                    fail(QString("旧版工坊布局或索引读取失败：%1 / %2").arg(renderCount).arg(rows.size()));
                findings["workshop"]=QJsonObject{{"dialog","13-workshop.png"},{"dialogRows",renderCount},
                      {"classicLayout",true},{"network",false},{"archivesImported",0},
                      {"source","offline public index metadata in temporary profile"}};
            }
            const auto workshopPage=pages_->currentWidget();
            auto *create=workshopPage->findChild<QPushButton*>("createTeamButton");
            auto *open=workshopPage->findChild<QPushButton*>("openWorkshop");
            bool replay=false;
            for(auto *button:workshopPage->findChildren<QPushButton*>())if(button->text()=="跑轴复盘")replay=true;
            if(!create||!open||replay||create->width()!=open->width()||
               create->mapTo(this,QPoint{}).x()!=open->mapTo(this,QPoint{}).x())
                fail("工坊左侧按钮未对齐或仍重复显示跑轴复盘");
            findings["workshopActionColumns"]=true;
            auto *teamSplit=workshopPage->findChild<QSplitter*>("teamWorkshopSplit");
            if(!teamSplit||teamSplit->count()!=2||
               teamSplit->widget(1)->x()-teamSplit->widget(0)->geometry().right()-1<10||
               findings["workshopLibraryGap"].toInt()<10)
                fail("工坊左右栏的间距不足");
            findings["teamWorkshopGap"]=teamSplit->widget(1)->x()-teamSplit->widget(0)->geometry().right()-1;
            take(13,{},"队伍与工坊 · 左侧独立队伍框");
            bool nextCombo=false;
            const auto createSaved=takeDialog("createTeamButton","13-team-create.png",[&](QDialog *dialog){
                auto *first=dialog->findChild<QComboBox*>("createTeamSlot1");
                auto *second=dialog->findChild<QComboBox*>("createTeamSlot2");
                auto *third=dialog->findChild<QComboBox*>("createTeamSlot3");
                if(!first||!second||!third||first->count()<3||first->currentIndex()!=-1)return;
                auto pick=[&](QComboBox *box,int index){
                    box->hidePopup();
                    box->setCurrentIndex(index);
                    QMetaObject::invokeMethod(box,"activated",Qt::DirectConnection,Q_ARG(int,index));
                    QElapsedTimer ticks;ticks.start();
                    while(ticks.elapsed()<180){QApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(4);}
                };
                pick(first,0);
                const bool secondOpen=second->property("openedByTeamAdvance").toBool()&&second->currentIndex()==-1;
                pick(second,1);
                const bool thirdOpen=third->property("openedByTeamAdvance").toBool()&&third->currentIndex()==-1;
                third->hidePopup();
                nextCombo=secondOpen&&thirdOpen;
            });
            if(!createSaved||!nextCombo)fail("创建队伍未依次打开后续角色位");
            findings["createTeamAdvances"]=true;
            if(!teamList_->parentWidget()||!teamList_->isVisible()||
               teamList_->mapTo(pages_->currentWidget(),QPoint{}).x()>370)fail("工坊旧版左侧队伍框未恢复");
            {
                const auto fixture=catalog_;
                auto emptyCatalog=fixture;emptyCatalog["teams"]=QJsonArray{};
                setCatalog(emptyCatalog);flush();
                auto *empty=teamList_->findChild<QLabel*>("workshopEmptyTeams");
                auto *editorFrame=findChild<QFrame*>("workshopEditorFrame");
                if(!empty||!empty->isVisible()||teamList_->frameWidth()<1||!code_->toPlainText().isEmpty()||
                   !editorFrame||!editorFrame->isVisible()||editorFrame->frameWidth()<1||!editorFrame->isAncestorOf(code_)||
                   !grab().save(folder+"/13-workshop-empty.png"))fail("工坊无队伍时没保留边框和说明");
                setCatalog(fixture);flush();
                findings["workshopEmptyFrame"]=true;
            }
            take(14,"settings","软件设置 · 旧版纵向布局");
            auto *settingsScroll=qobject_cast<QScrollArea*>(pages_->currentWidget());
            auto *themeCard=pages_->currentWidget()->findChild<QWidget*>("classicSettingsAppearance");
            auto *languageCard=pages_->currentWidget()->findChild<QWidget*>("classicSettingsLanguage");
            auto *options=pages_->currentWidget()->findChild<QWidget*>("classicSettingsOptions");
            if(!settingsScroll||!themeCard||!languageCard||!options||!options->isAncestorOf(globalCards_.value("Basic Options"))||
               !globalCards_.value("Basic Options")->expanded()||
               themeCard->geometry().bottom()>=languageCard->geometry().top()||
               languageCard->geometry().bottom()>=options->geometry().top()||
               pages_->currentWidget()->findChild<QTabWidget*>("shortcutTabs"))
                fail("设置未恢复单列布局或原有基础项仍未展开");
            auto *resourceUpdates=settingsScroll->findChild<QWidget*>("settingsResourceUpdates");
            if(!resourceUpdates||!resourceUpdates->findChild<QPushButton*>("settingsAtlasSync")||
               !resourceUpdates->findChild<QPushButton*>("settingsWorkshop")||
               !resourceUpdates->findChild<QPushButton*>("settingsF2Import")||
               !resourceUpdates->findChild<QPushButton*>("settingsRefreshWastesTask")||
               settingsScroll->findChild<QWidget*>("settingsAppUpdates")||
               settingsScroll->findChild<QPushButton*>("settingsCheckAppUpdates"))
                fail("设置页仍有应用更新入口或资源更新未集中");
            auto *timing=settingsScroll->findChild<QWidget*>("settingsInputTiming");
            if(!timing||!timing->findChild<QDoubleSpinBox*>("settingsTiming-kmbox.position_settle"))
                fail("输入时序没有移入设置页");
            const int oldSettingsY=settingsScroll->verticalScrollBar()->value();
            settingsScroll->ensureWidgetVisible(resourceUpdates,15,12);flush();
            if(!grab().save(folder+"/14-resource-updates.png"))fail("资源更新截图未保存");
            if(auto *card=dynamic_cast<classic::ExpandCard*>(timing)){
                card->setExpanded(true);flush();
                settingsScroll->ensureWidgetVisible(timing,15,12);flush();
                if(!grab().save(folder+"/14-input-timing.png"))fail("设置输入时序截图未保存");
                card->setExpanded(false);
            }
            settingsScroll->verticalScrollBar()->setValue(oldSettingsY);flush();
            findings["settingsResourceUpdatesOnly"]=true;
            findings["settingsVerticalCards"]=true;
            if(dockPanel_->isVisible()||dockToggle_->isVisible())fail("设置仍显示任务队列");
            navigate("dualpc");flush();
            if(dockPanel_->isVisible()||dockToggle_->isVisible())fail("双机设置仍显示任务队列");
            findings["settingsDockHidden"]=true;
            take(15,"logs","运行日志与诊断");
            take(16,"about","更新与关于 · 旧版纵向布局");
            auto *aboutScroll=qobject_cast<QScrollArea*>(pages_->currentWidget());
            QStringList sections;
            if(aboutScroll)for(auto *card:aboutScroll->widget()->findChildren<QWidget*>(QString{},Qt::FindDirectChildrenOnly))
                if(card->property("aboutSection").isValid())sections<<card->property("aboutSection").toString();
            if(!aboutScroll||sections!=QStringList{"project","version","contact","features"}||
               aboutScroll->findChild<QTabWidget*>("aboutReferences")||!aboutScroll->findChild<QLabel*>("aboutNotice"))
                fail("关于未恢复项目、更新、联系和说明的原始布局");
            if(!aboutScroll->findChild<QCheckBox*>("autoCheckAppUpdates")||
               !aboutScroll->findChild<QPushButton*>("checkAppUpdates"))
                fail("关于页丢失应用更新入口");
            findings["aboutVerticalCards"]=true;
            const auto withPage=[&](const QString &id,const QString &file){
                navigate(id);flush();
                return workspaceId_==id&&!dockPanel_->isVisible()&&!dockToggle_->isVisible()&&grab().save(folder+"/"+file);
            };
            if(!withPage("Game Hotkey","14-game-hotkeys.png")||!withPage("Character Config","14-character-settings.png"))
                fail("游戏快捷键或角色设置独立页面未恢复");
            if(!withPage("Task Recovery","14-interruption-recovery.png"))fail("中断恢复页未恢复");
            auto *queueRetryField=findChild<QSpinBox*>("field-Queue Failure Retry Limit");
            if(!queueRetryField||!queueRetryField->isVisible()||queueRetryField->minimum()!=-1||queueRetryField->maximum()!=100)
                fail("中断恢复缺少队列重试次数");
            findings["queueRetryField"]=true;
            findings["classicSettingsNavigation"]=true;
            showDaily("DailyTask2");take(17,{},"每日委托与活跃 · 每日任务与清体策略配置");
            if(roleAtlas_)findings["art"]=QJsonObject{{"liveEntries",int(roleAtlas_->ids().size())},{"local",roleAtlas_->localTotal()},
                {"nativeBodies",roleAtlas_->localCount()},{"nativeIcons",roleAtlas_->localCount(true)},{"network",roleAtlas_->onlineAllowed()}};
            {
                const auto previousError=executionError_,previousRetry=retryTaskId_,previousTask=currentTask_;
                recoveryRequest_=StartRequest{"WastesTask",false,0.,config_};
                currentTask_="WastesTask";
                showExecutionError("第 9 层 · 未确认海墟地图",{{"task","WastesTask"},{"phase","task"},
                    {"selected_task","WastesTask"},{"diagnostic_report","offline-review"}});
                auto *popup=runtimeErrorDialog_.data();
                auto *next=popup?popup->findChild<QLabel*>("runtimeErrorNextStep"):nullptr;
                auto *cancel=popup?popup->findChild<QPushButton*>("cancelFailureRetry"):nullptr;
                if(!popup||!popup->isVisible()||popup->isModal()||!next||!next->text().contains("上期回顾")||
                   !cancel||!cancel->isVisible()||!taskRecoveryTimer_.isActive())fail("海墟自动重试未显示非模态报错及指引");
                popup->grab().save(folder+"/18-wastes-error-guidance.png");
                cancel->click();
                if(taskRecoveryTimer_.isActive())fail("弹窗取消自动重试未生效");
                popup->close();executionError_=previousError;retryTaskId_=previousRetry;currentTask_=previousTask;
                banner_->hide();updateStartControl();
                findings["wastesRecoveryGuidance"]=true;
            }
            findings["views"]=views;findings["exitDeviceState"]=backend_.snapshot()["running"].toBool();
            findings["queueSize"]=taskQueue_.items().size();
            findings["queueRunning"]=taskQueue_.running();
            writeJson(folder+"/actions.json",actions);
            writeJson(report,findings);
            QCoreApplication::exit(0);
        } catch(const std::exception &e) {
            writeJson(report,{{"error",errorText(e)}});QCoreApplication::exit(3);
        }
    });
    timer->start();
}
} // namespace okww
