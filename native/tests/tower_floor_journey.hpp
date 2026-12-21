// Private method of ClassicUiTests. Only the isolated Profile and native GUI are
// exercised: no task starts, devices, network, existing profiles or OS input.
void exerciseTowerFloorJourney(){
    using P=NativeClickScope;
    using namespace runtime::raid;
    P offline;QTemporaryDir data;QVERIFY(data.isValid());
    auto seed=profile(data);QStringList names;
    for(auto v:seed.catalog()["characters"].toArray())names<<v.toObject()["name"].toString();
    QVERIFY(names.size()>=15);
    auto row=[&](int n){return names.mid(n*3,3).join(',');};
    seed.set("TowerTask","Split Tower Teams",true);
    for(int t=0;t<3;++t){
        seed.set("TowerTask",runtime::towerTeamKey(towerKeys[t],true,0),row(2*t));
        seed.set("TowerTask",towerKeys[t],row(t==2?0:2*t+1));
    }
    Plan base("TowerTask");base.cycle="Tower QA";
    for(int i=0;i<12;++i)base.effects[i]=QString("Note-%1").arg(i+1);
    seed.set("TowerTask",planKey,base.encode());
    auto read=[&](const QString &field){return profile(data).value("TowerTask",field).toString();};
    auto plan=[&]{return Plan::read("TowerTask",read(planKey));};
    auto window=pointerWindow(data);auto w=window.get();
    auto open=[&]{
        P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
        QVERIFY(P::go(w,"endgame"));QVERIFY(P::tab(w->findChild<QTabBar*>("towerTabs"),1));
    };
    open();QVERIFY(!QTest::currentTestFailed());
    auto tabs=w->findChild<QTabBar*>("towerTabs");
    auto list=[&]{return w->findChild<QListWidget*>("endgameTeamSlots");};
    auto part=w->findChild<QComboBox*>("towerPart");
    auto floor=[&](int n){return P::button(w,"middleTowerFloor"+QString::number(n));};
    auto done=[&]{
        bool ok=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},7000);
        P::flush();return ok;
    };
    auto press=[&](const QString &id){return P::click(w,id)&&done();};
    auto inspect=[&](const QString &id,std::function<void(QDialog*)> act){
        return P::modal([&]{return P::click(w,id);},[&](QDialog *d){
            if(d->objectName()!="raidPlannerDialog")return false;
            act(d);return !QTest::currentTestFailed();
        })&&done();
    };
    const QStringList mainIds={"middleTowerFloor1","middleTowerFloor2","middleTowerFloor3","middleTowerFloor4",
        "middleTowerEdit","towerPart","towerTabs","splitTower","endgameAtlas",
        "formationPreview0","formationPreview1","endgameTeamSlots","endgameCharacterSearch","endgameSort","endgameUseCurrent",
        "endgameDiscard","endgameSaveTeam","raidPlanner","endgameEnqueue","endgameStart"};
    const QStringList editorIds={"raidMiddleFloor1","raidMiddleFloor2","raidMiddleFloor3","raidMiddleFloor4",
        "raidFloor4","raidFloor5","raidFloor6","raidFloor7","raidEffect4","raidEffect5","raidEffect6","raidEffect7",
        "raidMiddleSwap0","raidMiddleSwap1","raidReset","raidApply","raidCancel"};
    auto bounds=[](QWidget *root,const QStringList &items){
        P::flush();
        QMap<QString,QRect> boxes;
        for(const auto &name:items){
            QWidget *c=P::button(root,name);
            if(!c)c=P::visible<QWidget>(root,name);
            if(!c||!c->isVisible())return QMap<QString,QRect>{};
            QRect rect(c->mapTo(root,QPoint()),c->size());
            if(!root->rect().contains(rect)||!c->visibleRegion().contains(c->rect().center())){
                qWarning()<<"Clipped"<<name<<rect;return QMap<QString,QRect>{};
            }
            boxes.insert(name,rect);
        }
        return boxes;
    };
    auto stable=[&](QWidget *root,const QStringList &ids,const QMap<QString,QRect> &expected,QString state){
        const auto observed=bounds(root,ids);QJsonObject trace;
        for(const auto &key:ids){
            const auto r=observed.value(key);trace[key]=QJsonArray{r.x(),r.y(),r.width(),r.height()};
            if(expected.value(key)!=r)qWarning()<<state<<key<<"moved"<<expected.value(key)<<r;
        }
        P::record({{"towerState",state},{"bounds",trace}});
        return observed.size()==ids.size()&&expected==observed;
    };
    QVERIFY(tabs&&part&&list());
    QVERIFY(P::hit(floor(1)));
    const auto fixed=bounds(w,mainIds);QCOMPARE(fixed.size(),mainIds.size());
    for(int n:{1,2,3,4}){
        QVERIFY(P::hit(floor(n)));QVERIFY(floor(n)->isChecked());
        QCOMPARE(part->currentIndex(),n<=2?1:0);QCOMPARE(P::payload(list()),row(n<=2?2:3));
        QCOMPARE(floor(n)->property("floorCost").toInt(),5);
        QCOMPARE(floor(n)->property("teamField").toString(),base.field(1,n-1,true));
        QVERIFY(floor(n)->accessibleName().contains(base.effects[3+n]));
        QVERIFY(stable(w,mainIds,fixed,QString("floor-%1").arg(n)));
    }
    QVERIFY(press("formationPreview0"));QVERIFY(floor(1)->isChecked());
    QVERIFY(P::choose(part,0));QVERIFY(floor(3)->isChecked());
    floor(2)->setFocus();QTest::keyClick(floor(2),Qt::Key_Space);P::flush();
    QVERIFY(floor(2)->isChecked());QCOMPARE(P::payload(list()),row(2));
    auto locked=w->findChild<QToolButton*>("endgameCharacter0");
    QVERIFY(locked&&!locked->isEnabled());QCOMPARE(locked->property("budgetCost").toInt(),10);
    QCOMPARE(locked->property("budgetUsedElsewhere").toInt(),10);
    P::snapshot(w,"tower-default");
    // A draft on another tower must not prevent inspection or reassignment.
    QVERIFY(P::tab(tabs,0));QVERIFY(press("formationPreview0"));QTest::keyClick(list(),Qt::Key_Right,Qt::AltModifier);P::flush();
    const auto leftDraft=P::payload(list());QVERIFY(leftDraft!=row(0));
    QVERIFY(P::tab(tabs,1));QVERIFY(floor(2)->isChecked());
    QVERIFY(P::item(list(),0));QTest::keyClick(list(),Qt::Key_Right,Qt::AltModifier);P::flush();
    const auto firstDraft=P::payload(list());QVERIFY(firstDraft!=row(2));
    QVERIFY(P::hit(floor(1)));QCOMPARE(P::payload(list()),firstDraft);QCOMPARE(list()->currentRow(),1);
    QVERIFY(P::hit(floor(3)));QCOMPARE(P::payload(list()),row(3));
    QVERIFY(P::hit(floor(2)));QCOMPARE(P::payload(list()),firstDraft);
    QVERIFY(stable(w,mainIds,fixed,"two-drafts"));
    auto exchange=[&](QDialog *d,bool save){
        auto trigger=P::button(d,"raidMiddleFloor2");
        auto first=P::button(d,"raidMiddleSwap0"),second=P::button(d,"raidMiddleSwap1");
        auto note=d->findChild<QLineEdit*>("raidEffect5");
        auto alternate=d->findChild<QLineEdit*>("raidEffect6");
        QVERIFY(trigger&&trigger->isChecked()&&first&&second&&note&&alternate);
        QCOMPARE(first->property("targetFloor").toInt(),2);
        QCOMPARE(second->property("targetFloor").toInt(),3);
        auto slotsBefore=bounds(d,editorIds);QCOMPARE(slotsBefore.size(),editorIds.size());
        QVERIFY(P::hit(first));
        QCOMPARE(d->findChild<QComboBox*>("raidFloor5")->currentIndex(),1);
        QCOMPARE(d->findChild<QComboBox*>("raidFloor6")->currentIndex(),0);
        QCOMPARE(note->text(),base.effects[5]);QCOMPARE(alternate->text(),base.effects[6]);
        QVERIFY(P::type(note,"Local-2"));
        QVERIFY(stable(d,editorIds,slotsBefore,"swap-2-3"));
        if(save)P::snapshot(d,"tower-swap");
        QVERIFY(P::click(d,save?"raidApply":"raidCancel"));
    };
    QVERIFY(inspect("middleTowerEdit",[&](QDialog *d){exchange(d,false);}));
    QCOMPARE(plan().encode(),base.encode());QCOMPARE(P::payload(list()),firstDraft);
    QVERIFY(inspect("middleTowerEdit",[&](QDialog *d){exchange(d,true);}));
    auto expected=base;expected.upper[1]=5;expected.effects[5]="Local-2";
    QCOMPARE(plan().encode(),expected.encode());
    QVERIFY(floor(2)->isChecked());QCOMPARE(P::payload(list()),row(3));
    QCOMPARE(read("Resonance Tower Upper Team"),row(2));QCOMPARE(read("Resonance Tower Team"),row(3));
    QVERIFY(floor(2)->accessibleName().contains("Local-2"));
    QVERIFY(stable(w,mainIds,fixed,"swapped"));
    QVERIFY(P::hit(floor(3)));QCOMPARE(P::payload(list()),firstDraft);
    QVERIFY(press("endgameSaveTeam"));QCOMPARE(read("Resonance Tower Upper Team"),firstDraft);
    QVERIFY(P::tab(tabs,0));QVERIFY(press("formationPreview0"));QCOMPARE(P::payload(list()),leftDraft);
    QVERIFY(press("endgameDiscard"));QCOMPARE(P::payload(list()),row(0));
    QVERIFY(P::tab(tabs,1));QVERIFY(floor(3)->isChecked());QCOMPARE(P::payload(list()),firstDraft);
    QVERIFY(stable(w,mainIds,fixed,"team-saved"));
    P::snapshot(w,"tower-alternating");
    QVERIFY(inspect("raidPlanner",[&](QDialog *d){
        const auto initial=bounds(d,editorIds);
        auto apply=P::button(d,"raidApply");
        auto reason=d->findChild<QLabel*>("raidPlanStatus");
        auto pick=[&](int n,int value){return P::choose(d->findChild<QComboBox*>("raidFloor"+QString::number(n)),value);};
        QVERIFY(apply&&reason&&apply->isEnabled());
        QVERIFY(P::click(d,"raidMiddleFloor1"));QVERIFY(P::click(d,"raidMiddleSwap1"));
        QCOMPARE(d->findChild<QComboBox*>("raidFloor4")->currentIndex(),1);
        QCOMPARE(d->findChild<QComboBox*>("raidFloor7")->currentIndex(),0);
        QVERIFY(P::click(d,"raidMiddleSwap0")); // the old source may now be first or second target
        QVERIFY(P::click(d,"raidReset"));
        QVERIFY(pick(5,1));QVERIFY(!apply->isEnabled());QVERIFY(reason->text().contains("两层"));
        QVERIFY(!P::button(d,"raidMiddleSwap0")->isEnabled());
        QVERIFY(stable(d,editorIds,initial,"unbalanced"));
        QVERIFY(pick(6,0));QVERIFY(apply->isEnabled());
        QVERIFY(pick(2,0));QVERIFY(!apply->isEnabled());QVERIFY(reason->text().contains("13/10"));
        QVERIFY(stable(d,editorIds,initial,"over-budget"));
        P::snapshot(d,"tower-limit");
        QVERIFY(P::click(d,"raidCancel"));
    }));
    QCOMPARE(plan().encode(),expected.encode());
    QVERIFY(stable(w,mainIds,fixed,"cancelled"));
    // A new Window reads from the persisted Profile, not the previous widgets.
    window.reset();P::flush();window=pointerWindow(data);w=window.get();open();
    QVERIFY(!QTest::currentTestFailed());
    for(int n:{1,2,3,4}){
        QVERIFY(P::hit(floor(n)));QCOMPARE(P::payload(list()),n%2?firstDraft:row(3));
        QVERIFY(floor(n)->accessibleName().contains(expected.effects[3+n]));
        QVERIFY(stable(w,mainIds,fixed,QString("reopened-%1").arg(n)));
    }
    P::snapshot(w,"tower-reopened");
}
