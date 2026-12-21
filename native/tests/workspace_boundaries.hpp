// Native, reachable pointer journeys for the shell, device, replay and settings pages.
// All commands run against a QTemporaryDir. No Windows clipboard writes, shell
// navigation, connections, task execution, or update requests leave this fixture.
void exerciseHomeAndDevice(){
    using P=NativeClickScope;P offline;QTemporaryDir data;
    auto window=pointerWindow(data);auto w=window.get();P::open(w);
    QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    auto click=[&](QString id){return P::click(w,id);};
    auto wait=[&]{bool ok=QTest::qWaitFor([&]{return WindowStartupTestAccess::fieldsSaved(*w);},8000);P::flush();return ok;};
    P::page("01");QVERIFY(P::go(w,"home"));QVERIFY(click("navigationToggle"));QVERIFY(click("navigationToggle"));
    QVERIFY(!w->findChild<QComboBox*>("quickBattleTarget"));
    QVERIFY(!P::button(w,"识别浮层")&&!P::visible<QWidget>(w,"overviewPreview"));
    auto source=w->findChild<QCheckBox*>("previewRecognitionToggle");QVERIFY(source);
    const bool initial=source->isChecked();
    auto global=[&]{return profile(data).value("AutoCombatTask","Global Battle Mode").toString();};
    QTRY_VERIFY_WITH_TIMEOUT(P::button(w,"quickRecognition")->isChecked(),1500);
    QVERIFY(click("quickRecognition"));QVERIFY(wait());QCOMPARE(global(),QString("off"));
    QVERIFY(!P::button(w,"quickRecognition")->isChecked()&&!P::button(w,"quickForcedF")->isChecked());
    QVERIFY(click("quickRecognition"));QVERIFY(wait());QCOMPARE(global(),QString("recognition"));
    QVERIFY(click("quickForcedF"));QVERIFY(wait());QCOMPARE(global(),QString("forced_f"));
    for(const auto &raid:QStringList{"TowerTask","WastesTask","MatrixTask"})
        QCOMPARE(profile(data).value(raid,"Battle Start Mode").toString(),QString("inherit"));
    for(auto id:QStringList{"AutoPickTask","AutoDialogTask","AutoLoginTask"}){
        auto b=P::button(w,"quick-"+id);QVERIFY(b);const auto before=b->isChecked();
        QVERIFY(P::hit(b));QVERIFY(wait());QTRY_COMPARE_WITH_TIMEOUT(profile(data).value(id,"_enabled").toBool(),!before,3000);
    }
    QVERIFY(P::boundary(w,"overviewThreadStart","task/"));
    QVERIFY(click("异常记录"));QVERIFY(!P::button(w,"quickRecognition"));QVERIFY(P::go(w,"home"));
    P::page("02");QVERIFY(P::go(w,"deviceHub"));
    auto capture=w->findChild<QComboBox*>("captureSource");QVERIFY(capture);
    auto mirror=w->findChild<QComboBox*>("deviceMirror-boxProtocol");QVERIFY(mirror);
    auto thread=P::button(w,"hubThreadStart");QVERIFY(thread);
    const auto anchor=thread->mapTo(w,QPoint{});
    QSignalSpy starts(thread,&QAbstractButton::clicked);
    auto status=P::button(w,"hubPanel-status");QVERIFY(status&&status->isChecked());
    QVERIFY(!P::visible<QSlider>(w,"rate-kmbox.timeout")&&!P::button(w,"deviceResumeInterrupted"));
    auto sourceToggle=P::button(w,"hubSourceToggle");QVERIFY(sourceToggle);
    const auto sourceAnchor=sourceToggle->mapTo(w,QPoint{});
    const int currentSource=capture->currentIndex();
    QVERIFY(!sourceToggle->isChecked()&&!P::visible<QWidget>(w,"hubSourceDrawer"));
    QVERIFY(click("hubSourceToggle"));QVERIFY(P::visible<QWidget>(w,"hubSourceDrawer"));
    QTest::keyClick(w->windowHandle(),Qt::Key_Escape);P::flush();
    QVERIFY(!sourceToggle->isChecked());QCOMPARE(capture->currentIndex(),currentSource);
    for(auto name:QStringList{"原版单机","DXGI 远程模式","网页云游戏","采集卡采集"}){
        const auto id="hubSource-"+capture->itemData(capture->findText(name)).toString();
        QVERIFY(!P::button(w,id));
        QVERIFY(click("hubSourceToggle"));QVERIFY(sourceToggle->isChecked());
        auto option=P::button(w,id);QVERIFY(option);
        QVERIFY(click(id));QCOMPARE(capture->currentText(),name);QVERIFY(option->isChecked());
        QVERIFY(!option->isVisible()&&!sourceToggle->isChecked());
        QCOMPARE(sourceToggle->text(),name);QCOMPARE(sourceToggle->mapTo(w,QPoint{}),sourceAnchor);
        QCOMPARE(thread->mapTo(w,QPoint{}),anchor);
        for(auto field:w->findChildren<QComboBox*>()){
            if(!field->isVisible()||!field->isEnabled()||!field->objectName().startsWith("deviceMirror-")||field==mirror)continue;
            auto original=w->findChild<QComboBox*>(field->objectName().mid(13));
            if(!field->count()||!original)continue;
            QVERIFY(P::choose(field,(field->currentIndex()+1)%field->count()));
            QCOMPARE(field->currentIndex(),original->currentIndex());
        }
    }
    QVERIFY(click("检测设备与参数"));
    QTRY_VERIFY_WITH_TIMEOUT(P::button(w,"仅连接预览")->isEnabled(),5000);
    QVERIFY(click("hubTab-input"));QVERIFY(mirror->isVisible());
    const auto net=mirror->findData("kmbox_net");QVERIFY(net>=0);
    if(mirror->count()>1)QVERIFY(P::choose(mirror,(net+1)%mirror->count()));QVERIFY(P::choose(mirror,net));
    QVERIFY(click("hubMouseCalibration"));QVERIFY(click("hubMouseCalibration"));
    QVERIFY(click("hubPanel-timing"));QCOMPARE(thread->mapTo(w,QPoint{}),anchor);
    QTRY_VERIFY_WITH_TIMEOUT(w->findChild<QSlider*>("rate-kmbox.position_settle")->isEnabled(),2000);
    for(auto term:QStringList{"position_settle","move_interval","ui_click_hold","timeout"}){
        auto slider=P::visible<QSlider>(w,"rate-kmbox."+term);QVERIFY(slider);const auto before=slider->value();
        auto x=before>slider->maximum()/2?slider->width()/4:slider->width()*3/4;
        QVERIFY(P::hit(slider,{},QPoint(x,slider->height()/2)));QVERIFY(slider->value()!=before);
    }
    QVERIFY(click("显示识别监控"));QCOMPARE(source->isChecked(),!initial);
    QVERIFY(click("hubPanel-recovery"));QCOMPARE(thread->mapTo(w,QPoint{}),anchor);
    for(auto id:QStringList{"deviceResumeInterrupted","deviceRestartFailed"}){
        auto b=P::button(w,id);QVERIFY(b);const auto old=b->isChecked();QVERIFY(P::hit(b));QVERIFY(wait());
        QCOMPARE(b->isChecked(),!old);
        QCOMPARE(profile(data).value("Task Recovery",id=="deviceResumeInterrupted"?"Resume Interrupted Tasks":"Restart Failed Tasks").toBool(),!old);
    }
    const auto draft=data.path()+"/native-device-settings.json";
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(draft),5000);
    QVERIFY(click("hubPanel-timing"));
    for(auto term:QStringList{"position_settle","move_interval","ui_click_hold","timeout"}){
        const auto slider=P::visible<QSlider>(w,"rate-kmbox."+term);
        QTRY_COMPARE_WITH_TIMEOUT(qRound(readJson(draft)["config"].toObject()["kmbox"].toObject()[term].toDouble()*1000),slider->value(),4000);
    }
    QVERIFY(click("hubPanel-status"));QCOMPARE(thread->mapTo(w,QPoint{}),anchor);
    QCOMPARE(starts.count(),0);
    QVERIFY(P::boundary(w,"仅连接预览","connect"));
    for(auto route:QStringList{"完整设备参数与校准","中断恢复与重试上限","游戏快捷键映射"}){
        if(route=="中断恢复与重试上限")QVERIFY(click("hubPanel-recovery"));
        QVERIFY(click(route));QVERIFY(!mirror->isVisible());QVERIFY(P::go(w,"deviceHub"));
    }
    P::page("01");QVERIFY(P::go(w,"home"));QVERIFY(click("最大化 / 还原"));QTRY_VERIFY(w->isMaximized());
    QVERIFY(click("最大化 / 还原"));QTRY_VERIFY(!w->isMaximized());QVERIFY(click("最小化"));QTRY_VERIFY(w->isMinimized());
    w->showNormal();QTRY_VERIFY(w->windowHandle()->isExposed());
    QVERIFY(click("closeButton"));QTRY_VERIFY_WITH_TIMEOUT(!w->isVisible(),3000);
}

void exerciseAxisAndTeams(){
    using P=NativeClickScope;P offline;QTemporaryDir data;MailRecorder capture;
    QDesktopServices::setUrlHandler("file",&capture,"record");
    const auto cleanup=qScopeGuard([]{QDesktopServices::unsetUrlHandler("file");qApp->setProperty("reviewTestClip",QVariant{});});
    auto seed=profile(data);QStringList cast;
    for(auto value:seed.catalog()["characters"].toArray())cast<<value.toObject()["id"].toString();
    QVERIFY(cast.size()>=16);
    runtime::TeamStore teams(root,data.path());
    for(int i=0;i<4;++i)teams.createTeam(QJsonArray::fromStringList(cast.mid(3*i,3)));
    runtime::AxisRunRecorder recorder(data.path());
    for(int n=0;n<2;++n){
        recorder.beginRun("QA"+QString::number(n),cast.mid(0,3),0.);
        for(int i=0;i<12;++i){
            int at=i/4;
            if(i%4==0)recorder.recordEvent("switch",.4+i,{{"to",at+1},{"to_name",cast[at]},{"has_intro",at>0}});
            recorder.recordEvent("skill_input",.65+i,{{"key",QStringList{"E","Q","R","A"}[i%4]},{"character",cast[at]},{"slot",at+1}});
        }
        recorder.finishRun(12.8,"QA");
    }
    auto clip=data.path()+"/synthetic.avi";
    {cv::VideoWriter writer(clip.toStdString(),cv::CAP_FFMPEG,cv::VideoWriter::fourcc('M','J','P','G'),10.,cv::Size(160,90));
    QVERIFY(writer.isOpened());for(int i=0;i<150;++i)writer.write(cv::Mat(90,160,CV_8UC3,cv::Scalar(220-i,40,80+i)));}
    qApp->setProperty("reviewTestClip",clip);
    auto window=pointerWindow(data);auto w=window.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    auto click=[&](QString id){return P::click(w,id);};
    P::page("12");QVERIFY(P::go(w,"axis"));QVERIFY(click("axisReload"));auto runs=P::visible<QComboBox>(w,"axisRuns");QVERIFY(runs);
    QVERIFY(runs->count());QVERIFY(P::choose(runs,runs->count()-1));QVERIFY(P::choose(runs,0));
    auto speed=P::visible<QComboBox>(w,"axisSpeed");QVERIFY(P::choose(speed,3));QCOMPARE(speed->currentData().toDouble(),2.);
    auto seek=P::visible<QSlider>(w,"axisSeek");QVERIFY(seek);auto replay=P::visible<QWidget>(w,"axisReplay");QVERIFY(replay);
    QVERIFY(click("linkLocalClip"));QTRY_VERIFY_WITH_TIMEOUT(replay->property("hasDecodedFrame").toBool(),5000);
    QVERIFY(P::number(w,"axisOffset","1"));const auto old=seek->value();QVERIFY(click("axisPlay"));
    QTRY_VERIFY_WITH_TIMEOUT(seek->value()>old,2000);QVERIFY(click("axisPlay"));const auto paused=seek->value();QTest::qWait(70);QCOMPARE(paused,seek->value());
    QVERIFY(P::hit(seek,{},QPoint(seek->width()*2/3,seek->height()/2)));QVERIFY(paused!=seek->value());
    auto timeline=P::visible<QWidget>(w,"axisTimeline");QVERIFY(timeline);
    QVERIFY(P::hit(timeline,{},QPoint(timeline->width()*3/4,timeline->height()/2)));QVERIFY(seek->value()>5000);
    for(auto name:QStringList{"axisByMember","axisZoomIn","axisZoomOut","axisZoomIn","axisZoomReset"})QVERIFY(click(name));
    QVERIFY(!P::button(w,"axisZoomOut")->isEnabled());
    auto events=P::visible<QListWidget>(w,"axisEventList");QVERIFY(events&&events->count()>=17);
    for(int i=0;i<events->count();++i){QVERIFY(P::item(events,i));QCOMPARE(events->currentRow(),i);}
    QVERIFY(click("axisPreviousEvent"));QCOMPARE(events->currentRow(),events->count()-2);
    QVERIFY(click("axisNextEvent"));QCOMPARE(events->currentRow(),events->count()-1);
    QVERIFY(P::boundary(w,"axisCopy","copy"));QVERIFY(click("打开记录目录"));QCOMPARE(capture.count,1);QVERIFY(capture.opened.isLocalFile());
    QVERIFY(click("linkLocalClip"));QVERIFY(!P::visible<QDoubleSpinBox>(w,"axisOffset"));
    QVERIFY(click("跑轴专属台"));QVERIFY(click("队伍与工坊"));P::page("13");
    auto list=P::visible<QListWidget>(w,"teamList");auto offers=P::visible<QListWidget>(w,"workshopSummaries");QVERIFY(list&&offers);
    QCOMPARE(list->count(),4);
    for(int i=0;i<4;++i){
        QVERIFY(P::item(list,i));
        QTRY_COMPARE_WITH_TIMEOUT(list->currentRow(),i,3000);
    }
    WindowStartupTestAccess::sampleWorkshop(*w);
    QCOMPARE(offers->count(),4);
    const auto lastTeam=list->currentRow();
    auto detail=P::visible<QPlainTextEdit>(w,"teamHubWorkshopDescription");QVERIFY(detail);
    for(int i=0;i<4;++i){
        auto item=offers->item(i);
        if(!offers->viewport()->rect().contains(offers->visualItemRect(item).center()))offers->scrollToItem(item);
        P::flush();
        QVERIFY(P::hit(offers->viewport(),"workshopSummaries/"+QString::number(i),offers->visualItemRect(item).center()));
        QCOMPARE(offers->currentRow(),i);
        QCOMPARE(detail->toPlainText(),QString("离线简介 %1").arg(i));
        QCOMPARE(list->currentRow(),lastTeam);
    }
    auto direct=P::button(w,"teamHubWorkshopImport");QVERIFY(direct&&!direct->isEnabled()); // Offline review never imports.
    auto member=P::visible<QComboBox>(w,"characterMember");QVERIFY(member);QVERIFY(P::choose(member,1));QVERIFY(P::choose(member,2));
    QVERIFY(P::visible<QPlainTextEdit>(w,"codeEditor"));
    QVERIFY(P::visible<QComboBox>(w,"characterSource"));
    for(auto title:QStringList{"删除队伍","导入队伍","导出队伍","上传队伍","跑轴复盘","询问 AI","保存"})
        QVERIFY2(P::button(w,title),qPrintable(title));
    auto entry=P::visible<QLineEdit>(w,"formationSearch");QVERIFY(P::type(entry,"zzzzzz"));QCOMPARE(offers->count(),0);
    QVERIFY(P::type(entry,""));QCOMPARE(offers->count(),4);
    QVERIFY(P::modal([&]{return click("创建队伍");},[](QDialog *dialog){
        auto choices=dialog->findChildren<QComboBox*>();auto bar=dialog->findChild<QDialogButtonBox*>();
        return choices.size()==3&&bar&&P::choose(choices[0],12)&&P::choose(choices[1],13)&&P::choose(choices[2],14)
            &&P::hit(bar->button(QDialogButtonBox::Ok),"createTeamDialog/ok");
    }));
    QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(),5,5000);
    QVERIFY(P::picker(w,"导入队伍",{},false));
    QVERIFY(P::modal([&]{return click("teamHubWorkshopManage");},[](QDialog *dialog){
        return dialog->objectName()=="workshopDialog"&&P::click(dialog,"关闭");
    }));
    auto editor=P::visible<QPlainTextEdit>(w,"codeEditor");
    QVERIFY(P::go(w,"axis"));QVERIFY(!editor->isVisible());
    QVERIFY(P::go(w,"home"));QVERIFY(!editor->isVisible());
    QVERIFY(P::go(w,"teamHub"));QCOMPARE(P::visible<QPlainTextEdit>(w,"codeEditor"),editor);
    QVERIFY(click("跑轴专属台"));QVERIFY(events->isVisible());
}

void exerciseSettings(){
    using P=NativeClickScope;P offline;QTemporaryDir data;MailRecorder recorder;
    const QStringList schemes{"file","mailto","https","http"};
    for(auto scheme:schemes)QDesktopServices::setUrlHandler(scheme,&recorder,"record");
    const auto cleanup=qScopeGuard([=]{for(auto scheme:schemes)QDesktopServices::unsetUrlHandler(scheme);});
    auto window=pointerWindow(data);auto w=window.get();P::open(w);QTRY_VERIFY_WITH_TIMEOUT(WindowStartupTestAccess::ready(*w),30000);
    auto click=[&](QString id){return P::click(w,id);};auto prefs=[&]{return readJson(data.path()+"/native-ui.json");};
    auto url=[&](QString id,QString scheme){
        int old=recorder.count;const auto ok=click(id)&&recorder.count==old+1&&recorder.opened.scheme()==scheme;
        P::record({{"url",id},{"scheme",scheme},{"intercepted",ok}});return ok;
    };
    P::page("14");QVERIFY(P::go(w,"settings"));QVERIFY(click("常规与快捷键"));
    auto language=P::visible<QComboBox>(w,"uiLanguage");QVERIFY(language);
    QVERIFY(click("收起设置"));QVERIFY(click("展开设置"));
    auto tone=P::visible<QComboBox>(w,"lightTone");QVERIFY(tone);
    const QList<QPair<QString,QString>> palettes{{"green","#245744"},{"blue","#3269e8"},{"violet","#6746be"},{"green","#245744"}};
    for(const auto &scheme:palettes){
        const int pos=tone->findData(scheme.first);QVERIFY(pos>=0);
        QVERIFY(P::choose(tone,pos));
        QCOMPARE(prefs()["light_tone"].toString(),scheme.first);
        QCOMPARE(prefs()["theme"].toString(),QString("light"));
        QCOMPARE(qApp->palette().color(QPalette::Highlight),QColor(scheme.second));
        QCOMPARE(qApp->palette().color(QPalette::Window),QColor(scheme.first=="green"?"#f4f5f1":"#f6f7fa"));
    }
    for(auto label:QStringList{"浅色","使用系统设置","深色"}){
        auto b=P::button(w,label);QVERIFY(b);QVERIFY(P::hit(b,label,QPoint(10,b->height()/2)));QVERIFY(b->isChecked());
    }
    QCOMPARE(prefs()["light_tone"].toString(),QString("green"));
    QCOMPARE(qApp->palette().color(QPalette::Window),QColor("#0e111b"));
    QCOMPARE(qApp->palette().color(QPalette::Highlight),QColor("#7351c9"));
    QCOMPARE(prefs()["theme"].toString(),QString("dark"));QVERIFY(P::choose(language,0));QCOMPARE(prefs()["language"].toString(),QString("zh_CN"));
    auto tabs=P::visible<QTabBar>(w,"shortcutScope");QVERIFY(P::tab(tabs,1));QVERIFY(P::tab(tabs,0));
    QVERIFY(url("打开目录","file"));auto backup=data.path()+"/ui-backup.json";
    QVERIFY(P::picker(w,"导出界面配置",backup,true));QCOMPARE(readJson(backup)["language"],prefs()["language"]);
    for(auto route:QStringList{"消息通知","角色配置","编辑游戏快捷键","中断恢复","版本与更新","日志与诊断"}){
        QVERIFY(click(route));QVERIFY(!language->isVisible());QVERIFY(P::go(w,"settings"));
        if(!language->isVisible())QVERIFY(click("常规与快捷键"));
    }
    P::page("15");QVERIFY(click("运行日志与诊断"));
    for(auto text:QStringList{"QAFIND normal","QAFIND 错误 error","QAFIND 警告 warning","QAFIND 切入事件"})WindowStartupTestAccess::appendLog(*w,text);
    auto severity=w->findChild<QComboBox*>("logSeverity");
    for(auto label:QStringList{"信息","异常","警告","错误","切入事件","全部"}){
        QVERIFY(click(label));QVERIFY(P::button(w,label)->isChecked());QVERIFY(severity);
        QCOMPARE(severity->currentIndex(),QStringList({"全部","信息","异常","警告","错误","切入事件"}).indexOf(label));
    }
    auto search=P::visible<QLineEdit>(w,"logSearch");QVERIFY(P::type(search,"QAFIND"));
    QTRY_VERIFY_WITH_TIMEOUT(P::button(w,"logNext")->isEnabled(),2000);QVERIFY(click("logNext"));QVERIFY(click("logPrevious"));
    QVERIFY(click("自动滚动"));QVERIFY(P::boundary(w,"logCopy","copy"));
    const auto out=data.path()+"/QA.log";QVERIFY(P::picker(w,"导出当前日志",out,true));QFile log(out);
    QVERIFY(log.open(QIODevice::ReadOnly));QVERIFY(log.readAll().contains("QAFIND"));
    auto health=data.path()+"/health.json";QVERIFY(P::picker(w,"导出设备诊断 · JSON",health,true));QVERIFY(!readJson(health).isEmpty());
    QVERIFY(url("打开日志目录","file"));QVERIFY(click("采集诊断"));QVERIFY(!search->isVisible());
    P::page("16");QVERIFY(P::go(w,"settings"));QVERIFY(click("更新与关于"));
    auto about=P::visible<QTabBar>(w,"aboutResources");QVERIFY(about);
    for(int i=0;i<about->count();++i)QVERIFY(P::tab(about,i));
    auto automatic=P::button(w,"autoCheckAppUpdates");auto preview=P::button(w,"includePreviewUpdates");QVERIFY(automatic&&preview);
    for(auto key:QStringList{"autoCheckAppUpdates","includePreviewUpdates"}){
        auto b=P::button(w,key);auto previous=b->isChecked();QVERIFY(P::hit(b,key,QPoint(8,b->height()/2)));
        QCOMPARE(b->isChecked(),!previous);QCOMPARE(prefs()[key=="autoCheckAppUpdates"?"check_app_updates":"preview_app_updates"].toBool(),!previous);
    }
    QVERIFY(P::boundary(w,"checkAppUpdates","updates"));QVERIFY(url("openProfileDirectory","file"));QVERIFY(url("项目说明","file"));
    QVERIFY(url("projectGithub","https"));QVERIFY(url("contactAuthor","mailto"));QVERIFY(P::boundary(w,"copyAuthorEmail","copy"));
    auto path=data.path()+"/guide.json";writeJson(path,{{"schema",1},{"tacet",QJsonArray{"A","B","C"}}});
    QVERIFY(P::picker(w,"更新本地 F2 资源目录",path,false,QMessageBox::Yes));QCOMPARE(prefs()["f2_guide"].toObject()["tacet"].toArray().size(),3);
    QVERIFY(click("查看运行诊断"));QVERIFY(search->isVisible());
}
