#include "review_boundary.hpp"
#include "aurora.hpp"
#include "light_tone.hpp"
#include "axis_video.hpp"
#include "axis_diagnostics.hpp"
#include "axis_review_tools.hpp"
#include "pedestal.hpp"
#include "runtime/axis_recorder.hpp"
#include "runtime/axis_video_writer.hpp"
#include "runtime/axis_task_trace.hpp"
#include <QProcess>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include <QCheckBox>
#include <QSet>
#include <QJsonDocument>
#include <QDateTime>
#include <QFileInfo>
#include <QPainter>
#include <QMouseEvent>

namespace okww {
namespace {
// The picker never installs a file into logs or executes anything in the JSON.
// Only accept the recorder's object shape, not a script or an arbitrary export.
QJsonObject openAxisRecord(const QString &path,QString &error) {
    constexpr qint64 maxBytes=16*1024*1024;
    const auto local=[](const QString &name){
        return !name.isEmpty()&&!QDir::fromNativeSeparators(name).startsWith("//");
    };
    const QFileInfo info(path);
    if(!local(path)||info.suffix().compare("json",Qt::CaseInsensitive)!=0||
       !info.isFile()||!local(info.canonicalFilePath())){
        error="请选择本机的跑轴 JSON 文件。";return {};
    }
    QFile file(info.canonicalFilePath());
    if(!file.open(QIODevice::ReadOnly)){error="无法读取该跑轴文件。";return {};}
    const auto bytes=file.read(maxBytes+1);
    if(bytes.size()>maxBytes){error="文件超过 16 MiB，请选择单局记录。";return {};}
    auto run=QJsonDocument::fromJson(bytes).object();
    const auto events=run["events"].toArray();
    if(!run["events"].isArray()||events.size()>runtime::AxisRunRecorder::MaxEvents+1||
       (run.contains("party")&&(!run["party"].isArray()||run["party"].toArray().size()>3))||
       std::none_of(events.cbegin(),events.cend(),[](const QJsonValue &v){
           const auto e=v.toObject();
           return e["type"].isString()&&e.contains("t");
       })){
        error="记录格式不符：需要单局 events 数组及 type、t 字段。";return {};
    }
    run["path"]=file.fileName();
    run["_temporary"]=true;
    return run;
}

QString eventTypeLabel(const QString &type) {
    static const QHash<QString,QString> labels{
        {"switch","切换角色"}, {"combat_start","战斗开始"}, {"combat_end","战斗结束"},
        {"f_grace_start","F 后保护开始"}, {"f_grace_end","F 后保护结束"},
        {"interrupt","打断"}, {"interrupted","打断"}, {"error","错误"}, {"timeout","超时"},
        {"skill_input","技能按键"}, {"key_input","按键操作"}, {"mouse_input","鼠标操作"},
        {"wheel_input","滚轮"}, {"release_all","释放输入"}, {"screen_read","读屏"},
        {"lap_start","圈次开始"}, {"lap_end","圈次结束"}, {"segment_start","角色片段开始"},
        {"segment_end","角色片段结束"}, {"frame_evidence","原始画面"}, {"frame_skipped","原图未保存"},
        {"log","战斗日志"}, {"challenge_result","结算结果"},
    };
    return labels.value(type,type.isEmpty() ? QString("未标记事件") : type);
}

class AxisReplay final : public QWidget {
    QJsonObject run_;
    axis::Frame video_;
    QImage evidence_;
    QString evidenceStamp_;
    bool attached_=false;
    double position_ = 0;
    QHash<QString,QString> ids_, names_;
    QVector<QPair<double,int>> switches_;
    QString root_;
    static QJsonObject loadObject(const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
    }
  public:
    explicit AxisReplay(QString root, QWidget *parent=nullptr) : QWidget(parent), root_(std::move(root)) {
        setObjectName("axisReplay"); setMinimumHeight(150);
        const auto catalog=loadObject(root_+"/native/resources/catalog.json")["characters"].toArray();
        for(const auto &value:catalog) {
            const auto item=value.toObject(); const auto id=item["id"].toString();
            if(!id.isEmpty()) { ids_[id.toCaseFolded()]=id; names_[id.toCaseFolded()]=item["name"].toString(id); }
        }
        const auto definitions=loadObject(root_+"/native/resources/characters.json")["characters"].toArray();
        for(const auto &value:definitions) {
            const auto item=value.toObject(); const auto id=item["class"].toString();
            const auto known=ids_.value(id.toCaseFolded());
            if(known.isEmpty()) continue;
            QStringList keys{item["canonical"].toString()};
            for(const auto &name:item["templates"].toArray()) keys.append(name.toString());
            for(const auto &key:keys) if(!key.isEmpty()) { ids_[key.toCaseFolded()]=known; names_[key.toCaseFolded()]=names_.value(id.toCaseFolded()); }
        }
    }
    QString displayName(const QString &recorded) const {
        if(recorded.trimmed().isEmpty() || recorded.compare("unknown",Qt::CaseInsensitive)==0) return "未识别角色";
        return names_.value(recorded.toCaseFolded(),recorded);
    }
    QPixmap portrait(const QString &who)const{return classic::characterPortrait(root_,ids_.value(who.toCaseFolded()));}
    void setRun(const QJsonObject &run,const axis::Review &review) {
        run_=run; int mapped=0;
        switches_.clear();
        const auto events=run["events"].toArray();
        for(const int i:review.order){
            const auto event=events[i].toObject();
            const int target=event["to"].toInt();
            if(event["type"]=="switch")
                switches_.append({review.times[i],target>0?target-1:-1});
            else if(event["type"]=="segment_start" && event["slot"].toInt()>0)
                switches_.append({review.times[i], event["slot"].toInt()-1});
        }
        for(const auto &value:run_["party"].toArray()) {
            const auto id=ids_.value(value.toString().toCaseFolded());
            if(!id.isEmpty() && !classic::characterPortrait(root_,id).isNull()) ++mapped;
        }
        setProperty("axisPortraitCount",mapped); update();
    }
    void setPosition(double value) { position_=value; update(); }
    void showEvidence(QImage picture={}, QString stamp={}) {
        evidence_ = std::move(picture); evidenceStamp_ = std::move(stamp);
        setProperty("axisHasEvidence",!evidence_.isNull()); update();
    }
    void setVideo(bool linked, const axis::Frame &frame) {attached_=linked; video_=frame; update();}
  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const bool dark=palette().color(QPalette::Window).lightness()<128;
        QLinearGradient bg(rect().topLeft(),rect().bottomRight());
        bg.setColorAt(0,dark?QColor("#121727"):QColor(controls::day().surface));
        bg.setColorAt(1,dark?QColor("#282044"):QColor(controls::day().hover));
        p.setPen(Qt::NoPen); p.setBrush(bg); p.drawRoundedRect(rect().adjusted(1,1,-1,-1),10,10);
        if(!evidence_.isNull()) {
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            const auto size=evidence_.size().scaled(width()-2,height()-30,Qt::KeepAspectRatio);
            p.drawImage(QRect((width()-size.width())/2,(height()-28-size.height())/2,size.width(),size.height()),evidence_);
            p.setPen(palette().color(QPalette::Text));
            p.drawText(QRect(8,height()-27,width()-16,24),Qt::AlignCenter,evidenceStamp_);
            return;
        }
        if(attached_){
            if(video_.image.isNull()){
                p.setPen(palette().color(QPalette::Text));
                p.drawText(rect().adjusted(15,10,-15,-10),Qt::AlignCenter|Qt::TextWordWrap,video_.message);
            }else{
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                const auto size=video_.image.size().scaled(width()-2,height()-2,Qt::KeepAspectRatio);
                p.drawImage(QRect((width()-size.width())/2,(height()-size.height())/2,size.width(),size.height()),video_.image);
            }
            return;
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if(dark){
            QRadialGradient background(width()/2.,height()*.65,width()*.61);
            background.setColorAt(0,QColor("#2b2952"));background.setColorAt(.75,QColor("#12182c"));background.setColorAt(1,QColor("#0b101b"));
            p.fillRect(rect().adjusted(1,1,-1,-1),background);
            p.setPen(QPen(QColor(114,124,205,37),1));
            for(int i=0;i<21;++i){
                const double x=width()*(i-10)/13.;
                p.drawLine(QPointF(width()*.5+x*.13,height()*.48),QPointF(width()*.5+x,height()));
            }
            for(int j=1;j<14;++j){
                auto offset=height()*(.48+.52*j*j/196.);
                p.drawLine(QPointF(0,offset),QPointF(width(),offset));
            }
            for(int i=0;i<95;++i){
                auto x=(113*i+43)%qMax(1,width()),y=(127*i+17)%qMax(1,height());
                p.setPen(QPen(QColor(182,162,255,32+(i*83)%90),.7+i%3*.4));p.drawPoint(x,y);
            }
            p.setPen(QColor("#555485"));p.setBrush(QColor(16,21,42,195));p.drawRoundedRect(QRect(12,10,176,26),7,7);
        }
        p.setPen(dark?QColor("#cbc4ef"):QColor(controls::day().muted));
        p.drawText(QRectF(21,11,width()-38,23),Qt::AlignLeft|Qt::AlignVCenter,"事件回放  ·  未关联本地录像");
        const auto party=run_["party"].toArray();
        if(party.isEmpty()) {
            p.setPen(palette().color(QPalette::Text));
            p.drawText(rect().adjusted(12,30,-12,-10),Qt::AlignCenter,
                       run_.isEmpty()?"暂无战斗记录。点击上方「打开 JSON」复盘本地跑轴文件。":"该记录没有队伍信息，事件仍可在下方查看");
            return;
        }
        const auto after=std::upper_bound(switches_.cbegin(),switches_.cend(),position_,
            [](double at,const auto &item){return at<item.first;});
        const int active=after==switches_.cbegin() ? -1 : std::prev(after)->second;
        if(active>=0&&active<party.size()){
            QRadialGradient glow(width()/2.,height()*.65,width()*.38);
            glow.setColorAt(0,QColor(148,108,254,76));glow.setColorAt(1,QColor(114,100,220,0));
            p.fillRect(rect(),glow);
            p.drawText(QRectF(16,10,width()-32,22),Qt::AlignRight|Qt::AlignVCenter,
                       QString("当前   %1 号位 · %2").arg(active+1).arg(displayName(party[active].toString())));
        }
        const int count=party.size();
        const qreal gap=14, cardWidth=std::min(195.0,(width()-40.0-gap*(count-1))/std::max(1,count));
        const qreal total=cardWidth*count+gap*(count-1), start=(width()-total)/2;
        for(int i=0;i<count;++i) {
            const qreal cardHeight=std::min(228.0,double(std::max(50,height()-62)));
            QRectF card(start+i*(cardWidth+gap),45+(height()-62-cardHeight)/2,cardWidth,cardHeight);
            p.setBrush(dark?QColor(i==active?"#3c315f":"#202438"):QColor(i==active?controls::day().tint:"#ffffff"));
            p.setPen(QPen(i==active?QColor(dark?"#a58bff":controls::day().accent):dark?QColor("#42445d"):QColor(controls::day().line),i==active?2:1));
            p.drawRoundedRect(card,9,9);
            const auto recorded=party[i].toString();
            auto portrait=aurora::theatreArt(this,ids_.value(recorded.toCaseFolded(),recorded));
            const QRectF imageArea=card.adjusted(5,8,-5,-50);
            if(!portrait.isNull() && imageArea.height()>0) {
                QSizeF size=portrait.size(); size.scale(imageArea.size(),Qt::KeepAspectRatio);
                p.drawPixmap(QRectF(imageArea.center().x()-size.width()/2,imageArea.center().y()-size.height()/2,size.width(),size.height()),portrait,QRectF(portrait.rect()));
            } else {
                p.setPen(dark?QColor("#9295ae"):QColor(controls::day().muted));
                p.drawText(imageArea,Qt::AlignCenter|Qt::TextWordWrap,"立绘待同步");
            }
            QFont font=p.font(); font.setBold(true); font.setPixelSize(14); p.setFont(font);
            p.setPen(palette().color(QPalette::Text));
            p.drawText(QRectF(card.left()+6,card.bottom()-43,card.width()-12,20),Qt::AlignCenter|Qt::TextWordWrap,displayName(recorded));
            if(i==active) { font.setBold(false); font.setPixelSize(10); p.setFont(font); p.setPen(QColor("#ae98ff")); p.drawText(card.adjusted(5,0,-5,-5),Qt::AlignBottom|Qt::AlignHCenter,"记录中的执行位置"); }
        }
    }
};
#include "axis_timeline.hpp"
}

QWidget *Window::axisPage() {
    auto page = new aurora::ResponsiveBody;
    auto outer = new QVBoxLayout(page);
    outer->setContentsMargins(16,0,16,4);outer->setSpacing(8);
    outer->addWidget(guideHeader("队伍与工坊  /  跑轴复盘","按圈次查看执行片段和读屏，点击标记定位异常","axis"));
    auto selector = aurora::row();
    auto runs = new classic::ComboBox; runs->setObjectName("axisRuns");runs->setMinimumContentsLength(12);
    runs->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto reload = new QPushButton("刷新记录"); reload->setObjectName("axisReload");
    classic::setFluentIcon(reload,"Sync");
    auto automaticVideo=new QCheckBox("自动录像");
    automaticVideo->setObjectName("axisAutoVideo");
    const auto videoOptions=runtime::AxisRunRecorder::options(data_);
    automaticVideo->setChecked(videoOptions.video);
    automaticVideo->setEnabled(videoOptions.enabled);
    automaticVideo->setToolTip("用采集卡画面录制本段战斗；不录桌面或声音。未手动保存时，新录像会替换上一段。");
    auto saveVideo=new QPushButton("保存录像");
    saveVideo->setObjectName("axisSaveVideo");classic::setFluentIcon(saveVideo,"Save");
    saveVideo->setToolTip("保留当前录像和跑轴记录，以后可在本页选择回看。");
    saveVideo->setEnabled(false);
    selector->addWidget(runs,1);selector->addWidget(reload);
    auto videoActions=aurora::row();
    videoActions->addWidget(automaticVideo);videoActions->addStretch();videoActions->addWidget(saveVideo);
    auto content = aurora::row(14);
    auto main = new QVBoxLayout;
    auto stage = new QFrame; stage->setObjectName("classicCard");
    auto stageLayout = new QVBoxLayout(stage);
    auto replayTitle = new QLabel("战斗回放  ·  事件与录像"); replayTitle->setObjectName("detailTitle");
    auto captureNote = new QLabel("技能轨道显示主程序发出的按键。");
    captureNote->setProperty("caption",true);
    captureNote->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    captureNote->setMinimumWidth(0);
    auto replayHeader = new QHBoxLayout;
    replayHeader->addWidget(replayTitle); replayHeader->addStretch();
    auto display = new AxisReplay(root_);
    if(roleAtlas_)connect(roleAtlas_,&art::Archive::changed,display,[display]{display->update();});
    auto openRun=new QPushButton("打开 JSON");openRun->setObjectName("axisOpenJson");
    openRun->setToolTip("只读打开单局跑轴记录，不加入历史。刷新记录时移除临时项。");
    classic::setFluentIcon(openRun,"Folder");
    auto linkClip=new QPushButton("关联本地录像");
    linkClip->setObjectName("linkLocalClip");classic::setFluentIcon(linkClip,"Video");
    auto clip=new axis::LocalClip(page);
    auto offset=new QDoubleSpinBox;offset->setObjectName("axisOffset");offset->setDecimals(2);offset->setSingleStep(.05);offset->setRange(-3600,3600);offset->setSuffix(" s");
    offset->setAccessibleName("录像相对事件的偏移秒数");offset->setToolTip("正值让录像向后跳转，负值保留录像开头的空档。");offset->hide();
    clip->showFrame=[=](const axis::Frame &frame){
        display->setVideo(clip->linked(),frame);
        display->setProperty("hasDecodedFrame",!frame.image.isNull());
    };
    auto offsetSizing=offset->sizePolicy();offsetSizing.setRetainSizeWhenHidden(true);
    offset->setSizePolicy(offsetSizing);
    auto feedback=new QPushButton("导出反馈包");feedback->setObjectName("axisExportFeedback");
    feedback->setToolTip("仅生成本地文件。默认去除日志原文、角色名和原图。");
    replayHeader->insertWidget(1,offset);replayHeader->addWidget(captureNote,1);
    replayHeader->addWidget(openRun);replayHeader->addWidget(linkClip);replayHeader->addWidget(feedback);
    auto controls = new QHBoxLayout;
    auto play = new QPushButton("播放"); play->setObjectName("axisPlay");
    play->setProperty("primary",true);classic::setFluentIcon(play,"Play");
    auto seek = new QSlider(Qt::Horizontal); seek->setObjectName("axisSeek"); seek->setRange(0, 10000);
    auto clock = new QLabel("0.00 / 0.00 秒");clock->setObjectName("axisClock");
    clock->setMinimumWidth(clock->fontMetrics().horizontalAdvance("0000.00 / 0000.00 秒"));
    auto speed = new classic::ComboBox;speed->setObjectName("axisSpeed"); for (double v : {0.5, 1.0, 1.5, 2.0}) speed->addItem(QString::number(v) + "×", v);
    speed->setCurrentIndex(1);
    controls->addWidget(play); controls->addWidget(seek,1); controls->addWidget(clock); controls->addWidget(speed);
    stageLayout->addLayout(replayHeader); stageLayout->addWidget(display, 1); stageLayout->addLayout(controls);
    main->addWidget(stage,13);
    auto timeline = new AxisTimeline;
    auto timelineCard = new QFrame; timelineCard->setObjectName("classicCard");
    auto timelineLayout = new QVBoxLayout(timelineCard);
    auto timelineTitle = new QLabel("多轨时间轴"); timelineTitle->setObjectName("detailTitle");
    auto timelineHead=aurora::row();timelineHead->addWidget(timelineTitle);timelineHead->addStretch();
    auto grouping=new QToolButton;grouping->setText("按角色分轨");grouping->setProperty("teamSegment",true);
    grouping->setCheckable(true);grouping->setObjectName("axisByMember");grouping->setCursor(Qt::PointingHandCursor);
    grouping->setToolTip("切换按角色 / 按事件类型分轨，不改变原记录");
    timelineHead->addWidget(grouping);
    auto zoomOut=aurora::button("缩小",page,[]{});zoomOut->setObjectName("axisZoomOut");
    auto zoomIn=aurora::button("放大",page,[]{});zoomIn->setObjectName("axisZoomIn");
    auto fit=aurora::button("全局  1×",page,[]{});fit->setObjectName("axisZoomReset");
    fit->setMinimumWidth(80);
    for(auto b:{zoomOut,zoomIn,fit}){b->setProperty("chip",true);timelineHead->addWidget(b);}
    auto zoom=[=](double factor){
        timeline->magnify(factor);fit->setText(QString("全局  %1×").arg(timeline->zoom()));
        zoomIn->setEnabled(timeline->zoom()<16);zoomOut->setEnabled(timeline->zoom()>1);
        zoomOut->setToolTip(zoomOut->isEnabled()?"缩小时间轴":"当前已显示完整时间轴");
    };
    connect(zoomIn,&QPushButton::clicked,page,[zoom]{zoom(2);});
    connect(zoomOut,&QPushButton::clicked,page,[zoom]{zoom(.5);});
    connect(fit,&QPushButton::clicked,page,[zoom]{zoom(0);});
    connect(grouping,&QToolButton::toggled,page,[=](bool byMember){
        grouping->setText(byMember?"按角色分轨":"按事件分轨");timeline->setByMember(byMember);
    });
    timelineLayout->addLayout(timelineHead); timelineLayout->addWidget(timeline,1);
    main->addWidget(timelineCard,10);
    content->addLayout(main, 11);
    auto details = new QFrame; details->setObjectName("classicCard"); details->setMinimumWidth(240);
    auto side = aurora::box(details,13,6);
    auto sideTitle=aurora::row();
    sideTitle->addWidget(aurora::label("跑轴信息与操作","detailTitle"),1);
    auto settings=new QPushButton("记录设置");settings->setObjectName("axisRecordSettings");
    settings->setProperty("chip",true);settings->setToolTip("本机事件记录与采集卡原图设置，下次战斗生效。");
    sideTitle->addWidget(settings);side->addLayout(sideTitle);side->addLayout(selector);
    side->addLayout(videoActions);
    auto metrics = new QGridLayout; metrics->setSpacing(7);
    std::array<QLabel*,4> counters{};
    QList<QBoxLayout*> metricLayouts;
    const QStringList captions{"总用时","切入次数","变奏次数","记录事件"};
    for(int i=0;i<4;++i){
        auto pane=aurora::panel();auto box=aurora::box(pane,10,3);metricLayouts.append(box);
        box->addWidget(aurora::label(captions[i]));counters[i]=aurora::label("—","detailTitle");box->addWidget(counters[i]);
        metrics->addWidget(pane,i/2,i%2);
    }
    side->addLayout(metrics);
    auto reason=aurora::label("暂无历史记录");reason->setObjectName("axisStopReason");reason->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);side->addWidget(reason);
    reason->setTextFormat(Qt::PlainText);
    const auto review=std::make_shared<axis::Review>();
    auto inspect=new QTabWidget;inspect->setObjectName("axisInspector");
    inspect->setDocumentMode(true);inspect->setMinimumHeight(170);
    inspect->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    auto pane=new QWidget;auto detailsBox=aurora::box(pane,1,5);
    inspect->addTab(pane,"事件");
    auto eventInfo = new QLabel("选择记录后，可通过时间轴定位事件。"); eventInfo->setObjectName("axisEventInfo"); eventInfo->setTextFormat(Qt::PlainText);eventInfo->setWordWrap(false);
    eventInfo->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);detailsBox->addWidget(eventInfo);
    auto eventActions = new QHBoxLayout;
    auto previousEvent = new QPushButton("上一个事件"); previousEvent->setObjectName("axisPreviousEvent");
    auto nextEvent = new QPushButton("下一个事件"); nextEvent->setObjectName("axisNextEvent");
    eventActions->addWidget(previousEvent); eventActions->addWidget(nextEvent); detailsBox->addLayout(eventActions);
    auto eventList = new QListWidget; eventList->setObjectName("axisEventList");
    eventList->setAccessibleName("已记录的事件");
    eventList->setMinimumHeight(75);eventList->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
    eventList->setUniformItemSizes(true);
    eventList->setTextElideMode(Qt::ElideRight);eventList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    detailsBox->addWidget(eventList,1);
    auto reviewPane=new QWidget;auto reviewBox=aurora::box(reviewPane,1,5);
    inspect->addTab(reviewPane,"异常 · 0");
    auto legend=aurora::label("◆ 记录异常   ▲ 疑似输入中断");
    legend->setObjectName("axisLegend");legend->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    legend->setToolTip("红色菱形代表记录明示的错误或数据问题，橙色三角代表需结合录像核对的输入空档。");
    reviewBox->addWidget(legend);
    auto issues=new QListWidget;issues->setObjectName("axisIssues");
    issues->setAccessibleName("时间轴异常与待复核点");
    issues->setMinimumHeight(54);issues->setUniformItemSizes(true);
    issues->setStyleSheet("QListWidget#axisIssues {padding:3px;border-radius:8px;}"
                          "QListWidget#axisIssues::item {min-height:23px; padding:3px 6px; margin:1px 0;}");
    issues->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    issues->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);issues->setTextElideMode(Qt::ElideRight);
    reviewBox->addWidget(issues,1);
    auto findingInfo=new QPlainTextEdit;
    findingInfo->setObjectName("axisIssueInfo");findingInfo->setAccessibleName("定位依据");
    findingInfo->setReadOnly(true);findingInfo->setFrameShape(QFrame::NoFrame);
    findingInfo->setStyleSheet("QPlainTextEdit#axisIssueInfo { border:0; padding:0; background:transparent; }");
    findingInfo->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    findingInfo->document()->setDocumentMargin(1);
    findingInfo->setFixedHeight(qMax(65,3*findingInfo->fontMetrics().lineSpacing()+10));
    reviewBox->addWidget(findingInfo);
    auto step=aurora::row();
    auto prevMark=new QPushButton("上一处");prevMark->setObjectName("axisPreviousIssue");
    auto nextMark=new QPushButton("下一处");nextMark->setObjectName("axisNextIssue");
    step->addWidget(prevMark);step->addWidget(nextMark);reviewBox->addLayout(step);
    auto evidencePane = new QWidget; auto evidenceBox = aurora::box(evidencePane,1,5);
    inspect->addTab(evidencePane,"圈次与证据");
    auto filter = new classic::ComboBox; filter->setObjectName("axisEvidenceFilter");
    filter->setAccessibleName("按圈次或证据类别筛选");
    for (const auto &label : QStringList{"每圈与角色片段","读屏结果","原始画面","战斗日志与中断","输入与切换"})
        filter->addItem(label);
    auto evidenceList = new QListWidget; evidenceList->setObjectName("axisEvidenceList");
    evidenceList->setUniformItemSizes(true);evidenceList->setMinimumHeight(51);
    evidenceList->setTextElideMode(Qt::ElideRight); evidenceList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    evidenceList->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    auto evidenceDetail = new QPlainTextEdit; evidenceDetail->setObjectName("axisEvidenceDetail");
    evidenceDetail->setReadOnly(true);evidenceDetail->setFrameShape(QFrame::NoFrame);
    evidenceDetail->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    evidenceDetail->setStyleSheet("QPlainTextEdit#axisEvidenceDetail {border:0;padding:0;}");
    evidenceDetail->document()->setDocumentMargin(1);
    evidenceDetail->setFixedHeight(qMax(58,3*evidenceDetail->fontMetrics().lineSpacing()+8));
    evidenceDetail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    evidenceBox->addWidget(filter);evidenceBox->addWidget(evidenceList,1);evidenceBox->addWidget(evidenceDetail);
    auto raw = new QPlainTextEdit; raw->setObjectName("axisEventJson"); raw->setReadOnly(true);
    inspect->addTab(raw,"JSON");
    auto taskPane=new QWidget;auto taskBox=aurora::box(taskPane,1,5);
    taskPane->setObjectName("axisTaskDiagnostics");
    inspect->addTab(taskPane,"任务状态");
    auto traceFiles=new classic::ComboBox;traceFiles->setObjectName("axisTaskTrace");
    traceFiles->setAccessibleName("选择任务状态记录");taskBox->addWidget(traceFiles);
    auto traceRows=new QListWidget;traceRows->setObjectName("axisTaskTraceRows");traceRows->setTextElideMode(Qt::ElideRight);
    traceRows->setUniformItemSizes(true);traceRows->setMinimumHeight(56);taskBox->addWidget(traceRows,1);
    auto probeBar=aurora::row(5);
    auto probeMode=new classic::ComboBox;probeMode->setObjectName("axisOfflineMode");
    probeMode->addItem("战斗判定","");probeMode->addItem("深塔编队","tower-formation");
    probeMode->addItem("深塔返回","tower-return");probeMode->addItem("矩阵编队","matrix");
    probeMode->addItem("海墟配队","sea");probeMode->addItem("海墟地图","sea-map");
    probeMode->addItem("海墟信物","sea-picker");
    auto probeVideo=new QPushButton("验当前帧");probeVideo->setObjectName("axisOfflineCurrent");
    probeVideo->setToolTip("用当前版本读跑轴录像的这一帧，不连接游戏，也不发送键鼠指令。");
    auto probeFile=new QPushButton("验本机图片");probeFile->setObjectName("axisOfflineFile");
    probeBar->addWidget(probeMode,1);probeBar->addWidget(probeVideo);probeBar->addWidget(probeFile);
    taskBox->addLayout(probeBar);
    auto taskDetails=new QPlainTextEdit;taskDetails->setObjectName("axisTaskTraceDetails");taskDetails->setReadOnly(true);
    taskDetails->setFixedHeight(63);taskDetails->setPlaceholderText("选择状态查看详情；离线识别不会替代实机流程。");
    taskBox->addWidget(taskDetails);
    side->addWidget(inspect,1);
    raw->setMinimumHeight(75);raw->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
    auto actions=aurora::row();auto copyRun=new QPushButton("复制本局 JSON");copyRun->setObjectName("axisCopy");
    copyRun->setProperty("primary",true);classic::setFluentIcon(copyRun,"Copy");actions->addWidget(copyRun,1);
    auto folder=aurora::button("打开记录目录",page,[this]{
        const auto path=runtime::AxisRunRecorder::directory(data_);
        if(!QDir().mkpath(path)||!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))log("打开跑轴记录目录失败。");
    },"Folder");
    actions->addWidget(folder);side->addLayout(actions);
    content->addWidget(details,4); outer->addLayout(content,1);
    page->adjust=[=](bool compact) {
        for(auto layout:metricLayouts){
            layout->setDirection(compact?QBoxLayout::LeftToRight:QBoxLayout::TopToBottom);
            layout->setContentsMargins(9,compact?5:10,9,compact?5:10);
        }
        eventList->setMinimumHeight(compact?57:75);raw->setMinimumHeight(compact?57:75);
        side->setSpacing(compact?5:6);
        captureNote->setVisible(!compact);
    };
    auto timer = new QTimer(page); timer->setInterval(50);
    auto elapsed = std::make_shared<QElapsedTimer>();
    auto current = std::make_shared<double>(0.0);
    auto selectedRun = std::make_shared<QJsonObject>();
    auto managedClip = std::make_shared<QString>();
    auto updateManagedClip=[=,this](bool force){
        const auto path=selectedRun->value("path").toString();
        bool pinned=false;
        const auto resolved=selectedRun->value("_temporary").toBool()?QString{}:
            runtime::AxisVideoWriter::clip(data_,path,&pinned);
        saveVideo->setEnabled(!resolved.isEmpty()&&!pinned);
        saveVideo->setText(pinned?"录像已保存":"保存录像");
        if(!force&&*managedClip==resolved)return;
        if(!force&&managedClip->isEmpty()&&clip->linked())return; // user's manually associated clip
        *managedClip=resolved;
        clip->replace(resolved);
        offset->setValue(0);offset->setVisible(!resolved.isEmpty());
        linkClip->setText(resolved.isEmpty()?"关联本地录像":"解除录像关联");
    };
    auto selectedEvent = std::make_shared<int>(-1);
    auto traceFingerprint=std::make_shared<QByteArray>();
    auto fillTrace=[=,this]{
        const auto id=traceFiles->currentData().toString();
        const auto trace=runtime::AxisTaskTrace::read(data_,id);
        const auto fingerprint=QJsonDocument(trace).toJson(QJsonDocument::Compact);
        if(*traceFingerprint==fingerprint)return;
        *traceFingerprint=fingerprint;
        const int cursor=traceRows->currentRow();
        QSignalBlocker quiet(traceRows);
        traceRows->clear();
        for(const auto &part:trace["events"].toArray()){
            const auto row=part.toObject();
            const auto time=row["t"].toDouble(-1.);
            if(time<0||!std::isfinite(time))continue;
            auto label=new QListWidgetItem(QString("%1s · %2：%3").arg(time,0,'f',1)
                .arg(row["key"].toString(),row["detail"].toString()),traceRows);
            label->setData(Qt::UserRole,row);label->setToolTip(Qt::convertFromPlainText(label->text()));
        }
        if(cursor>=0&&cursor<traceRows->count())traceRows->setCurrentRow(cursor);
    };
    auto refreshTrace=[=,this](bool preferAxis){
        const auto previous=traceFiles->currentData().toString();
        const auto chosen=preferAxis?selectedRun->value("task_trace_id").toString():previous;
        const auto ids=runtime::AxisTaskTrace::recent(data_);
        QStringList shown;
        for(int i=0;i<traceFiles->count();++i)shown<<traceFiles->itemData(i).toString();
        if(ids!=shown){
            const QSignalBlocker guard(traceFiles);
            traceFiles->clear();
            for(const auto &id:ids){
                const auto capture=runtime::AxisTaskTrace::read(data_,id);
                const auto date=QDateTime::fromString(capture["started_at"].toString(),Qt::ISODateWithMs);
                const auto mode=capture["task"].toString();
                const auto name=mode=="TowerTask"?"深塔":mode=="MatrixTask"?"矩阵":"海墟";
                traceFiles->addItem(date.toString("MM/dd HH:mm:ss")+" · "+name,id);
            }
        }
        const auto preferred=traceFiles->findData(chosen);
        traceFiles->setCurrentIndex(preferred>=0?preferred:traceFiles->count()?0:-1);
        fillTrace();
    };
    connect(traceFiles,&QComboBox::currentIndexChanged,page,[=](int){fillTrace();});
    auto taskWatch=new QTimer(page);taskWatch->setInterval(1250);
    connect(taskWatch,&QTimer::timeout,page,[=]{if(taskPane->isVisible())refreshTrace(false);});
    taskWatch->start();
    auto listEvidence = [=] {
        const QSignalBlocker guard(evidenceList);
        evidenceList->clear();
        const int kind = filter->currentIndex();
        const auto events=selectedRun->value("events").toArray();
        for(int index=0;index<events.size();++index) {
            const auto item=events[index].toObject();
            const auto type=item["type"].toString();
            bool match = false;
            switch(kind) {
            case 0: match=type=="lap_start" || type=="lap_end" || type=="segment_start";break;
            case 1: match=type=="screen_read" || type=="challenge_result";break;
            case 2: match=type=="frame_evidence" || type=="frame_skipped";break;
            case 3: match=type=="log" || type=="interrupt" || type=="interrupted" || type=="timeout" || type=="error";break;
            case 4: match=type.endsWith("_input") || type=="switch" || type=="release_all";break;
            }
            if (!match) continue;
            const auto t=review->times.value(index,-1.);
            const auto detail=axis::describeEvent(item,eventTypeLabel(type));
            const auto stamp=t<0?QString("时间无效"):QString("%1 s").arg(t,0,'f',3);
            auto row=new QListWidgetItem(stamp+"   "+detail,evidenceList);
            row->setData(Qt::UserRole,index);
            row->setToolTip(Qt::convertFromPlainText(detail));
        }
        const QStringList hints{"按首位角色切出后再次执行分圈。末圈未返回时不标为完成。",
            "读屏仅列已有观测。重复结果会合并，未知不等于否。",
            "点击查看采集卡原图。每局最多 6 张，需在记录设置中开启。",
            "日志仅来自本段战斗。导出反馈时会移除原文。",
            "按键表示主程序已发出操作，不表示技能命中。"};
        const auto hint=hints.value(kind);
        evidenceDetail->setPlainText((evidenceList->count()?QString("%1 条 · ").arg(evidenceList->count()):QString("本局无此记录。"))+hint);
        evidenceDetail->setToolTip(Qt::convertFromPlainText(evidenceDetail->toPlainText()));
    };
    auto showEvent = [=](int index) {
        const auto events=(*selectedRun)["events"].toArray();
        *selectedEvent = index>=0 && index<events.size() ? index : -1;
        timeline->setSelected(*selectedEvent);
        if(eventList->currentRow()!=*selectedEvent) {
            const QSignalBlocker blocker(eventList);
            eventList->setCurrentRow(*selectedEvent);
        }
        previousEvent->setEnabled(*selectedEvent>0);
        previousEvent->setToolTip(previousEvent->isEnabled()?"跳转至上一个事件":"已在事件列表起点");
        nextEvent->setEnabled(!events.isEmpty() && *selectedEvent+1<events.size());
        nextEvent->setToolTip(nextEvent->isEnabled()?"跳转至下一个事件":"已到最后一个事件或尚无记录");
        if (*selectedEvent<0) { eventInfo->setText("当前时间没有事件"); raw->clear(); return; }
        const auto item=events[*selectedEvent].toObject();
        const auto type=item["type"].toString();
        QString actor=item["to_name"].toString();
        if(actor.isEmpty()) actor=item["character"].toString();
        if(actor.isEmpty() && type=="switch") {
            const auto party=(*selectedRun)["party"].toArray();
            const int target=item["to"].toInt();
            const int slot=target>0?target-1:-1;
            if(slot>=0 && slot<party.size()) actor=party[slot].toString()+"（队伍槽位）";
        }
        if(actor.isEmpty()) actor="未记录";
        if(actor!="未记录") {
            const auto suffix=QString("（队伍槽位）");
            const bool slot=actor.endsWith(suffix);
            if(slot) actor.chop(suffix.size());
            actor=display->displayName(actor)+(slot?suffix:QString{});
        }
        const auto t=review->times.value(*selectedEvent,-1.);
        const auto when=t<0 ? QString("无效时间戳") : QString("%1 秒").arg(t,0,'f',2);
        const auto detailText=axis::describeEvent(item,eventTypeLabel(type)).simplified();
        const auto textLabel=eventInfo->fontMetrics().elidedText(detailText,Qt::ElideRight,qMax(180,details->width()-84));
        const auto lap=item["lap"].toInt();
        eventInfo->setText(QString("时间：%1%2\n类型：%3\n角色：%4")
            .arg(when,lap>0?QString("  ·  第 %1 圈").arg(lap):QString{},textLabel,actor));
        eventInfo->setToolTip(Qt::convertFromPlainText(detailText));
        const auto text=QString::fromUtf8(QJsonDocument(item).toJson(QJsonDocument::Indented));
        if(raw->toPlainText()!=text) raw->setPlainText(text);
    };
    auto updatePosition = [=](double seconds) {
        if(display->property("axisHasEvidence").toBool())display->showEvidence();
        const double duration=review->duration;
        *current = std::clamp(seconds, 0.0, duration);
        QSignalBlocker block(seek);
        seek->setValue(duration > 0 ? int(*current / duration * 10000) : 0);
        clock->setText(QString("%1 / %2 秒").arg(*current,0,'f',2).arg(duration,0,'f',2));
        timeline->setPosition(*current);
        display->setPosition(*current);clip->seek(*current+offset->value());
        showEvent(review->eventAt(*current));
    };
    connect(traceRows,&QListWidget::itemClicked,page,[=](QListWidgetItem *item){
        const auto row=item->data(Qt::UserRole).toJsonObject();
        auto detail=row["key"].toString()+"："+row["detail"].toString()+
            "（任务 "+QString::number(row["t"].toDouble(),'f',2)+" 秒，采集帧 "+row["frame"].toString()+"）";
        const auto time=row["t"].toDouble()-selectedRun->value("task_trace_offset").toDouble();
        if(traceFiles->currentData().toString()==selectedRun->value("task_trace_id").toString()&&
           time>=0.&&time<=review->duration){
            timer->stop();play->setText("播放");updatePosition(time);
        }else detail+=" · 此状态不在当前战斗录像范围内";
        taskDetails->setPlainText(detail);
    });
    auto probe=new QProcess(page);
#ifdef Q_OS_WIN
    probe->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args){args->flags|=CREATE_NO_WINDOW;});
#endif
    auto runProbe=[=,this](const QString &file,bool video){
        if(file.isEmpty()||probe->state()!=QProcess::NotRunning)return;
        const QString cli=root_+"/native_runtime_check.exe";
        if(!QFileInfo(cli).isFile()){taskDetails->setPlainText("找不到同版本离线识别器。");return;}
        QStringList args{"--root",root_,"--models",root_+"/assets/ocr/ppocrv6-small"};
        if(video) args<<QStringList{"--video",file,"--video-at",QString::number(qMax(0.,*current+offset->value()),'f',3)};
        else args<<QStringList{"--image",file};
        if(const auto mode=probeMode->currentData().toString();!mode.isEmpty())args<<QStringList{"--raid-screen-probe",mode};
        else args<<QStringList{"--combat","--combat-entry"};
        taskDetails->setPlainText("正在用本机新版离线识别，不连接采集或键鼠…");
        probeVideo->setEnabled(false);probeFile->setEnabled(false);
        const int ticket=probe->property("axisProbeTicket").toInt()+1;
        probe->setProperty("axisProbeTicket",ticket);
        probe->start(cli,args);
        QTimer::singleShot(20000,probe,[probe,ticket]{
            if(probe->property("axisProbeTicket").toInt()==ticket&&probe->state()!=QProcess::NotRunning)
                probe->kill();
        });
    };
    connect(probeVideo,&QPushButton::clicked,page,[=]{
        if(clip->source().isEmpty()){taskDetails->setPlainText("先选择有录像的跑轴记录，或关联一段本地录像。");return;}
        timer->stop();play->setText("播放");runProbe(clip->source(),true);
    });
    connect(probeFile,&QPushButton::clicked,page,[=]{
        const auto file=qApp->property("offlineReview").toBool()?qApp->property("reviewOfflineProbeFile").toString():
            QFileDialog::getOpenFileName(page,"选择本机复现图片",{},"画面 (*.png *.jpg *.jpeg *.webp *.bmp)");
        if(!file.isEmpty()){timer->stop();play->setText("播放");runProbe(file,false);}
    });
    connect(probe,&QProcess::errorOccurred,page,[=](QProcess::ProcessError error){
        if(error==QProcess::FailedToStart){
            probeFile->setEnabled(true);probeVideo->setEnabled(true);
            taskDetails->setPlainText("离线识别器无法启动。");
        }
    });
    connect(probe,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),page,[=](int exit,QProcess::ExitStatus state){
        probeFile->setEnabled(true);probeVideo->setEnabled(true);
        const auto result=QJsonDocument::fromJson(probe->readAllStandardOutput()).object();
        if(state!=QProcess::NormalExit||exit!=0||!result["ok"].toBool()||
           !result.contains("hardware_input_sent")||result["hardware_input_sent"].toBool()){
            taskDetails->setPlainText("离线识别未通过："+result["error"].toString("没有有效报告"));
            taskDetails->setProperty("axisProbeOk",false);return;
        }
        QJsonObject brief;
        for(const auto &key:QStringList{"video_seconds","source_size","image_size","enlarged_for_probe",
            "combat","tower_team_known","tower_team","tower_return_overview","tower_roster_thumb",
            "tower_search_first_step","raid_rows","map_cards","selector_title","has_carry"})
            if(result.contains(key))brief[key]=result[key];
        taskDetails->setPlainText("离线识别完成，未发键鼠。\n"+
            QString::fromUtf8(QJsonDocument(brief).toJson(QJsonDocument::Indented))+
            (result["enlarged_for_probe"].toBool()?"低分辨率录像已放大；小图标或文字请用原始报错帧复验。":""));
        taskDetails->setProperty("axisProbeOk",true);
    });
    connect(inspect,&QTabWidget::currentChanged,page,[=](int){if(inspect->currentWidget()==taskPane)refreshTrace(true);});
    auto selectRun = [=](int index,double position) {
        timer->stop(); play->setText("播放");
        const auto previousPath=selectedRun->value("path").toString();
        *selectedRun = index<0 ? QJsonObject{} : runs->itemData(index).toJsonObject();
        if(index>=0 && !selectedRun->contains("events")){
            const auto path=selectedRun->value("path").toString();
            *selectedRun=runtime::AxisRunRecorder::loadRun(path);
            if(selectedRun->isEmpty()) index=-1;
            else selectedRun->insert("path",path);
        }
        updateManagedClip(selectedRun->value("path").toString()!=previousPath);
        if(taskPane->isVisible())refreshTrace(true);
        *review=axis::diagnose(*selectedRun);
        const QSignalBlocker quiet(issues);
        issues->clear();
        for(const auto &f:std::as_const(review->findings)){
            const bool gap=f.evidence==axis::Evidence::Gap;
            auto row=new QListWidgetItem((gap?QString("▲  "):QString("◆  "))+f.position()+"  "+f.title,issues);
            row->setToolTip(Qt::convertFromPlainText(f.tag()+" · "+f.detail));
            const bool dark=issues->palette().window().color().lightness()<128;
            row->setForeground(gap ? QColor(dark?"#f3c27c":"#935011") : QColor(dark?"#f7a3ae":"#b02944"));
            row->setData(Qt::UserRole,f.event);
            row->setData(Qt::UserRole+1,f.at);
        }
        prevMark->setEnabled(false);nextMark->setEnabled(issues->count()>0);
        inspect->setTabText(1,QString("异常 · %1").arg(issues->count()));
        inspect->setCurrentIndex(issues->count()?1:0);
        findingInfo->setPlainText(index<0?"暂无记录":issues->count()?
            "选择一项暂停并定位。缺少可靠时间的记录只显示详情，不移动播放头。":
            "未检出可定位的记录异常。按键不代表技能已成功施放。");
        findingInfo->setToolTip({});
        copyRun->setEnabled(index>=0);linkClip->setEnabled(index>=0);
        feedback->setEnabled(index>=0 && !selectedRun->value("events").toArray().isEmpty());
        listEvidence();
        const auto meta=QStringList{
            QString::number(review->duration,'f',1)+" s",
            QString::number(selectedRun->value("switch_count").toInt())+" 次",
            QString::number(selectedRun->value("intro_count").toInt())+" 次",
            QString::number(selectedRun->value("events").toArray().size())+" 条"};
        for(int i=0;i<4;++i)counters[i]->setText(index<0?"—":meta[i]);
        const auto why=selectedRun->value("reason").toString();
        reason->setText(index<0?"暂无记录 · 运行后可在此复盘":why.isEmpty()?"未记录结束原因":why);
        reason->setToolTip(Qt::convertFromPlainText(reason->text()));
        const auto dropped=selectedRun->value("dropped_events").toInt();
        captureNote->setText(dropped>0 ? QString("记录达到上限，省略 %1 条事件").arg(dropped)
                                       : QString("技能轨道显示主程序发出的按键。"));
        captureNote->setToolTip(captureNote->text());
        const QSignalBlocker blocker(eventList);
        eventList->clear();
        for(const auto &value:(*selectedRun)["events"].toArray()) {
            const auto event=value.toObject();
            const auto t=review->times.value(eventList->count(),-1.);
            eventList->addItem((t<0?QString("时间无效"):QString("%1 s").arg(t,0,'f',2))+
                               "   "+axis::describeEvent(event,eventTypeLabel(event["type"].toString())));
            auto row=eventList->item(eventList->count()-1);
            row->setToolTip(Qt::convertFromPlainText(row->text()));
        }
        const auto duration=review->duration;
        play->setEnabled(duration>0); seek->setEnabled(duration>0);
        QStringList names; for(auto v:selectedRun->value("party").toArray())names<<display->displayName(v.toString());
        QVector<QPixmap> avatars;
        for(auto v:selectedRun->value("party").toArray())avatars<<display->portrait(v.toString());
        timeline->setRun(*selectedRun,names,avatars,*review);
        grouping->setChecked(timeline->byMember());grouping->setText(timeline->byMember()?"按角色分轨":"按事件分轨");
        grouping->setEnabled(index>=0);zoom(0);zoomIn->setEnabled(duration>0);fit->setEnabled(duration>0);
        display->setRun(*selectedRun,*review);updatePosition(position);
    };
    auto refresh = [=,this] {
        const auto path=(*selectedRun)["path"].toString();
        const auto previous=*current;
        const QSignalBlocker blocker(runs);
        runs->clear();
        auto records = runtime::AxisRunRecorder::listRuns(data_, 100, true);
        QSet<QString> existing;
        for(const auto &run:records)existing.insert(QFileInfo(run["path"].toString()).fileName());
        for(const auto &saved:runtime::AxisVideoWriter::savedRuns(data_)){
            const auto name=QFileInfo(saved).fileName().mid(6);
            if(existing.contains(name))continue;
            auto run=runtime::AxisRunRecorder::loadRun(saved);
            if(run.isEmpty())continue;
            run.remove("events");run["path"]=saved;records<<run;
        }
        int index=records.isEmpty() ? -1 : 0;
        bool retained=false;
        for (const auto &run : records) {
            if(!path.isEmpty() && run["path"].toString()==path) { index=runs->count(); retained=true; }
            const auto duration=run["duration"].toDouble(-1.);
            const auto span=axis::usableClock(duration)?QString::number(duration,'f',1)+" 秒":QString("时长待核");
            const auto stamp=run["started_at"].toString();
            const auto date=QDateTime::fromString(stamp,Qt::ISODateWithMs);
            const auto shortTime=date.isValid()?date.toString("MM/dd HH:mm:ss"):stamp;
            const auto name=run["task"].toString();
            const auto compactName=runs->fontMetrics().elidedText(name,Qt::ElideRight,76);
            bool pinned=false;
            const auto local=runtime::AxisVideoWriter::clip(data_,run["path"].toString(),&pinned);
            const QString marker=pinned?"已保存 · ":(!local.isEmpty()?"最近录像 · ":"");
            runs->addItem(marker+QString("%1 · %2").arg(shortTime,compactName),run);
            runs->setItemData(runs->count()-1,Qt::convertFromPlainText(stamp+" · "+run["task"].toString()+" · "+span),Qt::ToolTipRole);
        }
        runs->setCurrentIndex(index);
        selectRun(index,retained ? previous : 0);
    };
    connect(runs, &QComboBox::currentIndexChanged, page, [=](int index) { selectRun(index,0); });
    connect(reload, &QPushButton::clicked, page, refresh);
    connect(automaticVideo,&QCheckBox::toggled,page,[=,this](bool enabled){
        auto opts=runtime::AxisRunRecorder::options(data_);
        opts.video=enabled;
        if(!runtime::AxisRunRecorder::saveOptions(data_,opts)){
            const QSignalBlocker guard(automaticVideo);
            automaticVideo->setChecked(!enabled);
            QMessageBox::warning(page,"自动录像","未能保存设置，请检查配置目录权限。");
        }
    });
    connect(saveVideo,&QPushButton::clicked,page,[=,this]{
        if(runtime::AxisVideoWriter::save(data_,selectedRun->value("path").toString())){
            refresh();updateManagedClip(true);return;
        }
        updateManagedClip(false);
        QMessageBox::warning(page,"保存录像","最近录像已被替换、正在写入或无法写入保存目录，请刷新后重试。");
    });
    auto recentPoll=new QTimer(page);recentPoll->setInterval(1500);
    auto knownRecent=std::make_shared<QString>(runtime::AxisVideoWriter::latestRun(data_));
    connect(recentPoll,&QTimer::timeout,page,[=,this]{
        if(!page->isVisible())return;
        const auto recent=runtime::AxisVideoWriter::latestRun(data_);
        if(recent==*knownRecent)return;
        const bool follow=!knownRecent->isEmpty()&&!timer->isActive()&&
            QFileInfo(selectedRun->value("path").toString()).fileName()==*knownRecent&&saveVideo->text()!="录像已保存";
        *knownRecent=recent;
        if(follow)selectedRun->remove("path");
        refresh();
    });
    recentPoll->start();
    connect(play, &QPushButton::clicked, page, [=] {
        if (timer->isActive()) { timer->stop(); play->setText("播放"); return; }
        const double duration = review->duration;
        if (duration <= 0) return;
        if (*current >= duration) updatePosition(0);
        elapsed->start(); timer->start(); play->setText("暂停");
    });
    connect(timer, &QTimer::timeout, page, [=] {
        const double delta = elapsed->restart() / 1000.0 * speed->currentData().toDouble();
        updatePosition(*current + delta);
        if (*current >= review->duration) { timer->stop(); play->setText("播放"); }
    });
    connect(seek, &QSlider::valueChanged, page, [=](int value) { updatePosition(review->duration * value / 10000.0); });
    auto pauseReplay=[=]{timer->stop();play->setText("播放");};
    connect(openRun,&QPushButton::clicked,page,[=]{
        pauseReplay();
        const bool offline=qApp->property("offlineReview").toBool();
        const auto path=offline?qApp->property("reviewAxisRun").toString()
            :QFileDialog::getOpenFileName(page,"只读打开单局跑轴记录",{},"跑轴记录 (*.json)");
        if(path.isEmpty())return;
        QString error;
        const auto run=openAxisRecord(path,error);
        openRun->setProperty("axisOpenError",error);
        if(run.isEmpty()){
            if(!offline)QMessageBox::warning(page,"无法打开跑轴记录",error);
            return;
        }
        // Keep a single temporary entry. Refresh returns to the history on disk.
        const QSignalBlocker quiet(runs);
        constexpr int temporaryRole=Qt::UserRole+1;
        if(runs->count()&&runs->itemData(0,temporaryRole).toBool())runs->removeItem(0);
        runs->insertItem(0,"临时 · "+QFileInfo(path).fileName(),run);
        runs->setItemData(0,true,temporaryRole);
        runs->setItemData(0,Qt::convertFromPlainText(runs->itemText(0)),Qt::ToolTipRole);
        runs->setCurrentIndex(0);
        selectRun(0,0.);
    });
    connect(seek,&QAbstractSlider::sliderPressed,page,pauseReplay);
    connect(pages_,&QStackedWidget::currentChanged,page,[=](int){if(!page->isVisible())pauseReplay();});
    connect(linkClip,&QPushButton::clicked,page,[=]{
        pauseReplay();
        if(clip->linked()){clip->replace({});offset->setValue(0);offset->hide();linkClip->setText("关联本地录像");return;}
        const auto path=qApp->property("offlineReview").toBool()
            ?qApp->property("reviewTestClip").toString()
            :QFileDialog::getOpenFileName(page,"关联本地录像 · 只读画面，不含音频",{},"录像 (*.mp4 *.mkv *.mov *.avi)");
        if(path.isEmpty())return;
        managedClip->clear();offset->show();linkClip->setText("解除录像关联");clip->replace(path);clip->seek(*current);
    });
    connect(offset,&QDoubleSpinBox::valueChanged,page,[=](double delta){clip->seek(*current+delta);});
    connect(copyRun,&QPushButton::clicked,page,[=,this]{
        auto payload=*selectedRun;payload.remove("path");payload.remove("_temporary");
        review::copyText(QString::fromUtf8(QJsonDocument(payload).toJson()));
        log("已复制本局 JSON，可能包含日志原文。对外反馈请使用「导出反馈包」。");
    });
    timeline->seek = [=](double t){pauseReplay();updatePosition(t);};
    auto chooseEvent = [=](int index) {
        const auto events=(*selectedRun)["events"].toArray();
        if(index<0 || index>=events.size()) return;
        timer->stop(); play->setText("播放");
        const auto t=review->times.value(index,-1.);
        if(t>=0.)updatePosition(t);
        showEvent(index);
    };
    connect(settings,&QPushButton::clicked,page,[=,this]{
        pauseReplay();
        if(axis::configureRecording(page,data_)){
            const auto opts=runtime::AxisRunRecorder::options(data_);
            const QSignalBlocker guard(automaticVideo);
            automaticVideo->setEnabled(opts.enabled);automaticVideo->setChecked(opts.video);
            log("已保存跑轴记录设置，下次战斗生效。");
        }
    });
    connect(feedback,&QPushButton::clicked,page,[=,this]{
        pauseReplay();axis::exportFeedback(page,feedback,data_,*selectedRun);
    });
    connect(filter,&QComboBox::currentIndexChanged,page,[=](int){
        display->showEvidence();listEvidence();
    });
    auto chooseEvidence=[=,this](int row){
        auto entry=evidenceList->item(row);
        if(!entry)return;
        const auto index=entry->data(Qt::UserRole).toInt();
        const auto events=selectedRun->value("events").toArray();
        if(index<0 || index>=events.size())return;
        chooseEvent(index);
        const auto item=events[index].toObject();
        auto text=entry->text();
        if(item["type"]=="frame_evidence"){
            const auto image=runtime::AxisRunRecorder::evidenceImage(data_,*selectedRun,item);
            if(image.isNull())text+=" · 原图不可用或校验失败";
            else {
                const auto stamp=QString("本机原图 · %1 s · %2 × %3 · 非连续录像")
                    .arg(item["t"].toDouble(),0,'f',3).arg(image.width()).arg(image.height());
                display->showEvidence(image,stamp);
            }
        }
        evidenceDetail->setPlainText(text);
        evidenceDetail->setToolTip(Qt::convertFromPlainText(text));
        evidenceDetail->verticalScrollBar()->setValue(0);
    };
    connect(evidenceList,&QListWidget::currentRowChanged,page,chooseEvidence);
    connect(evidenceList,&QListWidget::itemClicked,page,[=](QListWidgetItem *row){
        if(*selectedEvent!=row->data(Qt::UserRole).toInt() || timer->isActive() ||
           (filter->currentIndex()==2 && !display->property("axisHasEvidence").toBool()))
            chooseEvidence(evidenceList->row(row));
    });
    connect(inspect,&QTabWidget::currentChanged,page,[=](int i){
        if(inspect->widget(i)!=evidencePane)display->showEvidence();
    });
    auto chooseFinding=[=](int row){
        if(row<0 || row>=review->findings.size())return;
        pauseReplay();
        const auto &mark=review->findings.at(row);
        inspect->setCurrentIndex(1);
        const QSignalBlocker quiet(issues);
        issues->setCurrentRow(row);
        issues->scrollToItem(issues->item(row),QAbstractItemView::EnsureVisible);
        prevMark->setEnabled(row>0);nextMark->setEnabled(row+1<issues->count());
        timeline->setFinding(row);
        if(mark.timed())updatePosition(mark.at);
        showEvent(mark.event);
        const auto text=mark.tag()+" · "+mark.detail;
        findingInfo->setPlainText(text);findingInfo->setToolTip(Qt::convertFromPlainText(text));
        findingInfo->verticalScrollBar()->setValue(0);
    };
    timeline->selectFinding=chooseFinding;
    timeline->selectEvent=[=](int row){inspect->setCurrentIndex(0);chooseEvent(row);};
    connect(issues,&QListWidget::currentRowChanged,page,chooseFinding);
    connect(issues,&QListWidget::itemClicked,page,[=](QListWidgetItem *item){
        // A changed row has already sought once on currentRowChanged. Still
        // let the user revisit the same mark after scrubbing away or playing.
        const int row=issues->row(item);
        if(row<0||row>=review->findings.size())return;
        const auto &mark=review->findings.at(row);
        if(timer->isActive() || *selectedEvent!=mark.event || (mark.timed()&&*current!=mark.at))
            chooseFinding(row);
    });
    connect(prevMark,&QPushButton::clicked,page,[=]{chooseFinding(issues->currentRow()-1);});
    connect(nextMark,&QPushButton::clicked,page,[=]{chooseFinding(issues->currentRow()+1);});
    connect(eventList,&QListWidget::currentRowChanged,page,chooseEvent);
    connect(previousEvent,&QPushButton::clicked,page,[=]{ chooseEvent(*selectedEvent-1); });
    connect(nextEvent,&QPushButton::clicked,page,[=]{ chooseEvent(*selectedEvent+1); });
    refresh();
    page->setMinimumHeight(610);page->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Ignored);
    return aurora::scroll(page);
}
} // namespace okww
