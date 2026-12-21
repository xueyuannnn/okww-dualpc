// Private methods of ClassicUiTests. A second Windows process re-opens the
// isolated profile; it has no access to any existing installation's settings.
void exerciseFormationJourney(){
    using P=NativeClickScope;
    P offline;
    QTemporaryDir temporary(QDir::tempPath()+"/okww-clicks-XXXXXX");
    QVERIFY(temporary.isValid());
    const auto reread=qEnvironmentVariable("OKWW_REOPEN_CLICKS");
    const bool second=!reread.isEmpty();
    const auto dir=second?reread:temporary.path();
    if(second){
        QVERIFY(QFileInfo(dir).dir().canonicalPath()==QDir(QDir::tempPath()).canonicalPath());
        QVERIFY(QRegularExpression("^okww-clicks-[a-zA-Z0-9]{6}$").match(QFileInfo(dir).fileName()).hasMatch());
        QVERIFY(QFileInfo(dir+"/test-only.txt").isFile());
    }else{
        QFile marker(dir+"/test-only.txt");QVERIFY(marker.open(QIODevice::WriteOnly));marker.write("native pointer QA\n");marker.close();
    }
    auto readValue=[&](const QString &mode,const QString &key){
        return runtime::Profile(dir+"/configs-dualpc",root+"/native/resources/catalog.json").value(mode,key).toString();
    };
    auto window=pointerWindow(dir);auto w=window.get();
    P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    QVERIFY(P::go(w,"endgame"));
    auto modes=w->findChild<QListWidget*>("endgameModes");
    auto team=w->findChild<QListWidget*>("endgameTeamSlots");
    auto group=w->findChild<QComboBox*>("endgameTeamGroup");
    auto tower=w->findChild<QTabBar*>("towerTabs");
    auto sort=w->findChild<QComboBox*>("endgameSort");
    auto split=w->findChild<QCheckBox*>("splitTower");
    auto status=w->findChild<QLabel*>("endgameTeamStatus");
    QVERIFY(modes&&team&&group&&tower&&sort&&split&&status);
    auto roster=profile(temporary).catalog()["characters"].toArray();
    QStringList names;
    for(const auto &v:roster)names<<v.toObject()["name"].toString();
    QVERIFY(names.size()>=48);
    const QStringList towerFields{"Echo Tower Team","Resonance Tower Team","Overdrive Tower Team"};
    const QStringList wastesFields{"Upper Half Team","Lower Half Team"};
    auto line=[&](int n){return names.mid(n*3,3).join(',');};
    auto mini=[&](int n){return P::button(w,"formationPreview"+QString::number(n));};
    auto waitWritten=[&]{
        const bool done=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},7000);
        P::flush();return done;
    };
    auto saved=[&]{
        if(!P::click(w,"endgameSaveTeam")||!waitWritten())return false;
        P::state(w,"save callback");
        auto discard=P::button(w,"endgameDiscard");
        return discard&&!discard->isEnabled()&&!status->text().contains("失败");
    };
    auto selectTeam=[&](int n){
        if(!P::hit(mini(n)))return false;
        if(!mini(n)||!mini(n)->isChecked())return false;
        P::state(w,"select "+QString::number(n));
        return true;
    };
    auto check=[&](const QString &why,const QString &expected){
        P::state(w,(second?"relaunch: ":"written: ")+why);
        return P::payload(team)==expected;
    };
    auto revealMember=[&](int member){
        auto card=w->findChild<QToolButton*>(QString("endgameCharacter%1").arg(member));
        auto viewport=w->findChild<QScrollArea*>("endgameRosterScroll");
        if(!card||!viewport||!card->isVisible())return false;
        P::reveal(card);
        return viewport->viewport()->rect().contains(card->mapTo(viewport->viewport(),card->rect().center()));
    };
    auto chooseMember=[&](int member,int slot){
        auto card=w->findChild<QToolButton*>(QString("endgameCharacter%1").arg(member));
        if(!card)return false;
        if(!revealMember(member))return false;
        if(card->property("characterName").toString()!=names.value(member))return false;
        if(!P::item(team,slot)||!P::hit(card))return false;
        return team->item(slot)->data(Qt::UserRole).toString()==names.value(member)&&card->isChecked();
    };
    auto fill=[&](int n){
        for(int slot=0;slot<3;++slot)if(!chooseMember(n*3+slot,slot))return false;
        return P::payload(team)==line(n);
    };
    auto phase=[&](const QString &name){P::record({{"phase",name},{"relaunch",second}});};
    if(!second){
        phase("shared towers");
        QVERIFY(!split->isChecked());QVERIFY(P::choose(sort,0));
        for(int i=0;i<3;++i){
            QVERIFY(P::tab(tower,i));QVERIFY(group->currentIndex()==i);
            if(i==0){
                QVERIFY(chooseMember(0,0));QVERIFY(P::click(w,"endgameSaveTeam"));
                QVERIFY(status->text().contains("三名"));
                QVERIFY(P::item(team,1));QVERIFY(P::click(w,"endgameCharacter0"));
                QVERIFY(status->text().contains("重复"));QCOMPARE(P::payload(team),names[0]+",,");
                QVERIFY(P::click(w,"endgameDiscard"));QCOMPARE(P::payload(team),QString(",,"));
            }
            QVERIFY(fill(i));QVERIFY(saved());
            QVERIFY(check("shared tower "+QString::number(i),line(i)));
            QCOMPARE(readValue("TowerTask",towerFields[i]),line(i));
        }
        QVERIFY(P::tab(tower,0));QVERIFY(P::click(w,"sharedUpper"));QVERIFY(waitWritten());
        QVERIFY(split->isChecked());QVERIFY(mini(0)&&mini(0)->isChecked());
        // Ordinary and split selectors are genuine hit targets, not painted labels.
        QVERIFY(P::click(w,"splitTower"));QVERIFY(waitWritten());QVERIFY(!split->isChecked());
        QVERIFY(P::click(w,"sharedLower"));QVERIFY(waitWritten());
        QVERIFY(split->isChecked());QVERIFY(mini(1)&&mini(1)->isChecked());
    }
    phase("three towers x two parts");QVERIFY(split->isChecked());
    for(int i=0;i<3;++i){
        QVERIFY(P::tab(tower,i));
        for(int half:{0,1}){
            QVERIFY(selectTeam(half));
            const auto field=half==0?QString(towerFields[i]).replace(" Team"," Upper Team"):towerFields[i];
            const int n=8+2*i+half;
            if(!second){QVERIFY(fill(n));QVERIFY(saved());}
            QVERIFY(check(field,line(n)));QCOMPARE(readValue("TowerTask",field),line(n));
            QVERIFY(mini(half)->isChecked());QCOMPARE(group->currentIndex(),i);
            if(second)P::snapshot(w,QString("tower-%1-%2").arg(i+1).arg(half==0?"upper":"lower"));
        }
    }
    if(!second){
        QVERIFY(P::click(w,"splitTower"));QVERIFY(waitWritten());QVERIFY(!split->isChecked());
        for(int i=0;i<3;++i){
            QVERIFY(P::tab(tower,i));QVERIFY(check("shared after split",line(9+2*i)));
        }
        QVERIFY(P::click(w,"refineTower"));QVERIFY(waitWritten());QVERIFY(split->isChecked());
    }
    phase("wastes halves");QVERIFY(P::item(modes,1));
    for(int i=0;i<2;++i){
        QVERIFY(selectTeam(i));QCOMPARE(group->currentIndex(),i);
        if(!second){
            QVERIFY(fill(14+i));QVERIFY(saved());
            if(!i){
                QVERIFY(selectTeam(1));
                QVERIFY(revealMember(42));auto locked=w->findChild<QToolButton*>("endgameCharacter42");
                QVERIFY(locked&&locked->isVisible()&&!locked->isEnabled()&&locked->toolTip().contains("上半已用"));
                P::record({{"guard","wastes member locked"},{"reason",locked->toolTip()}});
                QVERIFY(selectTeam(0));
            }
        }
        QVERIFY(check(wastesFields[i],line(14+i)));QCOMPARE(readValue("WastesTask",wastesFields[i]),line(14+i));
        if(second)P::snapshot(w,i?"wastes-lower":"wastes-upper");
    }
    for(int i:{0,1}){QVERIFY(selectTeam(i));QVERIFY(check("wastes side tile",line(14+i)));}
    phase("eight matrix formations");QVERIFY(P::item(modes,2));
    if(!second){
        QVERIFY(fill(0));QVERIFY(P::click(w,"endgameAddTeam"));
        QCOMPARE(group->currentIndex(),1);QVERIFY(mini(1)->isChecked());
        auto locked=w->findChild<QToolButton*>("endgameCharacter0");
        QVERIFY(locked&&!locked->isEnabled()&&locked->toolTip().contains("草稿"));
        P::record({{"guard","matrix draft locked"},{"reason",locked->toolTip()}});
        QVERIFY(fill(1));QVERIFY(P::click(w,"endgameSaveTeam"));QVERIFY(status->text().contains("第 1 队"));
        QVERIFY(selectTeam(0));QVERIFY(check("first matrix draft",line(0)));QVERIFY(saved());
        QVERIFY(selectTeam(1));QVERIFY(check("second matrix draft",line(1)));QVERIFY(saved());
        for(int i=2;i<8;++i){
            QVERIFY(P::click(w,"endgameAddTeam"));QCOMPARE(group->currentIndex(),i);QVERIFY(mini(i)->isChecked());
            QVERIFY(fill(i));QVERIFY(saved());
        }
        QVERIFY(mini(7));QTest::keyClick(mini(7),Qt::Key_Left,Qt::AltModifier);
        QVERIFY(waitWritten());QCOMPARE(group->currentIndex(),6);QVERIFY(check("move earlier",line(7)));
        QVERIFY(mini(6));QTest::keyClick(mini(6),Qt::Key_Right,Qt::AltModifier);
        QVERIFY(waitWritten());QCOMPARE(group->currentIndex(),7);QVERIFY(check("move later",line(7)));
        QVERIFY(P::click(w,"endgameUseCurrent"));QCOMPARE(P::payload(team),QString(",,"));
        QVERIFY(saved());QCOMPARE(group->count(),7);QVERIFY(P::click(w,"endgameAddTeam"));
        QVERIFY(fill(7));QVERIFY(saved());
    }
    QCOMPARE(group->count(),8);QVERIFY(!P::button(w,"endgameAddTeam")->isEnabled());
    QVERIFY(P::button(w,"endgameAddTeam")->toolTip().contains("8"));
    QStringList all;
    if(!mini(0)){QVERIFY(mini(7));QTest::keyClick(mini(7),Qt::Key_PageUp);P::flush();}
    for(int i=0;i<8;++i){
        if(i==4){QVERIFY(mini(3));QTest::keyClick(mini(3),Qt::Key_PageDown);P::flush();}
        QVERIFY(selectTeam(i));QCOMPARE(group->currentIndex(),i);
        QVERIFY(check("matrix "+QString::number(i+1),line(i)));
        all<<line(i);
        if(second)P::snapshot(w,QString("matrix-%1").arg(i+1));
    }
    QCOMPARE(readValue("MatrixTask","Team List"),all.join(';'));
    QVERIFY(mini(7));QTest::keyClick(mini(7),Qt::Key_PageUp);P::flush();
    QVERIFY(selectTeam(2));QCOMPARE(P::payload(team),line(2));
    if(!second){
        phase("fresh process");
        window.reset();P::flush();
        QProcess child;auto env=QProcessEnvironment::systemEnvironment();
        env.insert("OKWW_REOPEN_CLICKS",dir);child.setProcessEnvironment(env);
        QStringList args{"saveAndRelaunchAllFormations"};
        args<<"-o"<<(P::output().isEmpty()?dir:P::output())+"/reopened.log,txt";
        child.start(QCoreApplication::applicationFilePath(),args);QVERIFY(child.waitForStarted());
        QVERIFY(child.waitForFinished(120000));
        if(child.exitCode()!=0){
            QFile file((P::output().isEmpty()?dir:P::output())+"/reopened.log");if(file.open(QIODevice::ReadOnly))qWarning().noquote()<<file.readAll().right(2000);
        }
        QCOMPARE(child.exitStatus(),QProcess::NormalExit);QCOMPARE(child.exitCode(),0);
    }
    phase("verified");
}
