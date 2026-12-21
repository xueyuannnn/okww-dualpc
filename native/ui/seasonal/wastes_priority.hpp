#pragma once
#include "seasonal_catalog_sync.hpp"
#include "../aurora_layout.hpp"
#include "../control_theme.hpp"
#include "../popup_combo.hpp"
#include "runtime/wastes_plan.hpp"
#include <QtWidgets>
#include <algorithm>

namespace okww::aurora {
namespace sea = runtime::raid::sea;
// Keep stable keys for matching names so configured priorities and counters
// are not reset by a refresh. Reused slots never inherit an old card's priority.
inline bool syncGolden(sea::Stages &state,const seasonal::Catalog &catalog){
    using seasonal::State;
    const auto status=seasonal::classify(catalog,{catalog.checkedAt,false},QDateTime::currentDateTimeUtc());
    if(catalog.mode!="whiwa"||status!=State::CachedReference||catalog.protocols.size()!=1)return false;
    QList<seasonal::Card> gold;
    QSet<QString> names;
    for(const auto &card:catalog.protocols.front().cards){
        if(card.permanent||card.quality!=5)continue;
        const auto key=sea::normalized(card.name);
        if(key.isEmpty()||names.contains(key)||!sea::label(card.name,40))return false;
        names.insert(key);gold<<card;
    }
    // Exact inventory schema has three slots. Incomplete feed is not a rotation.
    if(gold.size()!=int(state.inventory.golden.size()))return false;
    auto bank=state.inventory;
    bool changed=false;
    QStringList retired;
    for(int i=0;i<int(bank.golden.size());++i){
        if(bank.golden[i].isEmpty()||names.contains(sea::normalized(bank.golden[i])))continue;
        bank.golden[i].clear();bank.affinity[i]=-1;bank.remaining[i]=2;
        retired<<"gold"+QString::number(i+1);changed=true;
    }
    for(const auto &card:gold){
        int slot=-1;
        for(int i=0;i<int(bank.golden.size());++i)
            if(sea::normalized(bank.golden[i])==sea::normalized(card.name)){slot=i;break;}
        if(slot<0){
            for(int i=0;i<int(bank.golden.size());++i)if(bank.golden[i].isEmpty()){slot=i;break;}
            if(slot<0)return false;
            bank.golden[slot]=card.name;changed=true;
        }
        const auto attribute=sea::elementOf(card.effect);
        if(attribute>=0&&bank.affinity[slot]<0){bank.affinity[slot]=attribute;changed=true;}
    }
    if(!changed)return false;
    const auto prune=[&](sea::Pair &pair){
        for(auto &half:pair){
            for(const auto &key:retired)half.priority.removeAll(key);
            if(retired.contains(half.token)||(half.ranks()&&half.priority.isEmpty()))half.token.clear();
        }
    };
    prune(state.sharedTokens);
    for(auto &pair:state.rows)prune(pair);
    state.inventory=bank;
    return true;
}

// This dialog owns a draft, not live inventory. A web result can supply a
// verified name, never a game coordinate or a remaining-use observation.
class WastesPriority final : public QDialog {
    using Card=seasonal::Card;
    using Sync=seasonal::CatalogSync;
    sea::Inventory initial_,next_;
    seasonal::CatalogSync &sync_;
    QListWidget *all_=nullptr,*order_=nullptr;
    QLabel *status_=nullptr,*message_=nullptr;
    QPlainTextEdit *details_=nullptr;
    QLineEdit *filter_=nullptr;
    QCheckBox *verified_=nullptr;
    QPushButton *refresh_=nullptr,*up_=nullptr,*down_=nullptr,*remove_=nullptr,*add_=nullptr;
    QList<Card> visible_;
    Card shownCard(const QString &key)const{
        for(const auto &card:visible_)if(clean(card.name)==key)return card;
        return {};
    }
    int floor_=0;
    static constexpr int code=Qt::UserRole;
    static constexpr int titleRole=Qt::UserRole+1;
    static QLabel *caption(QString text,const QString &tone="hint"){
        auto out=label(text,"",false);out->setProperty("tone",tone);return out;
    }
    QPushButton *command(const QString &name,const QString &title){
        auto out=new QPushButton(title);out->setObjectName("wastesRank"+name);
        out->setCursor(Qt::PointingHandCursor);out->setAutoDefault(false);out->setDefault(false);return out;
    }
    static QString clean(const QString &value){return sea::normalized(value);}
    static QString prefix(const Card &c){
        if(c.quality>=2&&c.quality<=5)return sea::categories.at(5-c.quality);
        return "待核对";
    }
    static QString remaining(const Card &c){
        if(c.unlimited)return "不限次";
        if(c.describedMaxUses>0)return QString("最多 %1 次").arg(c.describedMaxUses);
        return "次数待核对";
    }
    static QString itemName(const QListWidgetItem *item){return item?item->data(titleRole).toString():QString{};}
    static QString data(const QListWidgetItem *item){return item?item->data(code).toString():QString{};}
    bool requiresCheck()const{
        const auto &c=sync_.catalog();
        return c.state==seasonal::State::NeedsConfirmation||
            (c.state==seasonal::State::CachedReference&&c.checkedAt.secsTo(QDateTime::currentDateTimeUtc())>6*3600);
    }
    QString keyFor(const QString &name,const sea::Inventory &bank)const{
        for(const auto &t:bank.tokens())if(!t.name.isEmpty()&&clean(t.name)==clean(name))return t.key;
        return {};
    }
    void showDetails(){
        auto item=all_->currentItem();const auto name=itemName(item);
        const auto c=shownCard(clean(name));
        QString text=c.effect.isEmpty()?"效果待核对，实际可用性及库存以游戏为准。":c.effect;
        if(item)text=name+"  ·  "+remaining(c)+"\n"+text;
        details_->setToolTip(text.toHtmlEscaped());details_->setPlainText(text);
        bool added=false;
        for(int n=0;n<order_->count();++n)if(clean(itemName(order_->item(n)))==clean(name))added=true;
        const auto &catalog=sync_.catalog();
        bool usable=!name.isEmpty()&&!added;
        if(c.id>0)usable=usable&&catalog.state!=seasonal::State::Expired&&(!requiresCheck()||verified_->isChecked());
        add_->setEnabled(usable);add_->setText(added?"已加入本队":"加入优先级");
    }
    void renumber(){
        for(int i=0;i<order_->count();++i){
            auto *it=order_->item(i);
            it->setText(QString("%1   %2").arg(i+1,2,10,QChar('0')).arg(itemName(it)));
            it->setToolTip(itemName(it).toHtmlEscaped());
        }
        const auto item=order_->currentRow();
        up_->setEnabled(item>0);down_->setEnabled(item>=0&&item+1<order_->count());remove_->setEnabled(item>=0);
        showDetails();
    }
    void append(const QString &key,const QString &name){
        auto *it=new QListWidgetItem(order_);it->setData(code,key);it->setData(titleRole,name);
        it->setSizeHint(QSize(0,36));order_->setCurrentItem(it);renumber();
    }
    void shift(int delta){
        const auto i=order_->currentRow(),j=i+delta;
        if(i<0||j<0||j>=order_->count())return;
        auto *it=order_->takeItem(i);order_->insertItem(j,it);order_->setCurrentRow(j);renumber();
    }
    void add(){
        showDetails();if(!add_->isEnabled())return;
        const auto name=itemName(all_->currentItem());const auto c=shownCard(clean(name));
        auto key=keyFor(name,next_);
        if(key.isEmpty()&&c.quality==5&&!c.permanent&&sea::label(name,40)){
            // Bind to an unused local budget entry by confirmed full title.
            // This is not an index into the game's selector or an API ordinal.
            for(int i=0;i<int(next_.golden.size());++i)if(next_.golden[i].isEmpty()){
                next_.golden[i]=name;next_.affinity[i]=sea::elementOf(c.effect);
                key="gold"+QString::number(i+1);break;
            }
        }
        if(key.isEmpty()){
            message_->setText(c.quality==5?"本期黄金库存已满，请先核对或重置旧周期。":"此条目尚无对应的安全匹配规则，仅作资料展示。");
            return;
        }
        append(key,name);
        message_->setText("优先使用排在前面的信物，无法确认或次数不足时按顺序尝试下一件。");
    }
    void updateIcons(){
        for(int i=0;i<all_->count();++i){
            auto *it=all_->item(i);auto image=sync_.icon(shownCard(clean(itemName(it))));
            if(!image.isNull())it->setIcon(QIcon(QPixmap::fromImage(image)));
        }
    }
    void filter(){
        const auto query=filter_->text().simplified();
        int first=-1;
        {
            const QSignalBlocker block(all_);
            for(int i=0;i<all_->count();++i){
                auto *it=all_->item(i);if(!it)continue;
                const bool shown=query.isEmpty()||it->text().contains(query,Qt::CaseInsensitive)||
                    it->data(Qt::UserRole+2).toString().contains(query,Qt::CaseInsensitive);
                it->setHidden(!shown);if(first<0&&shown)first=i;
            }
            if(!all_->currentItem()||all_->currentItem()->isHidden())all_->setCurrentRow(first);
        }
        showDetails();
    }
    void render(){
        const auto &catalog=sync_.catalog();
        const auto current=clean(itemName(all_->currentItem()));
        QSignalBlocker lock(all_);all_->clear();visible_.clear();
        QList<Card> rows;
        if(catalog.valid())rows=catalog.protocols.front().cards;
        const auto size=rows.size();
        int base=0;
        for(const auto &c:rows)if(c.permanent)++base;
        // In an empty or Rev9-only cache keep the known local options usable.
        // They are explicitly labelled as local, not live-season evidence.
        if(!catalog.valid()||base==0)for(const auto &t:next_.tokens()){
            if(t.name.isEmpty())continue;
            if(std::any_of(rows.cbegin(),rows.cend(),[&](const auto &v){return clean(v.name)==clean(t.name);}))continue;
            Card c;c.name=t.name;c.quality=5-t.tier;c.unlimited=!t.finite();c.describedMaxUses=t.finite()?2:0;
            rows.append(c);
        }
        std::stable_sort(rows.begin(),rows.end(),[](const auto &a,const auto &b){return a.quality>b.quality;});
        QSet<QString> unique;
        for(const auto &c:rows){
            const auto name=clean(c.name);
            if(name.isEmpty()||unique.contains(name))continue;
            unique.insert(name);visible_.append(c);
            const auto source=c.id==0?"本地":c.permanent?"常驻":"轮换";
            auto *it=new QListWidgetItem(prefix(c)+"  ·  "+c.name+"   /   "+source,all_);
            it->setData(titleRole,c.name);it->setData(code,keyFor(c.name,next_));it->setData(Qt::UserRole+2,c.effect);
            it->setSizeHint(QSize(0,40));it->setToolTip((c.name+"\n"+c.effect).toHtmlEscaped());
            if(clean(c.name)==current)all_->setCurrentItem(it);
        }
        const bool network=!Sync::offlineOnly();
        refresh_->setEnabled(network&&!sync_.busy());
        refresh_->setText(sync_.busy()?"更新中…":network?"更新目录":"离线模式");
        verified_->setVisible(requiresCheck());
        if(catalog.valid()){
            const auto freshness=catalog.state==seasonal::State::Expired?"已过期":catalog.state==seasonal::State::NeedsConfirmation?"待核对":
                catalog.state==seasonal::State::CachedReference?"缓存":"已同步";
            status_->setText(QString("Encore 第三方资料 · 第 %1 期 · 轮换 %2 + 常驻 %3 · %4 %5")
                .arg(catalog.cycle).arg(size-base).arg(base).arg(freshness)
                .arg(catalog.checkedAt.toOffsetFromUtc(28800).toString("MM.dd HH:mm")));
        }else status_->setText(QString("本地条目 %1 件 · 未取到当期目录，不推测黄金名称。").arg(all_->count()));
        if(!sync_.message().isEmpty())message_->setText(sync_.message());
        updateIcons();filter();renumber();
    }
  public:
    WastesPriority(QWidget *parent,const QString &profile,int floor,int side,
                   const sea::Inventory &inv,const QStringList &keys,bool autoRefresh=true,
                   QNetworkAccessManager *transport=nullptr)
        :QDialog(parent),initial_(inv),next_(inv),sync_(*(transport?new Sync(seasonal::Challenge::Sea,profile,this,transport):Sync::shared(seasonal::Challenge::Sea,profile))),floor_(floor){
        setObjectName("wastesPriorityDialog");
        const QString scope=floor>0?sea::title(floor):QString("全局");
        setWindowTitle("海墟 · "+scope+" / "+sea::halves[side]+" 信物优先级");
        const auto night=controls::dark();
        setStyleSheet(controls::panel(QStringLiteral(R"(
          QListWidget {color:%1;font-size:13px;}
          QPlainTextEdit#wastesRankDetails {background:transparent;color:%1;font-size:12px;border:0;padding:0;}
          QListWidget::item {padding:0 8px;border-radius:6px;}
          QListWidget::item:hover {background:%2;}
          QListWidget::item:selected {background:palette(highlight);color:palette(highlighted-text);}
        )").arg(night?"#eaf0ff":"#23344c",night?"#34405e":"#e7ecf8")));
        auto root=box(this,16,9);
        auto top=row();top->addWidget(caption(scope+" · "+sea::halves[side]+"信物优先级","heading"));top->addStretch();
        refresh_=command("Refresh","更新目录");top->addWidget(refresh_);root->addLayout(top);
        status_=caption("");status_->setObjectName("wastesRankStatus");root->addWidget(status_);
        auto pair=row(12);root->addLayout(pair,1);
        auto left=new QFrame;left->setObjectName("raidCard");auto l=box(left,11,6);pair->addWidget(left,6);
        auto title=row();title->addWidget(caption("全部信物","heading"));filter_=new QLineEdit;filter_->setClearButtonEnabled(true);
        filter_->setPlaceholderText("搜索名称、类别或效果");filter_->setObjectName("wastesRankSearch");title->addWidget(filter_,1);l->addLayout(title);
        all_=new QListWidget;all_->setObjectName("wastesRankAll");all_->setIconSize({30,30});
        all_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);all_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        l->addWidget(all_,1);
        details_=new QPlainTextEdit;details_->setObjectName("wastesRankDetails");
        details_->setReadOnly(true);details_->setFrameShape(QFrame::NoFrame);
        details_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        details_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        details_->setFixedHeight(82);l->addWidget(details_);
        add_=command("Add","加入优先级");add_->setProperty("primary",true);l->addWidget(add_);
        auto right=new QFrame;right->setObjectName("raidCard");auto r=box(right,11,6);pair->addWidget(right,5);
        r->addWidget(caption("本队顺序","heading"));
        auto guidance=caption("从上到下匹配 1 件，拖动可调序。");guidance->setWordWrap(true);r->addWidget(guidance);
        order_=new QListWidget;order_->setObjectName("wastesRankOrder");order_->setDragDropMode(QAbstractItemView::InternalMove);
        order_->setDefaultDropAction(Qt::MoveAction);order_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);r->addWidget(order_,1);
        auto tools=row();up_=command("Up","上移");down_=command("Down","下移");remove_=command("Remove","移除");
        for(auto b:{up_,down_,remove_})tools->addWidget(b,1);r->addLayout(tools);
        verified_=new QCheckBox("已对照游戏核实本期目录");verified_->setObjectName("wastesRankVerify");r->addWidget(verified_);
        message_=caption("只匹配名单内的信物；没有可用项时会停止，不改选其它信物。","accent");
        message_->setWordWrap(true);message_->setMinimumHeight(35);root->addWidget(message_);
        auto actions=row();auto hint=caption(floor_==sea::endless?"无尽湍渊不限次数":"剩余次数以游戏为准；设置不会消耗信物。");actions->addWidget(hint);actions->addStretch();
        auto cancel=command("Cancel","取消"),done=command("Done","完成");done->setProperty("primary",true);actions->addWidget(cancel);actions->addWidget(done);root->addLayout(actions);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(done,&QPushButton::clicked,this,&QDialog::accept);
        connect(refresh_,&QPushButton::clicked,this,[this]{verified_->setChecked(false);sync_.refresh();});
        connect(&sync_,&Sync::changed,this,[this]{render();});
        connect(&sync_,&Sync::iconsChanged,this,[this]{updateIcons();});
        connect(verified_,&QCheckBox::toggled,this,[this]{showDetails();});
        connect(filter_,&QLineEdit::textChanged,this,[this]{filter();});
        connect(all_,&QListWidget::currentRowChanged,this,[this]{showDetails();});
        connect(all_,&QListWidget::itemDoubleClicked,this,[this]{add();});
        connect(add_,&QPushButton::clicked,this,[this]{add();});
        connect(order_,&QListWidget::currentRowChanged,this,[this]{renumber();});
        connect(order_->model(),&QAbstractItemModel::rowsMoved,this,[this]{renumber();});
        connect(up_,&QPushButton::clicked,this,[this]{shift(-1);});
        connect(down_,&QPushButton::clicked,this,[this]{shift(1);});
        connect(remove_,&QPushButton::clicked,this,[this]{delete order_->takeItem(order_->currentRow());renumber();});
        for(const auto &key:keys)for(const auto &t:inv.tokens())if(t.key==key)append(key,t.name.isEmpty()?key:t.name);
        render();
        Q_UNUSED(autoRefresh);
        resize(QSize(860,605).boundedTo(screen()->availableGeometry().size()-QSize(28,62)));
    }
    QStringList priorities()const{
        QStringList keys;for(int i=0;i<order_->count();++i)keys<<data(order_->item(i));return keys;
    }
    sea::Inventory inventory()const{
        auto out=next_;const auto keys=priorities();
        for(int i=0;i<int(next_.golden.size());++i)if(!keys.contains("gold"+QString::number(i+1))){
            out.golden[i]=initial_.golden[i];out.affinity[i]=initial_.affinity[i];
        }
        return out;
    }
};
} // namespace okww::aurora
