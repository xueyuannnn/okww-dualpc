void exerciseAtlas(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    const bool approved=qEnvironmentVariable("OKWW_ROLE_QA")=="1";
    auto old=qApp->property("previewRoleAtlas");
    qApp->setProperty("previewRoleAtlas",approved);
    auto guard=qScopeGuard([old]{qApp->setProperty("previewRoleAtlas",old);});
    auto window=pointerWindow(data);auto w=window.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    auto source=art::Archive::of(w);QVERIFY(source);QVERIFY(!source->onlineAllowed());
    P::page("04");QVERIFY(P::go(w,"endgame"));
    auto inspect=[&](QDialog *d){
        QCOMPARE(d->objectName(),QString("roleAtlasDialog"));
        auto list=d->findChild<QListWidget*>("atlasRoles");auto figure=d->findChild<QWidget*>("atlasFigure");
        auto text=d->findChild<QLineEdit*>("atlasFilter");auto name=d->findChild<QLabel*>("atlasName");
        auto information=d->findChild<QLabel*>("atlasResult");
        auto element=d->findChild<QComboBox*>("atlasElement");
        auto scope=d->findChild<QComboBox*>("atlasScope");
        QVERIFY(figure&&list&&text&&name&&information&&element&&scope);
        QVERIFY(!P::button(d,"atlasSync")->isEnabled());QVERIFY(!P::button(d,"atlasAutomatic")->isEnabled());
        QVERIFY(!P::button(d,"atlasCurrent")->isEnabled());
        if(!approved){QCOMPARE(list->count(),0);QVERIFY(!figure->property("bodyVisible").toBool());QVERIFY(P::click(d,"atlasClose"));return;}
        QCOMPARE(list->count(),source->ids().size());QVERIFY(list->count()>=65);
        QSet<int> seen;int countLocal=0;
        for(int i=0;i<list->count();++i){
            const int id=list->item(i)->data(Qt::UserRole).toInt();
            QVERIFY(P::item(list,i));QVERIFY(figure->property("bodyVisible").toBool());
            QCOMPARE(name->text(),art::Archive::displayName(source->info(id)));
            if(id==1102||id==1306||id==1503||id==1512||id==1312||id==1610)
                P::snapshot(d,QString("gallery-%1").arg(id));
            if(id==1501){QVERIFY(P::click(d,"atlasRover"));QCOMPARE(source->idFor("Rover"),1501);}
            if(id==1502){QVERIFY(P::click(d,"atlasRover"));QCOMPARE(source->idFor("Rover"),1502);}
            P::record({{"atlasRole",id},{"full",true},{"local",source->engineId(id)},{"name",name->text()}});
            if(!source->engineId(id).isEmpty())++countLocal;
            seen.insert(id);
        }
        QCOMPARE(seen.size(),source->ids().size());QVERIFY(countLocal>=58);
        for(int i:{1,2,3,4,5,6,0}){QVERIFY(P::choose(element,i));QVERIFY(list->count()>0);}
        QVERIFY(P::choose(scope,1));QCOMPARE(list->count(),countLocal);
        QVERIFY(P::choose(scope,2));QCOMPARE(list->count(),seen.size()-countLocal);
        QVERIFY(P::choose(scope,3));QCOMPARE(list->count(),0);QVERIFY(P::choose(scope,0));
        QVERIFY(P::type(text,"Verina"));QCOMPARE(list->count(),1);QCOMPARE(name->text(),QString("维里奈"));
        QVERIFY(P::type(text,"1413"));QCOMPARE(name->text(),QString("清宵"));
        auto portrait=data.path()+"/avatar.png";QVERIFY(source->picture(1503,true,172).save(portrait));
        QVERIFY(P::picker(d,"atlasIdentify",portrait,false));
        QTRY_COMPARE_WITH_TIMEOUT(information->property("matchedRole").toInt(),1503,10000);
        QCOMPARE(name->text(),QString("维里奈"));P::snapshot(d,"gallery-recognition");
        QVERIFY(P::click(d,"atlasClose"));
    };
    QVERIFY(P::modal([&]{return P::click(w,"endgameAtlas");},[&](QDialog *d){inspect(d);return !QTest::currentTestFailed();}));
    P::page("16");QVERIFY(P::go(w,"settings"));QVERIFY(P::click(w,"更新与关于"));
    QVERIFY(P::modal([&]{return P::click(w,"aboutAtlas");},[&](QDialog *d){return d->objectName()=="roleAtlasDialog"&&P::click(d,"atlasClose");}));
}
