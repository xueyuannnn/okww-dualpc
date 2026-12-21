// Reads recorded metadata only. No event in this view is executable.
class AxisTimeline final : public QWidget {
    static constexpr int LaneCount=4;
    QJsonArray events_;
    axis::Review review_;
    int finding_=-1;
    bool hasMarkers_=false;
    double duration_=0,position_=0,zoom_=1,from_=0;
    int selected_=-1;
    QStringList names_;
    QVector<QPixmap> faces_;
    QVector<int> members_;
    bool dragging_=false,overview_=false,byMember_=false;
    double span()const{return duration_>0?std::max(duration_/zoom_,std::numeric_limits<double>::min()):0.;}
    QRectF plot()const {
        const int margin=byMember_?128:90,top=byMember_?55:30;
        return QRectF(margin,top,std::max(1,width()-margin-18),std::max(1,height()-top-(hasMarkers_?38:15)));
    }
    double pinX(double t)const{
        const auto graph=plot();
        return graph.left()+(t-from_)/std::max(span(),1.e-10)*graph.width();
    }
    int markerAt(QPointF at) const {
        const auto graph=plot();
        if(!hasMarkers_||at.y()<graph.bottom()+2||at.y()>graph.bottom()+27)return -1;
        int nearest=-1;double distance=11.;
        for(int i=0;i<review_.findings.size();++i){
            const auto &mark=review_.findings[i];
            if(!mark.timed())break;
            const auto x=pinX(mark.at);
            if(x<graph.left()-.5||x>graph.right()+.5)continue;
            const auto delta=std::abs(at.x()-x);
            if(delta<distance){distance=delta;nearest=i;}
        }
        return nearest;
    }
    void paintMarkers(QPainter &p,const QRectF &graph,bool dark)const {
        if(!hasMarkers_)return;
        const auto y=graph.bottom()+15;
        p.setPen(QColor(dark?"#bcc4dc":controls::day().muted));
        p.drawText(QRectF(10,y-11,graph.left()-20,22),Qt::AlignRight|Qt::AlignVCenter,"异常定位");
        const auto draw=[&](int i){
            const auto &m=review_.findings[i];
            if(!m.timed())return;
            const auto x=pinX(m.at);
            const bool pending=m.evidence==axis::Evidence::Gap;
            const auto color=pending?QColor(dark?"#f4bf70":"#ab5b0b"):QColor(dark?"#ff8e98":"#b62646");
            if(m.until>m.at && m.until>=from_ && m.at<=from_+span()){
                p.setPen(QPen(color,3.,Qt::SolidLine,Qt::RoundCap));
                p.drawLine(QPointF(std::max(x,graph.left()),y),QPointF(std::min(graph.right(),pinX(m.until)),y));
            }
            if(x<graph.left()-.5||x>graph.right()+.5)return;
            const auto on=finding_==i;
            if(on){
                p.setPen(QPen(color,1.5,Qt::DashLine));p.drawLine(QPointF(x,graph.top()),QPointF(x,y-7));
            }
            p.setPen(QPen(on?QColor(dark?"#fff5db":controls::day().ink):color,on?2.:1.));
            p.setBrush(color);
            if(pending)p.drawPolygon(QPolygonF{{x-6,y+4},{x,y-6},{x+6,y+4}});
            else p.drawPolygon(QPolygonF{{x-6,y},{x,y-6},{x+6,y},{x,y+6}});
        };
        for(int i=0;i<review_.findings.size()&&review_.findings[i].timed();++i)
            if(i!=finding_)draw(i);
        if(finding_>=0&&finding_<review_.findings.size())draw(finding_);
    }
    int track(int i)const{
        const auto type=events_[i].toObject()["type"].toString();
        if(type=="screen_read" || type=="log" || type.startsWith("frame_") ||
           type.startsWith("lap_") || type=="challenge_result")return 3;
        if(byMember_)return members_.value(i,3);
        if(type=="switch")return 0;
        if(type=="skill_input")return 1;
        if(type.startsWith("combat_")||type.startsWith("f_grace_"))return 3;
        return 2;
    }
    QPointF eventPosition(int i)const{
        const auto graph=plot();auto t=review_.times[i];
        return {pinX(t),graph.top()+(track(i)+.5)*graph.height()/LaneCount};
    }
    int closestEvent(QPointF at)const{
        int pick=-1;double best=16*16;
        for(const int i:review_.order){
            const auto point=eventPosition(i);
            const auto dist=point-at;
            const auto score=dist.x()*dist.x()+dist.y()*dist.y();
            if(score<best&&point.x()>=plot().left()-1&&point.x()<=plot().right()+1){best=score;pick=i;}
        }
        return pick;
    }
    void scrub(double x){
        if(!seek||duration_<=0)return;
        const auto graph=plot();
        if(overview_){
            auto t=std::clamp((x-10.)/std::max(1,width()-20),0.,1.)*duration_;
            from_=std::clamp(t-span()*.5,0.,qMax(0.,duration_-span()));seek(t);
        }else seek(from_+std::clamp((x-graph.x())/graph.width(),0.,1.)*span());
    }
  public:
    std::function<void(double)> seek;
    std::function<void(int)> selectEvent,selectFinding;
    void setFinding(int i){finding_=i;update();}
    explicit AxisTimeline(QWidget *parent=nullptr):QWidget(parent){
        setObjectName("axisTimeline");setMinimumHeight(175);setAccessibleName("跑轴事件时间轴");
        setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);
        setToolTip("选择事件查看详情；拖动时间尺定位。角色分轨以记录中的角色与槽位为准，未给出归属的事件放在「状态」轨。");
    }
    void setRun(const QJsonObject &run,const QStringList &members,const QVector<QPixmap> &faces,const axis::Review &review){
        names_=members;faces_=faces;events_=run["events"].toArray();review_=review;duration_=review.duration;
        finding_=-1;
        hasMarkers_=!review_.findings.isEmpty()&&review_.findings.first().timed();
        setProperty("axisMarkerCount",int(std::count_if(review_.findings.cbegin(),review_.findings.cend(),
            [](const axis::Finding &mark){return mark.timed();})));
        position_=0;selected_=-1;zoom_=1;from_=0;members_.clear();
        const auto party=run["party"].toArray();
        bool hasRole=false;
        for(const auto &entry:events_){
            const auto item=entry.toObject();
            const int slot=item["slot"].toInt(item["to"].toInt(0));
            int role=slot>0?slot-1:-1;
            if(item["slot"].toInt()>0)hasRole=true;
            if(role<0){
                const auto name=item["character"].toString();
                if(!name.isEmpty())for(int i=0;i<party.size()&&i<3;++i)
                    if(!party[i].toString().compare(name,Qt::CaseInsensitive)){role=i;break;}
            }
            members_.push_back(role>=0&&role<3?role:3);
        }
        byMember_=hasRole;update();
    }
    bool byMember()const{return byMember_;}
    void setByMember(bool enabled){byMember_=enabled;update();}
    void magnify(double factor) {
        zoom_=factor==0?1:std::clamp(zoom_*factor,1.,16.);
        from_=std::clamp(position_-span()*.5,0.,qMax(0.,duration_-span()));update();
    }
    double zoom()const{return zoom_;}
    void setPosition(double t){
        position_=t;
        if(position_>from_+span()||position_<from_)from_=std::clamp(position_-span()*.35,0.,qMax(0.,duration_-span()));
        update();
    }
    void setSelected(int i){selected_=i;update();}
  protected:
    void paintEvent(QPaintEvent *)override{
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        const bool dark=palette().window().color().lightness()<128;const auto graph=plot();
        const auto line=QColor(dark?"#393f5a":controls::day().line);
        auto text=QColor(dark?"#d5daeb":controls::day().ink);auto dim=QColor(dark?"#929fbd":controls::day().muted);
        const std::array<QColor,4> tones{QColor("#82badf"),QColor("#b198fe"),QColor("#72d6c9"),QColor("#e7b980")};
        const auto alpha=[](QColor c,int value){c.setAlpha(value);return c;};
        p.setPen(Qt::NoPen);p.setBrush(QColor(dark?"#161b2c":controls::day().field));p.drawRoundedRect(rect(),8,8);
        auto f=font();f.setPixelSize(11);p.setFont(f);
        if(byMember_){
            const auto miniature=QRectF(10,4,width()-20,25);
            p.setPen(line);p.setBrush(QColor(dark?"#222940":controls::day().hover));p.drawRoundedRect(miniature,5,5);
            if(duration_>0){
                p.setPen(Qt::NoPen);
                auto last=miniature.right();
                for(auto it=review_.order.crbegin();it!=review_.order.crend();++it){
                    const int i=*it;
                    const auto anchor=miniature.left()+review_.times[i]/duration_*miniature.width();
                    const int lane=track(i);
                    p.setBrush(alpha(tones[lane],142));
                    p.drawRoundedRect(QRectF(anchor,miniature.top()+3+lane*5,std::max(1.,std::min(89.,last-anchor-3)),4),2,2);
                    last=anchor;
                }
                p.setPen(QPen(QColor("#bca1ff"),1));p.setBrush(QColor(177,145,249,23));
                p.drawRoundedRect(QRectF(miniature.left()+from_/duration_*miniature.width(),4,miniature.width()/zoom_,25),4,4);
                auto cursor=miniature.left()+position_/duration_*miniature.width();p.drawLine(QPointF(cursor,4),QPointF(cursor,29));
            }
        }
        const int ticks=qBound(4,qRound(graph.width()/97.),12);
        for(int i=0;i<=ticks;++i){
            const auto x=graph.left()+graph.width()*i/ticks;
            p.setPen(line);p.drawLine(QPointF(x,graph.top()-5),QPointF(x,graph.bottom()));
            p.setPen(dim);p.drawText(QRectF(std::min(x-29,width()-61.),graph.top()-25,59,21),Qt::AlignCenter,
                QString::number(from_+span()*i/ticks,'f',span()<8?2:1)+"s");
            for(int j=1;j<5&&i<ticks;++j){
                auto minor=x+graph.width()*j/(ticks*5.);
                p.setPen(line);p.drawLine(QPointF(minor,graph.top()-4),QPointF(minor,graph.top()));
            }
        }
        const QStringList labels{"切人","技能按键","操作与其他","状态与证据"};
        const auto band=graph.height()/LaneCount;
        for(int i=0;i<4;++i){
            const auto y=graph.top()+(i+.5)*band;
            p.setPen(Qt::NoPen);p.setBrush(alpha(tones[i],dark?14:23));p.drawRect(QRectF(1,y-band*.5,width()-2,band));
            p.setPen(line);p.drawLine(QPointF(1,y-band*.5),QPointF(width()-1,y-band*.5));
            if(byMember_&&i<3){
                const auto size=std::min(34.,band-3.);
                QRectF img(9,y-size/2,size,size);auto avatar=faces_.value(i);
                p.setBrush(alpha(tones[i],44));p.setPen(alpha(tones[i],168));p.drawEllipse(img);
                if(!avatar.isNull()){
                    p.save();QPainterPath mask;mask.addEllipse(img);p.setClipPath(mask);
                    p.drawPixmap(img,avatar,QRectF(avatar.rect()));p.restore();
                }
                f.setBold(true);f.setPixelSize(12);p.setFont(f);p.setPen(text);
                auto name=names_.value(i,QString("槽位 %1").arg(i+1));
                p.drawText(QRectF(49,y-11,75,22),Qt::AlignVCenter,p.fontMetrics().elidedText(name,Qt::ElideRight,75));
            }else{
                f.setBold(false);f.setPixelSize(12);p.setFont(f);p.setPen(text);
                p.drawText(QRectF(10,y-12,graph.left()-20,24),Qt::AlignVCenter|Qt::AlignRight,byMember_?"状态与其他":labels[i]);
            }
        }
        paintMarkers(p,graph,dark);
        if(duration_<=0)return;
        std::array<qreal,4> edge;edge.fill(graph.right());
        for(auto it=review_.order.crbegin();it!=review_.order.crend();++it){
            const int i=*it;
            const auto e=events_[i].toObject();auto pt=eventPosition(i);int lane=track(i);
            if(pt.x()<graph.left()-1||pt.x()>graph.right()+1)continue;
            auto kind=e["type"].toString();auto title=e["key"].toString().toUpper();
            if(kind=="switch"){
                const int role=e["to"].toInt();title=byMember_?"切入":QString("%1  %2").arg(role).arg(role>0?names_.value(role-1):QString{});
                if(e["has_intro"].toBool())title+=" · 变奏";
            }
            if(kind=="mouse_input"){
                const auto which=e["button"].toString();
                title=which=="left"?"左键":which=="right"?"右键":which=="middle"?"中键":which;
            }
            if(e["down"].isBool())title+=(e["down"].toBool()?"↓":"↑");
            if(kind=="lap_start")title=QString("第 %1 圈").arg(e["lap"].toInt());
            if(title.isEmpty())title=eventTypeLabel(kind);
            const auto color=tones[lane];const bool on=i==selected_;
            const auto extent=std::min(edge[lane]-pt.x()-4.,qreal(p.fontMetrics().horizontalAdvance(title)+32));
            const auto height=qMin(34.,band-5);
            const bool release=e["down"].isBool()&&!e["down"].toBool();
            if(extent>19 && (!release||on)){
                auto chip=QRectF(pt.x()-1,pt.y()-height/2,extent,height);
                p.setPen(QPen(on?QColor("#f0e0ff"):alpha(color,139),on?1.5:1));
                p.setBrush(alpha(color,on?127:65));p.drawRoundedRect(chip,5,5);
                p.setPen(text);p.drawText(chip.adjusted(3,0,-1,0),Qt::AlignCenter,p.fontMetrics().elidedText(title,Qt::ElideRight,int(extent)-4));
            }
            p.setPen(QPen(on?QColor("#ffe2ff"):color,on?2.4:1.5));
            p.drawLine(QPointF(pt.x(),pt.y()-height/2+2),QPointF(pt.x(),pt.y()+height/2-2));
            if(!release||on)edge[lane]=pt.x();
        }
        auto x=graph.left()+std::clamp((position_-from_)/span(),0.,1.)*graph.width();
        p.setPen(QPen(QColor(161,100,255,47),7));p.drawLine(QPointF(x,graph.top()),QPointF(x,graph.bottom()));
        p.setPen(QPen(dark?QColor("#dbc9ff"):QColor(controls::day().accent),1.5));p.drawLine(QPointF(x,graph.top()),QPointF(x,graph.bottom()));
        p.setPen(Qt::NoPen);p.setBrush(QColor("#c5a9ff"));
        p.drawPolygon(QPolygonF{{x-5,graph.top()-6},{x+5,graph.top()-6},{x,graph.top()+2}});
    }
    void mousePressEvent(QMouseEvent *e)override{
        if(e->button()!=Qt::LeftButton)return;
        const int pin=markerAt(e->position());
        if(pin>=0&&selectFinding){selectFinding(pin);e->accept();return;}
        if(duration_<=0)return;
        dragging_=true;overview_=byMember_&&e->position().y()<=30;
        const int closest=overview_?-1:closestEvent(e->position());
        if(closest>=0&&selectEvent){selectEvent(closest);return;}scrub(e->position().x());
    }
    bool event(QEvent *e) override {
        if(e->type()==QEvent::ToolTip){
            const auto help=static_cast<QHelpEvent*>(e);
            const int i=markerAt(help->pos());
            if(i>=0){
                const auto &marker=review_.findings[i];
                QToolTip::showText(help->globalPos(),Qt::convertFromPlainText(
                    marker.position()+"  "+marker.title+"\n"+marker.detail),this);
                return true;
            }
        }
        return QWidget::event(e);
    }
    void mouseMoveEvent(QMouseEvent *e)override{
        if(dragging_&&(e->buttons()&Qt::LeftButton))scrub(e->position().x());
    }
    void mouseReleaseEvent(QMouseEvent *)override{dragging_=false;overview_=false;}
    void keyPressEvent(QKeyEvent *e)override{
        if(seek&&(e->key()==Qt::Key_Left||e->key()==Qt::Key_Right)){
            seek(position_+(e->key()==Qt::Key_Left?-1.:1.)*span()*.01);e->accept();return;
        }
        QWidget::keyPressEvent(e);
    }
};
