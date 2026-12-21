// Included in queue_page.cpp after the queue model roles.
class QueueRowDelegate final : public QStyledItemDelegate {
    static QRect target(const QRect &r,int k) {
        const int cy=r.center().y();
        if(k==2)return QRect(r.right()-58,cy-12,42,24);
        return QRect(r.right()-138+k*37,cy-14,30,28);
    }
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<void(int,int)> activate;
    QSize sizeHint(const QStyleOptionViewItem &o,const QModelIndex &) const override {
        // Fit whole cards at the common compact window sizes. The previous
        // fixed 67 px left a clipped row at the top after adding a fifth item.
        const auto view=qobject_cast<const QAbstractItemView*>(o.widget);
        const int available=view?view->viewport()->height():335;
        const int rows=std::clamp(available/56,1,5);
        return {std::max(240,o.widget?o.widget->width()-19:480),std::clamp(available/rows,56,99)};
    }
    bool editorEvent(QEvent *e,QAbstractItemModel *model,const QStyleOptionViewItem &o,const QModelIndex &index) override {
        if(e->type()!=QEvent::MouseButtonRelease&&e->type()!=QEvent::MouseButtonPress&&e->type()!=QEvent::MouseButtonDblClick)
            return QStyledItemDelegate::editorEvent(e,model,o,index);
        const auto mouse=static_cast<QMouseEvent*>(e);
        if(mouse->button()!=Qt::LeftButton)return false;
        for(int k=0;k<3;++k){
            if(!target(o.rect,k).contains(mouse->position().toPoint()))continue;
            if(e->type()==QEvent::MouseButtonRelease&&activate&&(k!=2||index.flags().testFlag(Qt::ItemIsUserCheckable)))activate(index.row(),k);
            return true;
        }
        // Don't leave a second invisible checkbox at QStyle's default location.
        return false;
    }
    void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &idx)const override {
        // Resolve colors at paint time so changing theme does not require rebuilding the plan or losing selection.
        const bool dark=QApplication::palette().window().color().lightness()<128;
        const auto tone=[dark](const char *night,const char *day){return QColor(dark?night:day);};
        p->save();p->setRenderHint(QPainter::Antialiasing);p->setClipRect(o.rect);
        const auto r=o.rect.adjusted(2,3,-2,-3);
        const bool on=o.state&QStyle::State_Selected, hover=o.state&QStyle::State_MouseOver;
        const bool enabled=idx.data(Qt::CheckStateRole).toInt()==Qt::Checked;
        const bool narrow=r.width()<660;
        p->setPen(Qt::NoPen);
        p->setBrush(on?tone("#3e345e",controls::day().tint):hover?tone("#303951",controls::day().hover):tone("#252e43",controls::day().surface));
        p->drawRoundedRect(r,10,10);
        if (on) {
            p->setBrush(tone("#bca4ff", controls::day().accent));
            p->drawRoundedRect(QRect(r.left() + 3, r.center().y() - 12, 3, 24), 1.5, 1.5);
        }
        const int cy=o.rect.center().y();
        const auto text=[&](const QString &s,int x,int y,int w,int size,QColor ink,bool bold=false,Qt::Alignment alignment=Qt::AlignLeft){
            auto f=o.font;f.setPixelSize(size);f.setBold(bold);p->setFont(f);p->setPen(ink);
            if(w>0)p->drawText(QRect(x,y,w,22),alignment|Qt::AlignVCenter,p->fontMetrics().elidedText(s,Qt::ElideRight,w));
        };
        const auto pale=enabled?tone("#f4f6fc",controls::day().ink):tone("#b1b7c9",controls::day().muted);
        p->setBrush(tone("#a2acc7",controls::day().muted));p->setPen(Qt::NoPen);
        for(int i=-1;i<=1;i++)for(int j=0;j<2;++j)p->drawEllipse(QPointF(r.left()+15+j*6,cy+i*6),1.35,1.35);
        text(QString("#%1").arg(idx.row()+1),r.left()+29,cy-11,36,13,tone("#d1d7e9",controls::day().muted));
        const auto kind=idx.data(QueueKind).toString();
        int tx=r.left()+(narrow?65:72);
        const auto art=idx.data(QueueAsset).toString();
        if(!art.isEmpty()&&r.width()>=543) {
            const auto image=QPixmap(art);
            if(!image.isNull()){
                const int size=narrow?32:42;
                const auto centered=image.rect().center();
                const int side=qMin(image.width(),image.height());
                p->save();p->setRenderHint(QPainter::SmoothPixmapTransform);
                const auto icon=QRect(tx,cy-size/2,size,size);QPainterPath mask;mask.addRoundedRect(icon,6,6);
                p->setClipPath(mask,Qt::IntersectClip);
                p->drawPixmap(icon,image,QRect(centered.x()-side/2,centered.y()-side/2,side,side));
                p->restore();tx+=size+10;
            }
        }
        const auto name=idx.data(QueueName).toString();
        const auto sx=r.right()-(narrow?211:237),px=sx-(narrow?51:68);
        auto f=o.font;f.setPixelSize(narrow?14:16);f.setBold(true);
        const int nameWidth=qMin(QFontMetrics(f).horizontalAdvance(name)+9,px-tx-6);
        text(name,tx,cy-24,nameWidth,narrow?14:16,pale,true);
        const auto kindWidth=qMin(76,px-tx-nameWidth-4);
        if(kindWidth>60){
            const auto ink=kind=="高难副本"?tone("#e7d9ff",controls::day().onTint):kind=="日常"?tone("#b5f5dd","#145b45"):tone("#c5dcff","#274e87");
            const auto bg=kind=="高难副本"?tone("#524373",controls::day().tint):kind=="日常"?tone("#254e4e","#d4f2e7"):tone("#334966","#d9e8ff");
            p->setPen(Qt::NoPen);p->setBrush(bg);p->drawRoundedRect(QRect(tx+nameWidth,cy-22,kindWidth-4,19),7,7);
            text(kind,tx+nameWidth,cy-24,kindWidth-4,11,ink,false,Qt::AlignCenter);
        }
        const auto detail = idx.data(QueueDetail).toString();
        const int detailWidth = px-tx-4;
        // A prerequisite is more useful than the middle of a long target name.
        const bool prerequisite = detail.endsWith(" · 前项成功") || detail.endsWith(" · 前项失败");
        auto detailFont=o.font;detailFont.setPixelSize(12);
        text(prerequisite ? QFontMetrics(detailFont).elidedText(detail,Qt::ElideMiddle,detailWidth) : detail,
             tx,cy+2,detailWidth,12,tone("#c5cee1",controls::day().muted));
        const auto value=idx.data(QueueProgress).toString();
        const auto fraction=idx.data(QueueFraction);
        text(value,px,cy-11,sx-px-4,13,pale,false,Qt::AlignCenter);
        auto state=idx.data(QueueState).toString();
        auto ink=tone("#d8dfef",controls::day().ink),fill=tone("#3a455f",controls::day().hover);
        using Status=runtime::TaskQueue::Status;
        if(enabled)switch(static_cast<Status>(idx.data(QueueStatusCode).toInt())){
            case Status::Running:ink=tone("#ede5ff",controls::day().onTint);fill=tone("#574280",controls::day().tint);break;
            case Status::Completed:ink=tone("#b5f5dd","#10543e");fill=tone("#254e4e","#ccefe2");break;
            case Status::Failed:ink=tone("#ffd0d9","#8a1e38");fill=tone("#613548","#ffe0e9");break;
            case Status::Paused:ink=tone("#ffe4a8","#79500f");fill=tone("#5f4830","#ffedc9");break;
            default:break;
        }
        p->setPen(Qt::NoPen);p->setBrush(fill);
        int line=fraction.isValid()?cy-13:cy;
        auto width=qMin(85,target(o.rect,0).left()-sx-5);
        p->drawRoundedRect(QRect(sx,line-11,width,23),8,8);
        text(state,sx,line-11,width,12,ink,false,Qt::AlignCenter);
        if(fraction.isValid()){
            auto track=QRectF(sx,cy+9,width,5);p->setPen(Qt::NoPen);p->setBrush(tone("#575479",controls::day().outline));p->drawRoundedRect(track,2.5,2.5);
            track.setWidth(width*fraction.toDouble());p->setBrush(tone("#c3a7ff",controls::day().accent));p->drawRoundedRect(track,2.5,2.5);
        }
        for(int k=0;k<2;++k){
            auto bounds=target(o.rect,k);
            bool capable=idx.model()->property("reorder").toBool()&&(k?idx.row()+1<idx.model()->rowCount():idx.row()>0);
            p->setPen(Qt::NoPen);
            p->setBrush(capable?tone("#45516e",controls::day().outline):tone("#343d53",controls::day().disabled));
            p->drawRoundedRect(bounds,6,6);
            p->setPen(QPen(capable?tone("#f2f5ff",controls::day().ink):tone("#8d97ab",controls::day().muted),1.6,Qt::SolidLine,Qt::RoundCap));
            auto c=bounds.center();int dy=k?-2:2;
            p->drawPolyline(QPolygon{c+QPoint(-4,dy),c+QPoint(0,-dy),c+QPoint(4,dy)});
        }
        const bool checkable=idx.flags().testFlag(Qt::ItemIsUserCheckable);
        auto bar=QRectF(target(o.rect,2)).adjusted(1,2,-1,-2);
        p->setPen(Qt::NoPen);
        p->setBrush(!checkable?tone("#535d75",controls::day().indicator):enabled?tone("#8056e5",controls::day().accent):tone("#596681","#71809b"));
        p->drawRoundedRect(bar,10,10);
        p->setBrush(QColor("#f8f7ff"));p->setPen(Qt::NoPen);p->drawEllipse(bar.center()+QPointF(enabled?10:-10,0),7.8,7.8);
        p->restore();
    }
};
class PlanDelegate final:public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &o,const QModelIndex &)const override{
        return {std::max(150,o.widget?o.widget->width()-20:200),85};
    }
    void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &idx)const override{
        // Resolve colors at paint time so changing theme does not require rebuilding the plan or losing selection.
        const bool dark=QApplication::palette().window().color().lightness()<128;
        const auto tone=[dark](const char *night,const char *day){return QColor(dark?night:day);};
        p->save();p->setRenderHint(QPainter::Antialiasing);
        const auto r=o.rect.adjusted(2,5,-2,-5);
        bool selected=o.state&QStyle::State_Selected;
        const bool hover=o.state&QStyle::State_MouseOver;
        p->setPen(Qt::NoPen);
        p->setBrush(selected?tone("#493870",controls::day().tint):hover?tone("#303951",controls::day().hover):tone("#252e43",controls::day().surface));
        p->drawRoundedRect(r,10,10);
        if(selected){
            const auto center=QPointF(r.right()-22,r.center().y());
            p->setBrush(tone("#8964e8",controls::day().accent));p->drawEllipse(center,9,9);
            p->setPen(QPen(QColor("#ffffff"),1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p->drawPolyline(QPolygonF{center+QPointF(-4,0),center+QPointF(-1,3),center+QPointF(4,-3)});
        }
        const auto plan=idx.data(Qt::UserRole).toJsonObject();const auto tasks=plan["queue"].toObject()["items"].toArray();
        auto f=o.font;f.setPixelSize(15);f.setBold(true);p->setFont(f);p->setPen(tone("#f4f4fd",controls::day().ink));
        p->drawText(r.adjusted(14,10,-37,-35),Qt::AlignLeft|Qt::AlignVCenter,p->fontMetrics().elidedText(plan["name"].toString(),Qt::ElideRight,r.width()-52));
        f.setPixelSize(12);f.setBold(false);p->setFont(f);p->setPen(tone("#cbd3e8",controls::day().muted));
        int turns=0;for(const auto &t:tasks)turns+=t.toObject()["repeats"].toInt(1);
        p->drawText(r.adjusted(14,36,-31,-7),Qt::AlignLeft|Qt::AlignVCenter,QString("%1 项任务  ·  共 %2 轮").arg(tasks.size()).arg(turns));

        p->restore();
    }
};
