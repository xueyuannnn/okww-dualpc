void exerciseQueueControls(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    auto window=pointerWindow(data);auto w=window.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    P::page("03");QVERIFY(P::go(w,"queue"));
    auto toggle=P::button(w,"queueLibraryToggle");if(toggle)QVERIFY(P::hit(toggle));
    QVERIFY(P::click(w,"queueQuick-DailyTask2"));
    if(toggle)QVERIFY(P::hit(toggle));
    const auto &q=WindowStartupTestAccess::queue(*w);QCOMPARE(q.items().size(),1);
    auto panel=w->findChild<QListWidget*>("queueItems");
    auto dock=w->findChild<QTableWidget*>("dockQueue");
    for(int i=0;i<3;++i){
        const bool useDock=i==1;
        if(useDock){P::page("01");QVERIFY(P::go(w,"home"));if(!dock->isVisible()){QVERIFY(P::go(w,"queue"));continue;}}
        else P::page("03");
        QVERIFY(WindowStartupTestAccess::activeQueueFixture(*w));
        QCOMPARE(q.items().first().status,runtime::TaskQueue::Status::Running);
        QVERIFY(!panel->dragEnabled());
        if(i<2){
            QVERIFY(P::click(w,useDock?"暂停队列":"queuePause"));
            QVERIFY(q.pausePending());QVERIFY(!P::button(w,useDock?"暂停队列":"queuePause")->isEnabled());
            QVERIFY(P::click(w,useDock?"跳过当前":"queueSkip"));
        }else QVERIFY(P::click(w,"queueStop"));
        QVERIFY(WindowStartupTestAccess::settleQueueFixture(*w));
        QCOMPARE(q.items().first().status,runtime::TaskQueue::Status::Skipped);QVERIFY(panel->dragEnabled());
        if(useDock){P::page("03");QVERIFY(P::go(w,"queue"));}
        QVERIFY(P::item(panel,0));
        QVERIFY(P::confirm(w,"queueRequeue",QMessageBox::No));QCOMPARE(q.items().first().status,runtime::TaskQueue::Status::Skipped);
        QVERIFY(P::confirm(w,"queueRequeue",QMessageBox::Yes));QCOMPARE(q.items().first().status,runtime::TaskQueue::Status::Waiting);
        P::record({{"modelOnly","running → pause/skip/stop → skipped → requeued"},{"dock",useDock},{"case",i}});
    }
}
void exerciseQueue(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    auto window=pointerWindow(data);auto w=window.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    P::page("03");QVERIFY(P::go(w,"queue"));
    auto panel=w->findChild<QListWidget*>("queueItems");auto plans=w->findChild<QListWidget*>("queuePlans");
    auto dock=w->findChild<QTableWidget*>("dockQueue");
    auto choices=w->findChild<QComboBox*>("queueTaskChoice");
    const auto &q=WindowStartupTestAccess::queue(*w);
    auto click=[&](QString key){return P::click(w,key);};
    auto toggle=P::button(w,"queueLibraryToggle");if(toggle)QVERIFY(P::hit(toggle));
    const QStringList ids{"FarmEchoTask2","TowerTask","MergeEchoTask","ForgeryTask2","DailyTask2","TacetTask2","WastesTask","MatrixTask"};
    for(const auto &id:ids){
        QVERIFY(click("queueQuick-"+id));QCOMPARE(q.items().last().task,id);QCOMPARE(q.items().size(),ids.indexOf(id)+1);
    }
    if(toggle)QVERIFY(P::hit(toggle));
    QCOMPARE(dock->rowCount(),8);
    QVERIFY(click("queueQuick-MatrixStable"));QCOMPARE(q.items().size(),9);
    QVERIFY(q.items().last().config.value("Run Stable Protocol").toBool());
    QVERIFY(!q.items()[7].config.value("Run Stable Protocol").toBool());
    QVERIFY(click("queueProtocolExpand"));QVERIFY(!q.items().last().config.value("Run Stable Protocol").toBool());
    QVERIFY(click("queueProtocolStable"));QVERIFY(q.items().last().config.value("Run Stable Protocol").toBool());
    QVERIFY(click("queueRemove"));QCOMPARE(q.items().size(),8);
    QVERIFY(P::hit(choices));QTRY_VERIFY_WITH_TIMEOUT(choices->view()->isVisible(),500);
    QTest::keyClick(choices->view(),Qt::Key_Escape);P::flush();
    QVERIFY(P::choose(choices,choices->findData("TowerTask")));QVERIFY(click("queueAdd"));
    QCOMPARE(q.items().size(),9);QCOMPARE(q.items().last().task,QString("TowerTask"));QVERIFY(click("queueRemove"));QCOMPARE(q.items().size(),8);
    auto rowHit=[&](int n,int k){
        panel->scrollToItem(panel->item(n));P::flush();
        auto r=panel->visualItemRect(panel->item(n));
        return P::hit(panel->viewport(),QString("queueItems/%1/").arg(n)+(k==0?"up":k==1?"down":"enabled"),
                      QPoint(r.right()+(k==2?-37:-124+37*k),r.center().y()));
    };
    for(int i=0;i<8;++i){
        QVERIFY(P::item(panel,i));QCOMPARE(q.items()[i].task,ids[i]);
        QVERIFY(rowHit(i,2));QVERIFY(!q.items()[i].enabled);QVERIFY(rowHit(i,2));QVERIFY(q.items()[i].enabled);
        if(i<7){QVERIFY(rowHit(i,1));QCOMPARE(q.items()[i+1].task,ids[i]);QVERIFY(rowHit(i+1,0));QCOMPARE(q.items()[i].task,ids[i]);}
    }
    QVERIFY(P::item(panel,1));
    QVERIFY(click("queueUp"));QCOMPARE(q.items()[0].task,ids[1]);QVERIFY(click("queueDown"));QCOMPARE(q.items()[1].task,ids[1]);
    QCOMPARE(q.items()[1].config["Battle Start Mode"].toString(),QString("recognition"));
    QVERIFY(click("queueRecognize"));QCOMPARE(q.items()[1].config["Battle Start Mode"].toString(),QString("off"));
    QVERIFY(!P::button(w,"queueRecognize")->isChecked()&&!P::button(w,"queueForcedF")->isChecked());
    QVERIFY(click("queueRecognize"));QCOMPARE(q.items()[1].config["Battle Start Mode"].toString(),QString("recognition"));
    QVERIFY(click("queueForcedF"));QCOMPARE(q.items()[1].config["Battle Start Mode"].toString(),QString("forced_f"));
    QVERIFY(click("queueLegacy"));QCOMPARE(q.items()[1].config["Battle Start Mode"].toString(),QString("legacy"));
    QVERIFY(click("queueForcedF"));QVERIFY(P::number(w,"queueRepeat","5"));QCOMPARE(q.items()[1].repeats,5);
    auto pre=w->findChild<QComboBox*>("queuePrerequisite");
    for(int i:{1,2,0,1}){QVERIFY(P::choose(pre,i));QCOMPARE(int(q.items()[1].prerequisite),i);}
    auto previous=q.continueOnFailure();QVERIFY(click("失败后继续下一项"));QCOMPARE(q.continueOnFailure(),!previous);
    QVERIFY(P::modal([&]{return click("queueInspect");},[](QDialog *d){
        auto snapshot=d->findChild<QTableWidget*>("queueSnapshotTable");auto close=d->findChild<QDialogButtonBox*>();
        return snapshot&&snapshot->rowCount()>3&&close&&P::hit(close->button(QDialogButtonBox::Close),"queueInspect/close");
    }));
    QVERIFY(P::confirm(w,"queueStart",QMessageBox::Cancel));QVERIFY(!q.running());QVERIFY(q.activeId().isEmpty());
    QVERIFY(click("queueSavePlan"));QVERIFY(click("queuePlanCancel"));
    for(int i=0;i<3;++i){
        QVERIFY(click("queueSavePlan"));QVERIFY(P::type(w->findChild<QLineEdit*>("queuePlanName"),"QA"+QString::number(i)));
        QVERIFY(click("queuePlanConfirm"));QCOMPARE(plans->count(),i+1);
    }
    QVERIFY(P::item(plans,0));QVERIFY(P::item(panel,1));QVERIFY(P::number(w,"queueRepeat","7"));
    QVERIFY(P::item(plans,1));QCOMPARE(q.items()[1].repeats,5);
    QVERIFY(P::item(plans,0));QCOMPARE(q.items()[1].repeats,7);
    QVERIFY(P::item(panel,1));QVERIFY(P::number(w,"queueRepeat","5"));QVERIFY(P::item(plans,2));
    QVERIFY(P::confirm(w,"删除方案",QMessageBox::No));QCOMPARE(plans->count(),3);
    QVERIFY(P::confirm(w,"删除方案",QMessageBox::Yes));QCOMPARE(plans->count(),2);
    // Deleting a named plan returns to the independent working draft.
    QCOMPARE(plans->currentRow(),-1);
    QCOMPARE(q.items()[1].repeats,5);QCOMPARE(int(q.items()[1].prerequisite),1);
    auto path=data.path()+"/queue.json";QVERIFY(P::picker(w,"导出",path,true));QVERIFY(QFile::exists(path));
    QVERIFY(P::confirm(w,"queueClear",QMessageBox::Yes));QCOMPARE(q.items().size(),0);
    QVERIFY(P::picker(w,"导入",path,false));QCOMPARE(q.items().size(),8);QCOMPARE(q.items()[1].repeats,5);
    QVERIFY(click("定时任务管理"));QVERIFY(!panel->isVisible());QVERIFY(P::go(w,"queue"));
    QVERIFY(!P::button(w,"脚本设置"));
    // Opening a menu targets the row under the pointer, never the previous
    // selection. Dismissing it must not mutate the queue.
    QVERIFY(P::item(panel,0));
    const auto original=q.toJson();
    panel->scrollToItem(panel->item(1));P::flush();
    auto view=panel->viewport();auto p=panel->visualItemRect(panel->item(1)).center();
    QContextMenuEvent event(QContextMenuEvent::Mouse,p,view->mapToGlobal(p));
    QApplication::sendEvent(view,&event);P::flush();
    auto menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
    QVERIFY(menu);QCOMPARE(menu->objectName(),QString("queueItemMenu"));QCOMPARE(panel->currentRow(),1);
    QVERIFY(menu->findChild<QAction*>("queueToggle"));
    QVERIFY(menu->findChild<QAction*>("queueRemove"));
    QTest::keyClick(menu,Qt::Key_Escape);P::flush();QCOMPARE(q.toJson(),original);
    QVERIFY(P::go(w,"home"));P::page("01");
    if(dock->isVisible()){
        QVERIFY(click("任务队列"));QVERIFY(panel->isVisible());QVERIFY(P::go(w,"home"));
        QVERIFY(click("dockToggle"));QVERIFY(!dock->isVisible());QVERIFY(click("dockToggle"));QVERIFY(dock->isVisible());
        auto dockHit=[&](int i,int k){
            auto cell=dock->item(i,k<0?0:5);dock->scrollToItem(cell);P::flush();const auto r=dock->visualItemRect(cell);
            return P::hit(dock->viewport(),QString("dockQueue/%1").arg(i)+(k<0?"":k?"/down":"/up"),k<0?r.center():QPoint(r.right()-52+32*k,r.center().y()));
        };
        for(int i=0;i<8;++i){
            QVERIFY(dockHit(i,-1));QCOMPARE(dock->currentRow(),i);
            if(i<7){
                QVERIFY(dockHit(i,1));QCOMPARE(q.items()[i+1].task,ids[i]);QCOMPARE(dock->currentRow(),i+1);
                QVERIFY(dockHit(i+1,0));QCOMPARE(q.items()[i].task,ids[i]);
            }
        }
        QVERIFY(P::confirm(w,"开始队列",QMessageBox::Cancel));QVERIFY(!q.running());QVERIFY(q.activeId().isEmpty());
        QVERIFY(P::confirm(w,"清空等待",QMessageBox::Cancel));QCOMPARE(q.items().size(),8);
        QVERIFY(P::confirm(w,"清空等待",QMessageBox::Yes));QCOMPARE(q.items().size(),0);QCOMPARE(dock->rowCount(),0);
        QVERIFY(click("添加任务"));QVERIFY(panel->isVisible());
    }
    window.reset();auto other=pointerWindow(data);w=other.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    P::page("03");QVERIFY(P::go(w,"queue"));plans=w->findChild<QListWidget*>("queuePlans");QCOMPARE(plans->count(),2);
    QVERIFY(P::item(plans,0));const auto &saved=WindowStartupTestAccess::queue(*w);
    QCOMPARE(saved.items().size(),8);QCOMPARE(saved.items()[1].repeats,5);QCOMPARE(int(saved.items()[1].prerequisite),1);
    QCOMPARE(saved.items()[1].config["Battle Start Mode"].toString(),QString("forced_f"));
    P::record({{"queue","8 tasks, 2 plans, repeat, precondition, mode, JSON round trip and reopen confirmed"}});
}

void exerciseEndgameControls(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    auto seed=profile(data);QStringList cast;
    for(auto value:seed.catalog()["characters"].toArray())cast<<value.toObject()["name"].toString();
    const auto trio=cast.mid(0,3).join(',');seed.set("TowerTask","Echo Tower Team",trio);
    auto window=pointerWindow(data);auto w=window.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    P::page("04");QVERIFY(P::go(w,"endgame"));
    auto click=[&](QString id){return P::click(w,id);};
    auto wait=[&]{bool ok=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},8000);P::flush();return ok;};
    auto mode=w->findChild<QListWidget*>("endgameModes");
    auto team=w->findChild<QListWidget*>("endgameTeamSlots");
    auto tabs=w->findChild<QTabBar*>("endgameConfigTabs");
    auto combo=[&](QString id){return P::visible<QComboBox>(w,id);};
    QVERIFY(click("高难"));QVERIFY(P::item(mode,0));QCOMPARE(P::payload(team),trio);
    QVERIFY(P::item(team,0));QTest::keyClick(team,Qt::Key_Right,Qt::AltModifier);P::flush();QCOMPARE(team->currentRow(),1);
    QVERIFY(P::payload(team)!=trio);QTest::keyClick(team,Qt::Key_Left,Qt::AltModifier);P::flush();QCOMPARE(P::payload(team),trio);
    QVERIFY(click("endgameDiscard"));QVERIFY(P::answer(w,"endgameSavePreset","First"));
    QVERIFY(P::item(team,1));QTest::keyClick(team,Qt::Key_Right,Qt::AltModifier);P::flush();QVERIFY(P::answer(w,"endgameSavePreset","Second"));
    auto presets=combo("endgamePresets");QVERIFY(presets);QCOMPARE(presets->count(),2);
    QVERIFY(P::choose(presets,0));QVERIFY(click("endgameApplyPreset"));QCOMPARE(P::payload(team),trio);
    QVERIFY(click("endgameSaveTeam"));QVERIFY(wait());QCOMPARE(profile(data).value("TowerTask","Echo Tower Team").toString(),trio);
    QVERIFY(P::confirm(w,"endgameDeletePreset",QMessageBox::Yes));QCOMPARE(presets->count(),1);
    for(int i=7;i>=0;--i){
        auto b=P::button(w,"rosterAffinity"+QString::number(i));QVERIFY(P::hit(b));QVERIFY(b->isChecked());
    }
    auto roles=combo("rosterRole");QVERIFY(roles);for(int i=roles->count()-1;i>=0;--i)QVERIFY(P::choose(roles,i));
    auto search=P::visible<QLineEdit>(w,"endgameCharacterSearch");QVERIFY(P::type(search,"zzzzzz"));
    QVERIFY(!P::button(w,"endgameCharacter0"));QVERIFY(P::type(search,""));QVERIFY(P::button(w,"endgameCharacter0"));
    QVERIFY(P::choose(combo("endgameSort"),1));QVERIFY(P::choose(combo("endgameSort"),0));
    QVERIFY(P::button(w,"endgameInheritMode")->isChecked());
    QVERIFY(click("endgameOffMode"));QVERIFY(wait());
    QCOMPARE(profile(data).value("TowerTask","Battle Start Mode").toString(),QString("off"));
    QVERIFY(!P::button(w,"endgameRecognitionMode")->isChecked()&&!P::button(w,"endgameForcedMode")->isChecked());
    QVERIFY(!P::button(w,"endgameStart")->isEnabled()&&!P::button(w,"endgameEnqueue")->isEnabled());
    for(auto key:QStringList{"endgameRecognitionMode","endgameForcedMode","endgameRestoreLegacy"}){
        QVERIFY(click(key));QVERIFY(wait());
        QCOMPARE(profile(data).value("TowerTask","Battle Start Mode").toString(),key=="endgameRecognitionMode"?QString("recognition"):
                   key=="endgameForcedMode"?QString("forced_f"):QString("legacy"));
    }
    QVERIFY(P::tab(tabs,2));
    for(auto key:QStringList{"Start with F","Auto Combat","Auto Close Abyss Character Intro"}){
        const auto before=profile(data).value("TowerTask",key);
        QVERIFY(click("field-"+key));QVERIFY(wait());QVERIFY(profile(data).value("TowerTask",key)!=before);
    }
    QVERIFY(P::tab(tabs,0));
    for(const auto key:QStringList{"F Start Delay","F Grace Timeout","Retry Count"}){
        auto slider=P::visible<QSlider>(w,"field-"+key+"-slider");QVERIFY(slider);
        auto before=profile(data).value("TowerTask",key);
        auto p=QPoint(slider->width()*(slider->value()>slider->maximum()/2?1:3)/4,slider->height()/2);
        QVERIFY(P::hit(slider,{},p));QVERIFY(wait());QTRY_VERIFY_WITH_TIMEOUT(profile(data).value("TowerTask",key)!=before,3000);
        auto n=key=="F Grace Timeout"?QString("7"):QString("2");
        QVERIFY(P::number(w,"field-"+key,n));QVERIFY(wait());
        QTRY_COMPARE_WITH_TIMEOUT(profile(data).value("TowerTask",key).toDouble(),n.toDouble(),4000);
    }
    P::page("05");QVERIFY(click("refineTower"));QVERIFY(wait());QVERIFY(combo("towerPart"));
    QVERIFY(P::choose(combo("towerPart"),1));QVERIFY(P::choose(combo("towerPart"),0));
    P::page("06");QVERIFY(P::item(mode,1));auto zone=combo("field-Target Zone");QVERIFY(zone);
    auto old=profile(data).value("WastesTask","Target Zone");QVERIFY(P::choose(zone,(zone->currentIndex()+1)%zone->count()));
    QVERIFY(wait());QVERIFY(profile(data).value("WastesTask","Target Zone")!=old);
    P::page("07");QVERIFY(P::item(mode,2));QVERIFY(click("matrixProtocolStable"));QVERIFY(wait());
    QVERIFY(combo("matrixProtocol"));QCOMPARE(combo("matrixProtocol")->currentIndex(),1);
    QCOMPARE(profile(data).value("MatrixTask","Run Stable Protocol").toBool(),true);
    P::page("04");QVERIFY(P::item(mode,0));QVERIFY(P::boundary(w,"endgameStart","task/TowerTask"));QVERIFY(click("endgameEnqueue"));
    QCOMPARE(WindowStartupTestAccess::queue(*w).items().size(),1);QVERIFY(P::go(w,"endgame"));
    QVERIFY(P::tab(tabs,1));QVERIFY(click("打开跑轴复盘"));QVERIFY(!tabs->isVisible());QVERIFY(P::go(w,"endgame"));
    QVERIFY(P::tab(tabs,1));QVERIFY(click("队伍与工坊"));QVERIFY(!tabs->isVisible());QVERIFY(P::go(w,"endgame"));QVERIFY(P::tab(tabs,0));
    if(P::button(w,"splitTower")->isChecked()){QVERIFY(click("splitTower"));QVERIFY(wait());}
    // The duplicate tower-only rail used to push the whole sidebar to the right.
    QVERIFY(!P::button(w,"towerRail-endgame"));
    const auto before=P::button(w,"日常")->mapTo(w,QPoint());
    QVERIFY(click("日常"));QCOMPARE(P::button(w,"日常")->mapTo(w,QPoint()),before);
    QVERIFY(click("高难"));QCOMPARE(P::button(w,"日常")->mapTo(w,QPoint()),before);
    QVERIFY(click("全部"));QVERIFY(!mode->isVisible());
}

void exerciseGuideDetails(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    profile(data).set("FarmEchoTask2","Teleport to Boss","Boss Challenge");
    auto window=pointerWindow(data);auto w=window.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    P::page("08");QVERIFY(P::go(w,"endgame"));QVERIFY(P::click(w,"日常")&&P::click(w,"daily-FarmEchoTask2"));
    QVERIFY(P::click(w,"日常"));QVERIFY(P::button(w,"日常")->isChecked());
    QVERIFY(P::click(w,"高难"));QVERIFY(!P::visible<QSpinBox>(w,"f2TargetRow"));
    QVERIFY(P::click(w,"日常")&&P::click(w,"daily-FarmEchoTask2"));QVERIFY(P::click(w,"全部"));QVERIFY(!P::visible<QSpinBox>(w,"f2TargetRow"));
    QVERIFY(P::go(w,"endgame"));QVERIFY(P::click(w,"日常")&&P::click(w,"daily-FarmEchoTask2"));
    auto wait=[&]{bool ok=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},8000);P::flush();return ok;};
    auto value=[&](const QString &key){return profile(data).value("FarmEchoTask2",key);};
    auto path=data.path()+"/guide.json";writeJson(path,{{"schema",1},{"boss",QJsonArray{"A","B","C","D"}}});
    const auto old=value("Which Boss Challenge to Teleport");
    QVERIFY(P::picker(w,"更新图鉴",path,false,QMessageBox::Yes));QCOMPARE(value("Which Boss Challenge to Teleport"),old);
    QVERIFY(readJson(data.path()+"/native-ui.json")["f2_guide"].toObject()["boss"].toArray().size()==4);
    QVERIFY(P::confirm(w,"同步可见 F2 顺位",QMessageBox::Ok));
    for(const auto key:QStringList{"Boss","Boss Level","Teleport to Boss"}){
        auto before=value(key);auto combo=P::visible<QComboBox>(w,"field-"+key);QVERIFY(combo);QVERIFY(combo->count()>1);
        QVERIFY(P::choose(combo,(combo->currentIndex()+1)%combo->count()));QVERIFY(wait());QVERIFY(value(key)!=before);
    }
    QVERIFY(P::number(w,"field-Combat Wait Time","3"));QVERIFY(wait());QCOMPARE(value("Combat Wait Time").toInt(),3);
    QVERIFY(P::click(w,"field-Advanced Skill Material Mode"));QVERIFY(wait());QVERIFY(value("Advanced Skill Material Mode").toBool());
    QVERIFY(!w->findChild<QTabBar*>("dailyConfigTabs"));
    for(auto key:QStringList{"Echo Pickup Method","Use Liberation","Switch to Healer before and after Combat","Exit After Task"}){
        auto before=value(key);
        if(auto combo=P::visible<QComboBox>(w,"field-"+key)){QVERIFY(P::choose(combo,(combo->currentIndex()+1)%combo->count()));}
        else if(auto button=P::button(w,"field-"+key)){QVERIFY(P::hit(button));}
        else continue;
        QVERIFY(wait());QVERIFY(value(key)!=before);
    }
    QVERIFY(P::boundary(w,"dailyStart","task/FarmEchoTask2"));QVERIFY(P::go(w,"teamHub"));QVERIFY(!P::visible<QSpinBox>(w,"f2TargetRow"));
}
