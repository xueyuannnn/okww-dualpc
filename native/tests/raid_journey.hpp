// Real top-level Windows pointer/wheel events, isolated stores, no backend I/O.
void exerciseRaidModes(){
    using P=NativeClickScope;P fixture;
    QTemporaryDir temporary(QDir::tempPath()+"/okww-modes-XXXXXX");QVERIFY(temporary.isValid());
    const auto reopen=qEnvironmentVariable("OKWW_QA_REOPEN_MODES");
    const bool second=!reopen.isEmpty();const auto path=second?reopen:temporary.path();
    if(second){
        QVERIFY(QFileInfo(path).dir().canonicalPath()==QDir(QDir::tempPath()).canonicalPath());
        QVERIFY(QRegularExpression("^okww-modes-[a-zA-Z0-9]{6}$").match(QFileInfo(path).fileName()).hasMatch());
        QVERIFY(QFileInfo(path+"/qa-only.txt").isFile());
    }else{
        QFile marker(path+"/qa-only.txt");QVERIFY(marker.open(QIODevice::WriteOnly));marker.write("Offline Qt only\n");marker.close();
        QTemporaryDir legacy;QVERIFY(legacy.isValid());QDir().mkpath(legacy.path()+"/configs-dualpc");
        const auto file=legacy.path()+"/configs-dualpc/TowerTask.json";
        writeJson(file,{{"Auto Combat",false},{"Start with F",true}});
        QCOMPARE(profile(legacy).value("TowerTask","Battle Start Mode").toString(),QString("legacy"));
        QVERIFY(!readJson(file).contains("Battle Start Mode"));QVERIFY(!profile(legacy).value("TowerTask","Auto Combat").toBool());
    }
    auto window=pointerWindow(path);auto w=window.get();P::open(w);
    QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);QVERIFY(P::go(w,"endgame"));
    auto list=w->findChild<QListWidget*>("endgameModes");
    auto saved=[&](const QString &id){return runtime::Profile(path+"/configs-dualpc",root+"/native/resources/catalog.json").value(id,"Battle Start Mode").toString();};
    auto wait=[&]{auto done=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},5000);P::flush();return done;};
    auto check=[&](const QString &id,const QString &mode){
        auto autoBattle=P::button(w,"endgameRecognitionMode"),forced=P::button(w,"endgameForcedMode");
        auto run=P::button(w,"endgameStart"),add=P::button(w,"endgameEnqueue");
        auto inherit=P::button(w,"endgameInheritMode"),off=P::button(w,"endgameOffMode");
        if(!autoBattle||!forced||!run||!add||!inherit||!off)return false;
        P::record({{"checkMode",id},{"mode",saved(id)},{"auto",autoBattle->isChecked()},{"forced",forced->isChecked()},
                   {"run",run->isEnabled()},{"queue",add->isEnabled()},{"newProcess",second}});
        return saved(id)==mode&&autoBattle->isChecked()==(mode=="recognition")&&forced->isChecked()==(mode=="forced_f")&&
            inherit->isChecked()==(mode=="inherit")&&off->isChecked()==(mode=="off")&&
            run->isEnabled()==(mode!="off")&&add->isEnabled()==(mode!="off");
    };
    QStringList ids{"TowerTask","WastesTask","MatrixTask"},expected{"off","forced_f","recognition"};
    for(int i=0;i<3;++i){
        QVERIFY(P::item(list,i));const auto id=ids[i];QVERIFY(check(id,second?expected[i]:"inherit"));
        if(second)continue;
        QVERIFY(P::click(w,"endgameRecognitionMode"));QVERIFY(wait());QVERIFY(check(id,"recognition"));
        QVERIFY(P::click(w,"endgameRecognitionMode"));QVERIFY(wait());QVERIFY(check(id,"off"));
        if(i==0){P::snapshot(w,"battle-off");continue;}
        QVERIFY(P::click(w,"endgameForcedMode"));QVERIFY(wait());QVERIFY(check(id,"forced_f"));
        if(i==1)continue;
        QVERIFY(P::click(w,"endgameForcedMode"));QVERIFY(wait());QVERIFY(check(id,"off"));
        QVERIFY(P::click(w,"endgameForcedMode"));QVERIFY(wait());QVERIFY(check(id,"forced_f"));
        QVERIFY(P::click(w,"endgameRecognitionMode"));QVERIFY(wait());QVERIFY(check(id,"recognition"));
        P::snapshot(w,"battle-auto");
    }
    QVERIFY(P::go(w,"home"));
    QVERIFY(!w->findChild<QComboBox*>("quickBattleTarget"));
    auto global=[&]{return runtime::Profile(path+"/configs-dualpc",root+"/native/resources/catalog.json").value("AutoCombatTask","Global Battle Mode").toString();};
    if(!second){
        QVERIFY(P::click(w,"quickForcedF"));QVERIFY(wait());
        QCOMPARE(global(),QString("forced_f"));
        QVERIFY(P::go(w,"endgame"));QVERIFY(P::item(list,0));
        QVERIFY(P::click(w,"endgameInheritMode"));QVERIFY(wait());QVERIFY(check(ids[0],"inherit"));
        QVERIFY(P::click(w,"endgameOffMode"));QVERIFY(wait());QVERIFY(check(ids[0],"off"));
        QVERIFY(P::go(w,"home"));
    }
    QCOMPARE(global(),QString("forced_f"));
    QTRY_VERIFY_WITH_TIMEOUT(P::button(w,"quickForcedF")->isChecked(),1500);
    for(int i=0;i<3;++i)QCOMPARE(saved(ids[i]),expected[i]);
    QVERIFY(WindowStartupTestAccess::queue(*w).items().isEmpty());
    if(!second){
        window.reset();P::flush();
        QProcess child;auto env=QProcessEnvironment::systemEnvironment();env.insert("OKWW_QA_REOPEN_MODES",path);child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(),{"raidModeMemory","-o",(P::output().isEmpty()?path:P::output())+"/mode-reopened.log,txt"});
        QVERIFY(child.waitForStarted());QVERIFY(child.waitForFinished(45000));QCOMPARE(child.exitCode(),0);
    }
}
void exerciseRaidScroller(){
    using P=NativeClickScope;P fixture;QTemporaryDir data;QVERIFY(data.isValid());
    const auto old=qApp->property("previewRoleAtlas");
    qApp->setProperty("previewRoleAtlas",qEnvironmentVariable("OKWW_ROLE_QA")=="1");
    auto guard=qScopeGuard([old]{qApp->setProperty("previewRoleAtlas",old);});
    auto window=pointerWindow(data);auto w=window.get();P::open(w);
    QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);QVERIFY(P::go(w,"endgame"));
    auto modes=w->findChild<QListWidget*>("endgameModes");
    auto list=w->findChild<QScrollArea*>("endgameRosterScroll");
    auto line=w->findChild<QLineEdit*>("endgameCharacterSearch");
    auto team=w->findChild<QListWidget*>("endgameTeamSlots");
    QVERIFY(list&&line&&team&&!w->findChild<QPushButton*>("endgameNext")&&!w->findChild<QPushButton*>("endgamePrev"));
    const auto n=profile(data).catalog()["characters"].toArray().size();
    auto last=w->findChild<QToolButton*>(QString("endgameCharacter%1").arg(n-1));
    auto bar=list->verticalScrollBar();
    for(int mode=0;mode<3;++mode){
        QVERIFY(P::item(modes,mode));QVERIFY(last&&last->isVisible());QCOMPARE(bar->value(),0);QVERIFY(bar->maximum()>300);
        const auto pos=list->viewport()->mapTo(w,list->viewport()->rect().center());
        QVERIFY(list->isAncestorOf(w->childAt(pos)));QSignalSpy flow(bar,&QScrollBar::valueChanged);
        QTest::wheelEvent(w->windowHandle(),pos,{0,-120});
        QTRY_COMPARE_WITH_TIMEOUT(bar->value(),74,1700);QVERIFY(flow.count()>=2);
        QTest::wheelEvent(w->windowHandle(),pos,{0,-120},{0,-17});
        QTRY_COMPARE_WITH_TIMEOUT(bar->value(),91,900);
        QTest::wheelEvent(w->windowHandle(),pos,{0,-120*24});
        QTRY_COMPARE_WITH_TIMEOUT(bar->value(),bar->maximum(),1700);
        QVERIFY(list->viewport()->rect().contains(last->mapTo(list->viewport(),last->rect().center())));
        P::record({{"smoothRoster",mode},{"positions",flow.count()},{"range",bar->maximum()},{"actors",n}});
        P::snapshot(w,QString("scroll-bottom-%1").arg(mode));
        const auto role=last->property("characterName").toString();
        const auto oldOffset=bar->value();const auto oldPoint=last->mapTo(w,QPoint());
        QVERIFY(P::hit(last));QCOMPARE(last->property("characterName").toString(),role);
        QCOMPARE(bar->value(),oldOffset);QCOMPARE(last->mapTo(w,QPoint()),oldPoint);
        QCOMPARE(team->item(0)->data(Qt::UserRole).toString(),role);
        QVERIFY(P::click(w,"endgameDiscard"));
        QVERIFY(P::type(line,"Verina"));QCOMPARE(bar->value(),0);QCOMPARE(bar->maximum(),0);
        QCOMPARE(w->findChild<QToolButton*>("endgameCharacter0")->property("characterId").toString(),QString("Verina"));
        QVERIFY(P::type(line,""));QCOMPARE(bar->value(),0);
    }
}
void exerciseRaidPlans(){
    using P=NativeClickScope;using namespace runtime::raid;
    P fixture;QTemporaryDir data;QVERIFY(data.isValid());auto seed=profile(data);
    const auto old=qApp->property("previewRoleAtlas");
    qApp->setProperty("previewRoleAtlas",qEnvironmentVariable("OKWW_ROLE_QA")=="1");
    auto guard=qScopeGuard([old]{qApp->setProperty("previewRoleAtlas",old);});
    auto chars=seed.catalog()["characters"].toArray();Directory dir(chars);QStringList all;
    for(auto c:chars)all<<c.toObject()["name"].toString();
    QVERIFY(all.size()>=18);QCOMPARE(dir.id(all[2]),QString("Verina"));QCOMPARE(dir.baseLimit("Verina"),2);
    auto line=[&](int team){return all.mid(3*team,3).join(',');};
    const auto second=all[3]+","+all[4]+","+all[2];
    seed.set("TowerTask","Split Tower Teams",true);
    for(int t=0;t<3;++t){
        seed.set("TowerTask",runtime::towerTeamKey(towerKeys[t],true,0),line(2*t));
        seed.set("TowerTask",towerKeys[t],line(t==2?0:2*t+1));
    }
    seed.set("WastesTask","Upper Half Team",line(0));seed.set("WastesTask","Lower Half Team",line(1));
    seed.set("MatrixTask","Team List",line(0)+";"+second+";"+line(2));
    auto window=pointerWindow(data);auto w=window.get();P::open(w);
    QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);QVERIFY(P::go(w,"endgame"));
    auto wait=[&]{auto completed=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},7000);P::flush();return completed;};
    auto mode=w->findChild<QListWidget*>("endgameModes");
    auto bar=w->findChild<QTabBar*>("towerTabs");
    auto packet=[&](const QString &id){return Plan::read(id,profile(data).value(id,planKey).toString());};
    auto inspect=[&](std::function<void(QDialog*)> fn){
        return P::modal([&]{return P::click(w,"raidPlanner");},[&](QDialog *dialog){
            if(dialog->objectName()!="raidPlannerDialog")return false;fn(dialog);return !QTest::currentTestFailed();
        })&&wait();
    };
    auto press=[&](QString id){return P::click(w,id)&&wait();};
    auto spent=[&](int row){return w->findChild<QToolButton*>(QString("endgameCharacter%1").arg(row));};
    QVERIFY(P::tab(bar,0));QVERIFY(press("formationPreview0"));
    QVERIFY(spent(0)->isEnabled());QCOMPARE(spent(0)->property("budgetCost").toInt(),3);
    QCOMPARE(spent(0)->property("budgetUsedElsewhere").toInt(),7);QCOMPARE(spent(0)->property("budgetRemaining").toInt(),0);
    QVERIFY(P::tab(bar,1));QVERIFY(!spent(0)->isEnabled());QCOMPARE(spent(0)->property("budgetCost").toInt(),10);
    QVERIFY(spent(0)->toolTip().contains("10"));P::snapshot(w,"middle-two");
    auto tower=[&](QDialog *d){
        auto choose=[&](int floor,int group){return P::choose(d->findChild<QComboBox*>(QString("raidFloor%1").arg(floor)),group);};
        auto enter=P::button(d,"raidApply");QVERIFY(enter&&enter->isEnabled());
        auto reason=d->findChild<QLabel*>("raidPlanStatus");QVERIFY(reason);
        QVERIFY(choose(5,1));QVERIFY(!enter->isEnabled());QVERIFY(reason->text().contains("两层"));
        QVERIFY(choose(6,0));QVERIFY(enter->isEnabled());
        QVERIFY(choose(2,0));QVERIFY(!enter->isEnabled());QVERIFY(reason->text().contains("13/10"));
        P::snapshot(d,"plan-tower-over");QVERIFY(choose(2,1));QVERIFY(enter->isEnabled());
        QVERIFY(P::type(d->findChild<QLineEdit*>("raidCycle"),"Cycle-01"));
        QVERIFY(P::type(d->findChild<QLineEdit*>("raidEffect4"),"QA-1"));
        QVERIFY(P::answer(d,"raidSaveAs","tower01"));QVERIFY(P::click(d,"raidReset"));
        QCOMPARE(d->findChild<QComboBox*>("raidFloor5")->currentIndex(),0);
        QVERIFY(P::click(d,"raidLoad"));QCOMPARE(d->findChild<QComboBox*>("raidFloor5")->currentIndex(),1);
        P::snapshot(d,"plan-tower");QVERIFY(P::click(d,"raidApply"));
    };
    QVERIFY(inspect(tower));auto t=packet("TowerTask");
    QVERIFY(t.error.isEmpty());QCOMPARE(t.upper[1],5);QCOMPARE(t.effects[4],QString("QA-1"));
    QCOMPARE(t.field(1,2,false),QString("Resonance Tower Upper Team"));
    QVERIFY(P::item(mode,1));QVERIFY(spent(0)->isEnabled());
    auto wastes=[&](QDialog *d){
        QVERIFY(!P::button(d,"raidLoad")->isEnabled());
        QVERIFY(P::type(d->findChild<QLineEdit*>("raidCycle"),"Cycle-02"));
        for(int i:{0,1}){
            QVERIFY(P::type(d->findChild<QLineEdit*>("raidToken"+QString::number(i)),i?"Lower":"Upper"));
            QVERIFY(P::number(d,"raidTokenSlot"+QString::number(i),i?"4":"2"));
        }
        P::snapshot(d,"plan-wastes");QVERIFY(P::click(d,"raidApply"));
    };
    QVERIFY(inspect(wastes));auto sea=packet("WastesTask");QCOMPARE(sea.tokens[0],QString("Upper"));
    QCOMPARE(sea.tokens[1],QString("Lower"));QCOMPARE(sea.tokenSlots[0],2);QCOMPARE(sea.tokenSlots[1],4);
    QVERIFY(P::item(mode,2));QVERIFY(press("formationPreview2"));
    QVERIFY(!spent(0)->isEnabled()&&!spent(1)->isEnabled());QVERIFY(!spent(2)->isEnabled());
    QCOMPARE(spent(2)->property("budgetLimit").toInt(),2);QCOMPARE(spent(2)->property("budgetUsedElsewhere").toInt(),2);
    QVERIFY(spent(3)->isEnabled());QCOMPARE(spent(3)->property("budgetRemaining").toInt(),1);
    auto matrix=[&](QDialog *d){
        auto choose=[&](QString id,int n){return P::choose(d->findChild<QComboBox*>(id),n);};
        QVERIFY(!d->findChild<QComboBox*>("raidTeamCircuit3")->isEnabled());
        QVERIFY(P::type(d->findChild<QLineEdit*>("raidCycle"),"Cycle-03"));
        QVERIFY(choose("raidCircuit",2));QVERIFY(choose("raidTeamCircuit1",2));QVERIFY(choose("raidRoundCircuit0",4));
        QCOMPARE(d->findChild<QLabel*>("raidEffective0")->text(),QString("#4"));
        QCOMPARE(d->findChild<QLabel*>("raidEffective1")->text(),QString("#2"));
        QCOMPARE(d->findChild<QLabel*>("raidEffective2")->text(),QString("#3"));
        QVERIFY(P::type(d->findChild<QLineEdit*>("raidLimitSearch"),"Verina"));
        QVERIFY(choose("raidLimit-Verina",1));QVERIFY(!P::button(d,"raidApply")->isEnabled());
        QVERIFY(choose("raidLimit-Verina",3));QVERIFY(P::button(d,"raidApply")->isEnabled());
        QVERIFY(P::type(d->findChild<QLineEdit*>("raidLimitSearch"),""));
        P::snapshot(d,"plan-matrix");QVERIFY(P::click(d,"raidApply"));
    };
    QVERIFY(inspect(matrix));auto m=packet("MatrixTask");
    QCOMPARE(m.limits.value("Verina"),3);QCOMPARE(m.byTeam[1],2);QCOMPARE(m.byRound[0],4);
    QVERIFY(spent(2)->isEnabled());QCOMPARE(spent(2)->property("budgetRemaining").toInt(),1);
    QVERIFY(press("formationPreview1"));
    auto round2=P::button(w,"formationPreview1");QVERIFY(round2);
    QTest::keyClick(round2,Qt::Key_Left,Qt::AltModifier);QVERIFY(wait());m=packet("MatrixTask");
    QCOMPARE(m.byTeam[0],2);QCOMPARE(m.byTeam[1],0);QCOMPARE(m.byRound[0],4);QCOMPARE(m.circuitAt(0),4);
    auto round1=P::button(w,"formationPreview0");QVERIFY(round1);
    QTest::keyClick(round1,Qt::Key_Right,Qt::AltModifier);QVERIFY(wait());m=packet("MatrixTask");QCOMPARE(m.byTeam[1],2);
    QVERIFY(press("formationPreview2"));QVERIFY(P::item(w->findChild<QListWidget*>("endgameTeamSlots"),0));
    QVERIFY(P::hit(spent(2)));QVERIFY(press("endgameSaveTeam"));
    auto after=profile(data).value("MatrixTask","Team List").toString();
    QCOMPARE(after,line(0)+";"+second+";"+all[2]+","+all[7]+","+all[8]);
    QVERIFY(press("endgameEnqueue"));const auto &q=WindowStartupTestAccess::queue(*w);
    QCOMPARE(q.items().size(),1);QCOMPARE(q.items()[0].config[planKey].toString(),m.encode());
    QCOMPARE(q.items()[0].config["Team List"].toString(),after);
    window.reset();P::flush();window=pointerWindow(data);w=window.get();P::open(w);
    QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    QVERIFY(P::go(w,"endgame"));mode=w->findChild<QListWidget*>("endgameModes");
    for(int i=0;i<3;++i){
        QVERIFY(P::item(mode,i));auto cycle=QString("Cycle-0%1").arg(i+1);
        auto restore=[&](QDialog *d){
            QCOMPARE(d->findChild<QLineEdit*>("raidCycle")->text(),cycle);
            if(i==0){
                QVERIFY(P::button(d,"raidDelete")->isEnabled());
                QVERIFY(P::confirm(d,"raidDelete",QMessageBox::Yes));QVERIFY(!P::button(d,"raidLoad")->isEnabled());
            }
            if(i==2)QCOMPARE(d->findChild<QComboBox*>("raidLimit-Verina")->currentIndex(),3);
            QVERIFY(P::click(d,"raidCancel"));
        };
        QVERIFY(inspect(restore));P::record({{"reopenedPlan",cycle},{"mode",i}});
    }
}
