void exerciseDailyStrategy(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    auto window=pointerWindow(data);auto w=window.get();
    P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    P::page("17");QVERIFY(P::go(w,"endgame"));QVERIFY(P::click(w,"日常"));
    QVERIFY(P::button(w,"daily-DailyTask2")->isChecked());
    auto task=[&]{return profile(data).group("DailyTask2");};
    auto val=[&](const QString &key){return profile(data).value("DailyTask2",key);};
    const auto before=task();
    auto spin=[&](QString key){return w->findChild<QSpinBox*>(key);};
    auto click=[&](QString key){return P::click(w,key);};
    auto combo=[&](QString key){return w->findChild<QComboBox*>(key);};
    auto check=[&](QString key){auto b=P::button(w,key);return b&&b->isChecked();};
    const auto extras=QStringLiteral("Additional Tasks to Run After Daily Task");
    const auto cap=QStringLiteral("Daily Stamina Cube Limit");
    QVERIFY(!w->findChild<QTabBar*>("dailyConfigTabs"));
    QVERIFY(!w->findChild<QWidget*>("dailySide"));
    auto area=P::visible<QScrollArea>(w,"dailyStrategyArea");QVERIFY(area&&area->widget());
    QStringList expected;
    for(const auto &task:profile(data).catalog()["tasks"].toArray()){
        const auto entry=task.toObject();
        if(entry["id"]!="DailyTask2")continue;
        for(const auto &field:entry["fields"].toArray()){
            const auto row=field.toObject();
            if(row["visible"].toBool(true))expected<<row["key"].toString();
        }
    }
    QStringList actual;
    auto rows=area->widget()->layout();QVERIFY(rows);
    for(int i=0;i<rows->count();++i)if(auto control=rows->itemAt(i)->widget())
        if(control->isVisible()&&control->property("dailyField").isValid())actual<<control->property("dailyField").toString();
    QCOMPARE(actual,expected);
    auto dailyRoutes=P::visible<QWidget>(w,"dailyRoutes");QVERIFY(dailyRoutes);
    const auto beforeOrder=dailyRoutes->property("routeOrder").toStringList();
    QCOMPARE(beforeOrder.size(),14);
    auto first=P::button(w,"daily-"+beforeOrder[0]);auto second=P::button(w,"daily-"+beforeOrder[1]);
    QVERIFY(first&&second&&!first->icon().isNull());
    const auto from=second->mapTo(w,second->rect().center());
    const auto to=first->mapTo(w,QPoint(first->width()/2,3));
    QTest::mousePress(w->windowHandle(),Qt::LeftButton,Qt::NoModifier,from);
    QTest::mouseMove(w->windowHandle(),to);
    QTest::mouseRelease(w->windowHandle(),Qt::LeftButton,Qt::NoModifier,to);
    P::flush();
    auto afterOrder=beforeOrder;afterOrder.move(1,0);
    QCOMPARE(dailyRoutes->property("routeOrder").toStringList(),afterOrder);
    QCOMPARE(readJson(data.path()+"/native-ui.json")["daily_route_order"].toArray(),QJsonArray::fromStringList(afterOrder));
    QVERIFY(check("daily-DailyTask2"));
    QVERIFY(!spin("dailyCubeCap")->isEnabled());QVERIFY(P::button(w,"dailyUseCubes"));
    QVERIFY(!P::button(w,"dailyApply")->isEnabled());
    QVERIFY(click("dailyPriority1"));QVERIFY(click("dailyPriority0"));QVERIFY(click("dailyPriority1"));
    QVERIFY(click("dailyReward1"));QVERIFY(click("dailyReward0"));QVERIFY(click("dailyReward1"));
    for(const auto &id:QStringList{"dailyTacetF2","dailyForgeryF2","dailyTacetCount","dailyForgeryCount","dailySimulationCount","dailyRetry"}){
        int old=spin(id)->value();
        if(id.endsWith("F2")){
            auto control=P::visible<QSlider>(w,id+"Slider");QVERIFY(control);
            QCOMPARE(control->minimum(),1);QCOMPARE(control->maximum(),30);
            control->setValue(30);QCOMPARE(spin(id)->value(),30);
            control->setValue(old);QCOMPARE(spin(id)->value(),old);
        }else{
            QVERIFY(click(id+"Plus"));QCOMPARE(spin(id)->value(),old+1);
            QVERIFY(click(id+"Minus"));QCOMPARE(spin(id)->value(),old);
        }
        QVERIFY(P::number(w,id,QString::number(old+3)));QCOMPARE(spin(id)->value(),old+3);
    }
    QVERIFY(P::choose(combo("dailyMaterial"),1));
    QVERIFY(click("dailyUseCubes"));
    QVERIFY(spin("dailyCubeCap")->isEnabled());QVERIFY(!P::button(w,"dailyCubeCapPlus")->isEnabled());
    QVERIFY(click("dailyCubeCapMinus"));QCOMPARE(spin("dailyCubeCap")->value(),3);
    QVERIFY(click("dailyCubeCapPlus"));QCOMPARE(spin("dailyCubeCap")->value(),4);
    QVERIFY(P::number(w,"dailyCubeCap","2"));
    QVERIFY(click("dailyNest"));QVERIFY(click("dailyExitError"));QVERIFY(click("dailyExitAfter"));
    for(int i=0;i<5;++i)QVERIFY(click("dailyExtra"+QString::number(i)));
    QVERIFY(!P::button(w,"dailyEnqueue")->isEnabled());QVERIFY(!P::button(w,"dailyStart")->isEnabled());
    QCOMPARE(task(),before);P::record({{"guard","unchanged until apply"}});
    QVERIFY(P::answer(w,"dailyPresetStore","Daily QA"));
    QCOMPARE(combo("dailyPresets")->currentText(),QString("Daily QA"));
    QVERIFY(click("dailyRestore"));QVERIFY(check("dailyPriority0"));QVERIFY(!check("dailyUseCubes"));
    QVERIFY(P::choose(combo("dailyPresets"),1));QVERIFY(check("dailyPriority1"));QVERIFY(check("dailyUseCubes"));
    QVERIFY(click("daily-TacetTask2"));QVERIFY(click("daily-DailyTask2"));
    QVERIFY(check("dailyPriority1"));QVERIFY(check("dailyUseCubes"));
    QVERIFY(click("dailyApply"));
    QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::fieldsSaved(*w),15000);
    QCOMPARE(val("Reward Claim Mode").toString(),QString("Single"));
    QCOMPARE(val("Run Tacet or Forgery First").toString(),QString("Forgery First"));
    QCOMPARE(val("Material Selection").toString(),QString("Weapon EXP"));
    QCOMPARE(val("Which Tacet Suppression to Farm").toInt(),4);
    QCOMPARE(val("Which Forgery Challenge to Farm").toInt(),4);
    QCOMPARE(val("Tacet Suppression Count").toInt(),3);
    QCOMPARE(val("Forgery Challenge Count").toInt(),3);
    QCOMPARE(val("Simulation Challenge Count").toInt(),3);
    QCOMPARE(val("Task Retry").toInt(),8);
    QCOMPARE(val("Farm Nightmare Nest for Daily Echo").toBool(),false);
    QCOMPARE(val("Use Stamina Cubes for Daily").toBool(),true);
    QCOMPARE(val(cap).toInt(),2);
    QCOMPARE(val(extras).toArray().size(),4);QVERIFY(!val(extras).toArray().contains("Check Weekly Garden"));
    QCOMPARE(val("Exit with Error").toBool(),false);QCOMPARE(val("Exit After Task").toBool(),true);
    P::record({{"commit","DailyTask2"},{"fields",15},{"readback",true}});

    P::snapshot(w,"daily-applied");
    QVERIFY(P::confirm(w,"dailyPresetDelete",QMessageBox::Yes));QCOMPARE(combo("dailyPresets")->count(),1);
    QVERIFY(click("dailyEnqueue"));QCOMPARE(WindowStartupTestAccess::queue(*w).items().size(),1);
    const auto snapshot=WindowStartupTestAccess::queue(*w).items().first().config;
    QCOMPARE(snapshot[cap].toInt(),2);QCOMPARE(snapshot[extras].toArray().size(),4);
    window.reset();P::flush();window=pointerWindow(data);w=window.get();
    P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    QVERIFY(P::go(w,"endgame"));QVERIFY(click("日常"));QVERIFY(check("dailyPriority1"));
    QVERIFY(check("dailyUseCubes"));
    auto reopenedRoutes=P::visible<QWidget>(w,"dailyRoutes");QVERIFY(reopenedRoutes);
    QCOMPARE(reopenedRoutes->property("routeOrder").toStringList(),afterOrder);
    QCOMPARE(spin("dailyCubeCap")->value(),2);QCOMPARE(combo("dailyMaterial")->currentIndex(),1);
    QVERIFY(check("dailyExitAfter"));QVERIFY(!check("dailyExitError"));QVERIFY(check("dailyExtra4"));
    QVERIFY(click("dailyMultiAccount"));
    auto account=P::button(w,"daily-MultiAccountDailyTask");
    QVERIFY(account&&account->isChecked());
    QVERIFY(P::visible<QWidget>(w,"restoredDailyEditor"));
    P::record({{"reopened","DailyTask2"},{"queueSnapshot",true},{"multiAccountRoute",true}});
}
void exerciseGuides(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    profile(data).set("FarmEchoTask2","Teleport to Boss","Boss Challenge");
    auto window=pointerWindow(data);auto w=window.get();
    P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    P::page("08");QVERIFY(P::go(w,"endgame"));QVERIFY(P::click(w,"日常")&&P::click(w,"daily-FarmEchoTask2"));
    auto target=w->findChild<QSpinBox*>("f2TargetRow");
    QVERIFY(!w->findChild<QTabBar*>("dailyConfigTabs"));
    auto wait=[&]{
        const bool ok=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},5000);P::flush();return ok;
    };
    const QStringList taskName{"FarmEchoTask2","TacetTask2","ForgeryTask2"};
    const QStringList fieldName{"Which Boss Challenge to Teleport","Which Tacet Suppression to Farm","Which Forgery Challenge to Farm"};
    const QStringList countName{"Repeat Farm Count","Tacet Suppression Count","Forgery Challenge Count"};
    for(int i=0;i<3;++i){
        P::page(QString("%1").arg(i+8,2,10,QChar('0')));
        const auto id=taskName[i],field=fieldName[i];
        QVERIFY(P::click(w,"daily-"+id));QVERIFY(target&&target->isVisible());
        auto slider=P::visible<QSlider>(w,"f2TargetSlider");QVERIFY(slider);
        QCOMPARE(slider->minimum(),1);QCOMPARE(slider->maximum(),30);
        for(int n:{30,1,8+i}){
            slider->setValue(n);QCOMPARE(target->value(),n);
            QVERIFY(!P::button(w,"dailyEnqueue")->isEnabled());
            QVERIFY(P::click(w,"applyF2Target"));QVERIFY(wait());
            QCOMPARE(profile(data).value(id,field).toInt(),n);
        }
        QCOMPARE(profile(data).value(id,field).toInt(),8+i);
        if(i==0)QCOMPARE(profile(data).value(id,"Boss").toString(),QString("Other"));
        QVERIFY(P::number(w,"f2TargetRow",QString::number(11+i)));QVERIFY(!P::button(w,"dailyStart")->isEnabled());
        QVERIFY(P::click(w,"applyF2Target"));QVERIFY(wait());QCOMPARE(profile(data).value(id,field).toInt(),11+i);
        QVERIFY(P::click(w,"dailyAlternate"));QVERIFY(wait());QVERIFY(P::button(w,"dailyAlternate")->isChecked());
        QVERIFY(P::click(w,"dailyPrimary"));QVERIFY(wait());QVERIFY(P::button(w,"dailyPrimary")->isChecked());
        QVERIFY(P::number(w,"field-"+countName[i],"6"));QVERIFY(wait());
        QCOMPARE(profile(data).value(id,countName[i]).toInt(),6);
        auto guide=P::visible<QScrollArea>(w,"guideArea");QVERIFY(guide);
        QVERIFY(guide->isAncestorOf(target));QVERIFY(guide->isAncestorOf(P::button(w,"dailyPrimary")));
        QVERIFY(guide->isAncestorOf(P::visible<QSpinBox>(w,"field-"+countName[i])));
        P::record({{"savedGuide",id},{"row",11+i},{"quota",6}});
    }
    P::page("11");QVERIFY(P::click(w,"daily-MergeEchoTask"));
    auto editor=w->findChild<QPlainTextEdit*>("echoReviewInput");
    auto list=w->findChild<QTreeWidget*>("echoReviewList");
    auto filter=w->findChild<QComboBox*>("echoReviewFilter");
    QVERIFY(P::hit(editor));QInputMethodEvent ev;ev.setCommitString("生命值\n防御力\n暴击率\n冷凝伤害");
    QApplication::sendEvent(editor,&ev);P::flush();QCOMPARE(list->topLevelItemCount(),4);
    for(int i=0;i<4;++i){
        list->scrollToItem(list->topLevelItem(i),QAbstractItemView::EnsureVisible);P::flush();
        const auto r=list->visualItemRect(list->topLevelItem(i));
        QVERIFY(P::hit(list->viewport(),"echoReviewList/"+QString::number(i),r.center()));
        QCOMPARE(editor->textCursor().blockNumber(),i);
    }
    QVERIFY(P::choose(filter,2));QCOMPARE(list->topLevelItemCount(),2);
    QVERIFY(P::click(w,"生命类候选"));QCOMPARE(list->topLevelItemCount(),1);
    QVERIFY(P::click(w,"防御类候选"));QCOMPARE(list->topLevelItemCount(),0);
    QVERIFY(P::confirm(w,"查看行号",QMessageBox::Ok));
    QVERIFY(P::number(w,"discardedCount","342"));
    QStringList values;for(auto lb:w->findChildren<QLabel*>("statNumber"))if(lb->isVisible())values<<lb->text();
    QVERIFY(values.contains("3 批")&&values.contains("60 组")&&values.contains("42 件"));
    QVERIFY(P::confirm(w,"dailyEnqueue",QMessageBox::Cancel));
    QVERIFY(P::confirm(w,"dailyStart",QMessageBox::Cancel));
    QVERIFY(WindowStartupTestAccess::queue(*w).items().isEmpty());
    P::record({{"guard","merge confirm cancel; no game, no enqueue"}});
}

void exerciseGuidePresets(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    profile(data).set("FarmEchoTask2","Teleport to Boss","Boss Challenge");
    const QStringList names{"FarmEchoTask2","TacetTask2","ForgeryTask2","MergeEchoTask"};
    const QStringList rows{"Which Boss Challenge to Teleport","Which Tacet Suppression to Farm","Which Forgery Challenge to Farm"};
    const QStringList counts{"Repeat Farm Count","Tacet Suppression Count","Forgery Challenge Count"};
    for(int phase:{0,1}){
        auto window=pointerWindow(data);auto w=window.get();P::open(w);
        QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
        auto wait=[&]{const bool done=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},10000);P::flush();return done;};
        auto enter=[&](){return P::go(w,"endgame")&&P::click(w,"日常")&&P::click(w,"daily-FarmEchoTask2");};
        P::page("08");QVERIFY(enter());
        for(int n=0;n<4;++n){
            auto id=names[n];P::page(QString("%1").arg(n+8,2,10,QChar('0')));QVERIFY(P::click(w,"daily-"+id));
            auto list=w->findChild<QComboBox*>("guidePresetList");QVERIFY(list&&list->isVisible());QCOMPARE(list->count(),phase);
            if(!phase){
                QVERIFY(!P::button(w,"guidePresetApply")->isEnabled());QVERIFY(!P::button(w,"guidePresetDelete")->isEnabled());
                if(n<3){
                    P::visible<QSlider>(w,"f2TargetSlider")->setValue(2);QVERIFY(P::click(w,"guidePresetSave"));QCOMPARE(list->count(),0);
                    QVERIFY(P::click(w,"applyF2Target"));QVERIFY(wait());
                    QVERIFY(P::number(w,"field-"+counts[n],QString::number(3+n)));QVERIFY(wait());
                }else{
                    QVERIFY(P::click(w,"生命类候选"));QVERIFY(P::number(w,"discardedCount","246"));
                }
                QVERIFY(P::answer(w,"guidePresetSave","QA"));QCOMPARE(list->count(),1);
                if(n<3){
                    P::visible<QSlider>(w,"f2TargetSlider")->setValue(1);
                    QVERIFY(P::click(w,"applyF2Target"));QVERIFY(wait());
                    QVERIFY(P::number(w,"field-"+counts[n],"11"));QVERIFY(wait());
                    QCOMPARE(profile(data).value(id,rows[n]).toInt(),1);
                }
                continue;
            }
            QCOMPARE(list->itemText(0),QString("QA"));QVERIFY(P::choose(list,0));
            QVERIFY(P::confirm(w,"guidePresetApply",QMessageBox::No));
            if(n<3)QCOMPARE(profile(data).value(id,counts[n]).toInt(),11);
            else QVERIFY(P::button(w,"生命类候选")->isChecked());
            QVERIFY(P::confirm(w,"guidePresetApply",QMessageBox::Yes));QVERIFY(wait());
            if(n<3){
                QCOMPARE(profile(data).value(id,rows[n]).toInt(),2);QCOMPARE(profile(data).value(id,counts[n]).toInt(),3+n);
                QCOMPARE(P::visible<QSpinBox>(w,"f2TargetRow")->value(),2);
            }else{
                QVERIFY(!P::button(w,"生命类候选")->isChecked());QVERIFY(P::button(w,"防御类候选")->isChecked());
                QCOMPARE(P::visible<QSpinBox>(w,"discardedCount")->value(),0);
            }
            QVERIFY(P::confirm(w,"guidePresetDelete",QMessageBox::No));QCOMPARE(list->count(),1);
            QVERIFY(P::confirm(w,"guidePresetDelete",QMessageBox::Yes));QCOMPARE(list->count(),0);
            if(n<3){
                QVERIFY(P::boundary(w,"dailyStart","task/"+id));
                QVERIFY(P::click(w,"dailyEnqueue"));auto &q=WindowStartupTestAccess::queue(*w);
                QCOMPARE(q.items().last().task,id);QCOMPARE(q.items().last().config[rows[n]].toInt(),2);
                QCOMPARE(q.items().last().config[counts[n]].toInt(),3+n);QVERIFY(enter());
            }
            P::record({{"preset",id},{"verified","isolated save/reopen/load/delete; no gameplay"}});
        }
        // The same name must be isolated for revived routes; capture lists
        // and fractional settings, but never copy an account record.
        for(const auto &id:QStringList{"SimulationTask2","NightmareNestTask","EnhanceEchoTask","ChangeEchoTask","GardenTask","MultiAccountDailyTask","CultivationTask"}){
            QVERIFY(P::click(w,"daily-"+id));
            auto list=P::visible<QComboBox>(w,"guidePresetList");QVERIFY(list);
            QCOMPARE(list->count(),phase);
            if(!phase){
                QVERIFY(P::answer(w,"guidePresetSave","QA"));QCOMPARE(list->count(),1);
                const auto saved=readJson(data.path()+"/native-ui.json")["dungeon_presets"].toObject()[id].toArray();
                QCOMPARE(saved.size(),1);const auto values=saved.at(0).toObject()["values"].toObject();
                QVERIFY(!values.isEmpty()&&!values.contains("Account Profiles"));
                if(id=="NightmareNestTask")QVERIFY(values["Which to Farm"].isArray());
                if(id=="EnhanceEchoTask")QCOMPARE(values["双爆总计>="].toDouble(),13.8);
                if(id=="SimulationTask2"){QVERIFY(P::number(w,"field-Simulation Challenge Count","7"));QVERIFY(wait());}
            }else{
                QCOMPARE(list->currentText(),QString("QA"));
                QVERIFY(P::confirm(w,"guidePresetApply",QMessageBox::Yes));QVERIFY(wait());
                if(id=="SimulationTask2")QCOMPARE(profile(data).value(id,"Simulation Challenge Count").toInt(),0);
                QVERIFY(P::confirm(w,"guidePresetDelete",QMessageBox::Yes));QCOMPARE(list->count(),0);
            }
        }
        for(const auto &id:QStringList{"GalGameTask","RahaiBlocksTask"}){
            QVERIFY(P::click(w,"daily-"+id));
            auto save=P::button(w,"guidePresetSave");QVERIFY(save&&!save->isEnabled());
        }
    }
}
