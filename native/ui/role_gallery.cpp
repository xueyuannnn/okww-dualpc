#include "classic_ui.hpp"
#include "control_theme.hpp"
#include "role_archive.hpp"
#include "portrait_fit.hpp"
#include <QtWidgets>
#include <QtConcurrent/QtConcurrentRun>
namespace okww::art {
namespace {
class Figure final:public QWidget {
    QPixmap artwork_;
    QString label_;
  public:
    Figure(){setMinimumSize(235,210);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);setObjectName("atlasFigure");}
    void set(const QPixmap &image,const QString &name){
        artwork_=image;label_=name;setProperty("bodyVisible",!image.isNull());update();
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        auto frame=QRectF(rect()).adjusted(0,0,-1,-1);
        auto base=QPointF(width()*.5,height()-26);
        QRadialGradient bg(width()*.52,height()*.42,height()*.83);
        bg.setColorAt(0,QColor("#514171"));bg.setColorAt(.55,QColor("#252841"));bg.setColorAt(1,QColor("#141929"));
        p.setPen(QColor("#535879"));p.setBrush(bg);p.drawRoundedRect(frame,13,13);
        p.setPen(Qt::NoPen);p.setBrush(QColor(190,172,250,22));
        p.drawPolygon(QPolygonF{{width()*.35,base.y()},{width()*.13,1},{width()*.84,1},{width()*.65,base.y()}});
        for(int k=0;k<76;++k){
            p.setPen(QPen(QColor(224,216,255,20+k%9*10),k%4==0?1.4:.9));
            auto x=10+(k*431+19)%(width()-18),y=10+(k*541+16)%(height()-18);
            p.drawLine(x,y,x,y+(k%7==0?3:1));
        }
        for(int k:{4,3,2,1}){
            p.setBrush(QColor(146,124,255,17));p.setPen(QPen(QColor(198,180,255,195-k*29),1.5));
            p.drawEllipse(base,width()*(.20+k*.044),8.+k*3.);
        }
        if(!artwork_.isNull()){
            art::paintContained(p,artwork_,QRectF(9,16,width()-18,base.y()-16),true);
        }else{
            p.setPen(QColor("#d4d4e9"));p.drawText(frame,Qt::AlignCenter, label_.isEmpty()?"选择一个角色":"全身立绘尚未缓存");
        }
    }
};
class RoleTile final:public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override{return {114,112};}
    void paint(QPainter *p,const QStyleOptionViewItem &op,const QModelIndex &idx) const override{
        auto box=QRectF(op.rect).adjusted(3,3,-3,-3);p->save();p->setClipRect(op.rect);
        p->setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        const bool selected=op.state&QStyle::State_Selected;
        const bool night=controls::dark(), hot=op.state&QStyle::State_MouseOver;
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(selected?(night?"#4e3d81":"#dcd3ff"):
                            hot?(night?"#3b4764":"#d9e0ef"):(night?"#2c354d":"#e9edf6")));
        p->drawRoundedRect(box,9,9);
        const auto icon=qvariant_cast<QIcon>(idx.data(Qt::DecorationRole)).pixmap(134,134);
        auto at=box.center().x();QRectF image(at-31,box.top()+5,62,62);
        if(!icon.isNull())p->drawPixmap(image,icon,QRectF(icon.rect()));
        auto f=op.font;f.setPixelSize(13);f.setBold(true);p->setFont(f);p->setPen(QColor(night?"#f4f2ff":"#253550"));
        auto label=idx.data().toString();
        p->drawText(box.adjusted(3,64,-3,-21),Qt::AlignCenter,p->fontMetrics().elidedText(label,Qt::ElideRight,int(box.width()-6)));
        f.setPixelSize(10);f.setBold(false);p->setFont(f);
        p->setPen(QColor(night?(selected?"#dbcbff":"#bbc5e0"):(selected?"#503687":"#475671")));
        p->drawText(box.adjusted(2,83,-2,-2),Qt::AlignCenter,idx.data(Qt::UserRole+1).toString());
        p->restore();
    }
};
}
void showArchive(QWidget *owner,Archive *atlas,int initial,const QImage &frame){
    if(!atlas)return;
    QDialog dlg(owner);dlg.setObjectName("roleAtlasDialog");dlg.setWindowTitle("角色图鉴 · 全身立绘与本地识别");
    dlg.setAttribute(Qt::WA_StyledBackground);
    const auto screen=owner->screen();auto maxSize=screen?screen->availableGeometry().size()-QSize(46,70):QSize(1060,710);
    dlg.resize(QSize(1040,694).boundedTo(maxSize));dlg.setMinimumSize(800,550);
    dlg.setStyleSheet(controls::panel(QStringLiteral(R"(
        QDialog#roleAtlasDialog QPushButton { min-height:23px; padding:4px 11px; font-size:13px; }
        QDialog#roleAtlasDialog QComboBox { padding-right:12px; }
    )")));
    auto main=new QVBoxLayout(&dlg);main->setContentsMargins(22,17,22,15);main->setSpacing(11);
    auto label=[](QString text,QString kind="hint"){auto l=new QLabel(text);l->setTextFormat(Qt::PlainText);l->setProperty("kind",kind);return l;};
    auto button=[](QString text,QString id){auto b=new QPushButton(text);b->setObjectName(id);b->setAutoDefault(false);b->setCursor(Qt::PointingHandCursor);return b;};
    auto header=new QHBoxLayout;header->addWidget(label("角色图鉴","title"));header->addSpacing(5);
    auto caption=label("","accent");caption->setObjectName("atlasSummary");caption->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    header->addWidget(caption,1);auto automatic=new QCheckBox("每日自动检查");automatic->setObjectName("atlasAutomatic");
    automatic->setChecked(atlas->automatic());header->addWidget(automatic);
    auto sync=button("立即检查","atlasSync");sync->setProperty("kind","main");header->addWidget(sync);main->addLayout(header);
    auto body=new QHBoxLayout;body->setSpacing(13);main->addLayout(body,1);
    auto left=new QFrame;left->setObjectName("atlasPanel");auto l=new QVBoxLayout(left);l->setContentsMargins(12,12,12,11);
    auto controls=new QHBoxLayout;auto search=new QLineEdit;search->setObjectName("atlasFilter");search->setClearButtonEnabled(true);
    search->setPlaceholderText("搜索中文名、英文标识、角色编号…");controls->addWidget(search,1);
    auto filters=new classic::ComboBox;filters->setObjectName("atlasElement");filters->addItems({"全部属性","冷凝","热熔","导电","气动","衍射","湮灭"});controls->addWidget(filters);
    auto scope=new classic::ComboBox;scope->setObjectName("atlasScope");scope->addItems({"全部角色","本机支持","仅图鉴","缺少立绘"});controls->addWidget(scope);l->addLayout(controls);
    auto list=new QListWidget;list->setObjectName("atlasRoles");list->setViewMode(QListView::IconMode);
    list->setMouseTracking(true);list->setItemDelegate(new RoleTile(list));list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);list->setWrapping(true);list->setGridSize({114,112});
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->verticalScrollBar()->setSingleStep(36);l->addWidget(list,1);
    auto visible=label("");visible->setObjectName("atlasVisible");l->addWidget(visible);body->addWidget(left,58);
    auto right=new QFrame;right->setObjectName("atlasPanel");auto r=new QVBoxLayout(right);r->setContentsMargins(15,12,15,13);
    auto roleLine=new QHBoxLayout;auto name=label("","title");name->setObjectName("atlasName");roleLine->addWidget(name,1);
    auto badge=label("","accent");badge->setObjectName("atlasRoleLink");roleLine->addWidget(badge);r->addLayout(roleLine);
    auto tags=label("");r->addWidget(tags);auto art=new Figure;r->addWidget(art,1);
    auto source=label("");source->setObjectName("atlasSource");source->setWordWrap(true);r->addWidget(source);
    auto ops=new QHBoxLayout;auto identify=button("本地图片识别","atlasIdentify");auto current=button("识别当前预览","atlasCurrent");auto rover=button("设为默认","atlasRover");
    ops->addWidget(identify);ops->addWidget(current);ops->addWidget(rover);r->addLayout(ops);
    auto result=label("支持单个头像或 16:9 队伍截图。仅本机比对，不上传、不开战。","accent");
    result->setWordWrap(true);result->setMinimumHeight(37);result->setObjectName("atlasResult");r->addWidget(result);
    body->addWidget(right,42);
    auto foot=new QHBoxLayout;auto note=label("图片版权归库洛游戏等权利人。目录来自 Encore Live，补图来自 BWIKI；未知角色仅展示，不改动战斗策略。");
    note->setWordWrap(true);foot->addWidget(note,1);
    auto close=button("关闭","atlasClose");foot->addWidget(close);main->addLayout(foot);
    auto chosen=[list](){return list->currentItem()?list->currentItem()->data(Qt::UserRole).toInt():0;};
    auto detail=[&]{
        const auto id=chosen();auto role=atlas->info(id);auto local=atlas->engineId(id);
        name->setText(id?Archive::displayName(role):"没有匹配的角色");
        badge->setText(!id?"":local.isEmpty()?"仅图鉴":"本机目录");
        tags->setText(id?QString("编号 %1    /    %2 星 · %3 · %4    %5").arg(id).arg(role.quality).arg(role.element,role.weapon,local):"请清空筛选或稍后更新目录");
        auto image=atlas->picture(id,false,740);art->set(image,role.name);
        const auto origin=Archive::isRover(id)?atlas->info(Archive::roverVariant(id)):role;
        const bool supplemental=origin.figure.startsWith("https://patchwiki.biligame.com/");
        source->setText(!id?"":image.isNull()?"全身立绘缺失，保留目录，不放大头像。":
            QString("全身立绘 · %1    /    %2").arg(supplemental?"BWIKI":"Encore",local.isEmpty()?"未注册战斗逻辑":"本机展示缓存"));
        source->setToolTip(role.source+"\n"+origin.figure+"\nSHA256 · "+origin.figureHash);
        rover->setVisible(Archive::isRover(id));
        rover->setEnabled(Archive::roverVariant(id)!=atlas->idFor("Rover")&&!image.isNull());
        rover->setToolTip("只影响漂泊者的展示立绘，不改变角色或属性。");
    };
    auto update=[&]{
        const int previously=chosen()?chosen():initial;
        const auto scroll=list->verticalScrollBar()->value();
        caption->setText(atlas->status());
        caption->setToolTip(atlas->status()+"\n上次目录检查："+(atlas->lastCheck()?QDateTime::fromSecsSinceEpoch(atlas->lastCheck()).toString("yyyy-MM-dd HH:mm"):"暂无"));
        sync->setEnabled(atlas->onlineAllowed());automatic->setEnabled(atlas->onlineAllowed());
        sync->setText(atlas->busy()?"停止同步":"立即检查");
        const QString hint=atlas->onlineAllowed()?"仅访问公开角色编号和素材链接，不上传队伍、配置或截图。":"本次为离线验收，网络检查已禁用。";
        sync->setToolTip(hint);automatic->setToolTip(hint);
        const QSignalBlocker guard(list);list->clear();int index=-1;
        auto wanted=Archive::normalizedName(search->text());const auto ids=atlas->ids();
        for(int id:ids){
            const auto role=atlas->info(id);const auto known=atlas->engineId(id);
            if(filters->currentIndex()>0&&role.element!=filters->currentText())continue;
            if((scope->currentIndex()==1&&known.isEmpty())||(scope->currentIndex()==2&&!known.isEmpty())||
               (scope->currentIndex()==3&&atlas->available(id)))continue;
            if(!wanted.isEmpty()&&!Archive::normalizedName(Archive::displayName(role)).contains(wanted)&&
               !known.contains(wanted,Qt::CaseInsensitive)&&!QString::number(id).contains(wanted))continue;
            QString title=Archive::displayName(role);
            if(Archive::isRover(id))title=role.name.mid(4)+(Archive::roverVariant(id)==1502?" · 女":" · 男");
            auto item=new QListWidgetItem(QIcon(atlas->picture(id,true,128)),title,list);
            item->setData(Qt::UserRole,id);item->setData(Qt::UserRole+1,role.element+" · "+role.weapon);
            item->setToolTip(Archive::displayName(role)+"  "+QString::number(id)+"\n"+(known.isEmpty()?"仅图鉴 · 未接入战斗定义":known));
            if(id==previously)index=list->count()-1;
        }
        if(index<0&&list->count())index=0;
        list->setCurrentRow(index);
        if(scroll>0)list->verticalScrollBar()->setValue(scroll);
        if(list->currentItem())list->scrollToItem(list->currentItem());
        visible->setText(ids.isEmpty()?"暂无可用缓存，请联网检查角色目录。":
            QString("显示 %1 / %2 条公开记录   ·   漂泊者按属性和性别分列").arg(list->count()).arg(ids.size()));
        detail();
    };
    auto watcher=new QFutureWatcher<QVector<Identity>>(&dlg);
    auto check=[&,watcher](const QImage &image){
        if(image.isNull()||watcher->isRunning())return;
        const auto gallery=atlas->faces();
        if(gallery.isEmpty()){result->setText("请先同步角色头像。");return;}
        current->setEnabled(false);identify->setEnabled(false);
        result->setText("正在本机比对，可关闭窗口…");
        watcher->setFuture(QtConcurrent::run([gallery,image]{return Archive::identifyImage(gallery,image);}));
    };
    QObject::connect(watcher,&QFutureWatcher<QVector<Identity>>::finished,&dlg,[&]{
        const auto found=watcher->result();QStringList labels;int focus=0;
        for(auto &x:found){
            if(x.id&&!focus)focus=x.id;
            labels<<(!x.id?QString("不确定"):QString("%1 · 相似度 %2%").arg(x.name).arg(qRound(100.*x.score)));
        }
        if(focus){
            search->clear();filters->setCurrentIndex(0);scope->setCurrentIndex(0);
            for(int i=0;i<list->count();++i)if(list->item(i)->data(Qt::UserRole).toInt()==focus){
                list->setCurrentRow(i);list->scrollToItem(list->item(i));break;
            }
        }
        result->setText((labels.size()==1?"本机比对：":"队伍位置：")+labels.join(" / ")+"。仅辅助核对。");
        result->setProperty("matchedRole",focus);
        current->setEnabled(!frame.isNull());identify->setEnabled(true);
    });
    QObject::connect(identify,&QPushButton::clicked,&dlg,[&]{
        const auto file=QFileDialog::getOpenFileName(&dlg,"选择单个头像或 16:9 未裁剪队伍截图",{},"图片 (*.png *.jpg *.jpeg *.bmp)");
        if(file.isEmpty())return;
        QImageReader reader(file);const auto dim=reader.size();
        if(!dim.isValid()||dim.width()>8192||dim.height()>8192||qint64(dim.width())*dim.height()>34000000||QFileInfo(file).size()>40*1024*1024){
            result->setText("图片尺寸无效或过大。建议 PNG / JPG，最大 40 MB。");return;
        }
        auto image=reader.read();if(image.isNull()){result->setText("无法解码图片，请更换文件。");return;}
        check(image);
    });
    QObject::connect(current,&QPushButton::clicked,&dlg,[&]{check(frame);});
    current->setEnabled(!frame.isNull());current->setToolTip(frame.isNull()?"暂无采集画面。也可从本地选择头像或截图。":"仅分析打开图鉴时的已显示画面，不开启采集。");
    QObject::connect(list,&QListWidget::currentRowChanged,&dlg,[&]{detail();});
    QObject::connect(search,&QLineEdit::textChanged,&dlg,[&]{update();});
    QObject::connect(filters,&QComboBox::currentIndexChanged,&dlg,[&]{update();});
    QObject::connect(scope,&QComboBox::currentIndexChanged,&dlg,[&]{update();});
    QObject::connect(sync,&QPushButton::clicked,&dlg,[&]{if(atlas->busy())atlas->cancel();else atlas->refresh(true);});
    QObject::connect(automatic,&QCheckBox::toggled,atlas,&Archive::setAutomatic);
    QObject::connect(rover,&QPushButton::clicked,&dlg,[&]{atlas->setRoverVariant(Archive::roverVariant(chosen()));});
    QObject::connect(close,&QPushButton::clicked,&dlg,&QDialog::accept);
    QObject::connect(atlas,&Archive::changed,&dlg,[&]{update();});
    update();dlg.exec();
}
} // namespace okww::art
