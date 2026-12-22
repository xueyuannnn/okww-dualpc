#pragma once
#include "endgame_plan.hpp"
#include "wastes_read.hpp"

namespace okww::runtime::raid::sea {
// A bounded orchestration layer. Tests drive exactly this path with recorded
// OCR lines and portrait observations, without starting the device/GUI host.
struct Transport {
    std::function<Screen()> read;
    std::function<void(QPointF,double)> select;
    std::function<void(QPointF,int)> scroll;
    std::function<void()> closePicker;
    std::function<void()> wait;
    std::function<void(const QString&)> info;
    std::function<QStringList(int,double)> lineup;
    std::function<std::optional<QPointF>(const QString&)> portrait;
    std::function<void(const Decision&)> battle;
    bool inspectOnly=false;
    std::function<void(int)> observePicker;
    std::function<void(const QString&)> pickerTrace;
    std::function<bool()> enteredArena;
    std::function<bool()> sameRecordRoster;
    std::function<bool(QPointF)> recordBadge;
    std::function<TokenSlot(int,double)> tokenSlot;
    std::function<std::optional<int>(QPointF)> selectorCount;
    CardVisible pickerCardVisible;
    std::function<Screen()> readSettlement;
    std::function<void()> waitSettlement;
    std::function<quint64()> frameVersion;
};
// This is a welcome screen for a new cycle, not a reset/overwrite prompt.
inline bool enterCurrentMap(const Transport &io,Screen &screen,QString &reason,bool legacy=false){
    bool confirmed=false,sawRecap=false,dismissed=false,sawUnlock=false;
    for(int n=0;n<20;++n){
        screen=io.read();
        if(destructivePrompt(screen)){reason="出现重置、覆盖或放弃提示，未确认";return false;}
        if(seasonRecap(screen)){
            sawRecap=true;
            if(!confirmed)if(auto accept=recapConfirm(screen)){
                if(io.info)io.info("已识别海墟上期回顾，确认后重新核对地图");
                io.select(accept->at,.8);confirmed=true;
            }
        }else if(tokenUnlockOverlay(screen)){
            sawUnlock=true;
            if(!dismissed)if(auto target=tokenUnlockDismiss(screen)){
                if(io.info)io.info("已识别海墟解锁信物提示，关闭后复核本期地图");
                io.select(target->at,.8);dismissed=true;
            }
        }else if(isMap(screen)||(legacy&&isDetail(screen)))return true;
        if(n<19)io.wait();
    }
    if(sawUnlock){
        reason=dismissed?"已关闭解锁信物，但未确认本期海墟地图":"解锁信物提示未核实关闭位置，请点击空白处关闭";
        return false;
    }
    reason=sawRecap?(confirmed?"已确认上期回顾，但未返回本期海墟地图":"海墟上期回顾的确定按钮未核实，请手动确认"):"未确认海墟地图";
    return false;
}
inline const QString axisScopeKey=QStringLiteral("_sea_stage_axes");
inline QJsonArray axes(const Decision &d){
    QJsonArray out;
    for(int i=0;i<2;++i)if(d.configured[i]&&!d.teams[i].isEmpty()&&d.teams[i].size()<=3)
        out<<QJsonArray::fromStringList(signature(d.teams[i]));
    return out;
}
inline bool allowAxis(const QJsonArray &allowed,const QStringList &observed){
    if(observed.isEmpty()||observed.size()>3||observed.contains(QString{}))return false;
    const QJsonArray actual=QJsonArray::fromStringList(signature(observed));
    for(const auto &v:allowed)if(v.toArray()==actual)return true;
    return false;
}
class Driver {
    Stages s_;
    const Directory &dir_;
    const QJsonObject &cfg_;
    Transport io_;
    InventoryView live_;
    Enemies enemies_;
    Screen screen_;
    bool enteredMap_=false;
    int rolloverRecoveries_=0;
    int level_=0;
    Landmark landmark_;
    Detail layout_;
    QString fault_;
    QHash<int,QString> confirmedPickerNames_;
    QSet<QString> pickerVisits_;
    int pickerPreviewBudget_=0;
    static int pickerSlot(const Cell &cell){return cell.tier*8+cell.column;}
    bool previewInput(const Cell &cell){
        if(pickerPreviewBudget_<=0||!sameVisibleCell(cell))return false;
        --pickerPreviewBudget_;
        io_.select(cell.at,.38);
        return true;
    }
    void tracePicker(const QString &reason){
        if(!io_.pickerTrace)return;
        QStringList cells;
        for(const auto &cell:pickerCells())cells<<QString("%1/%2:%3@%4").arg(cell.tier).arg(cell.column).arg(cell.name).arg(cell.at.y(),0,'f',2);
        io_.pickerTrace(reason+" · "+selectorName(screen_)+" · "+
            (action(screen_,{"携带","攜带"})?"携带可见":"无携带")+" · "+cells.join(" | "));
    }
    bool fail(QString reason){
        if(fault_.isEmpty())fault_=title(level_)+" · "+reason;
        return false;
    }
    bool read(bool allowScoreChange=false,bool focusSettlement=false){
        screen_=focusSettlement&&io_.readSettlement?io_.readSettlement():io_.read();
        // "重置" by itself is a normal inactive action beside the real start
        // button. A confirmation modal is never an invitation to proceed.
        const bool record=recordReviewHeading(screen_)||recordOffer(screen_).has_value();
        if(record){
            // During settlement, an animating record modal may be recognizable
            // before its digits or buttons. Reading it is not permission to click.
            if(allowScoreChange)return true;
            return fail(recordReviewHold+"：仍在覆盖画面，保留原纪录，未点击");
        }
        if(destructivePrompt(screen_))return fail("出现重置、覆盖或放弃提示，未确认");
        return true;
    }
    template<class F> bool until(F wanted,int tries=6){
        for(int i=0;i<tries;++i){
            if(!read())return false;
            if(wanted())return true;
            if(i+1<tries)io_.wait();
        }
        return false;
    }
    bool verify(){
        const auto found=detail(screen_,landmark_,level_);
        if(!found)return false;
        if(landmark_.name.isEmpty()&&!found->confirmedName.isEmpty()){
            landmark_.name=found->confirmedName;
            if(io_.info)io_.info(title(level_)+" · 已从同层上下半标题补全海域名："+landmark_.name);
        }
        layout_=*found;return true;
    }
    bool observeCompleted(){
        if(!io_.recordBadge)return true;
        QMap<int,int> candidates;
        for(const int level:s_.selectedLevels()){
            if(live_.done(level))continue;
            if(const auto record=mapRecord(screen_,level);record&&reachesS(level,record->score,record->shownS)&&
               (record->shownS.value_or(false)||io_.recordBadge(record->label.at)))
                candidates[level]=record->score;
        }
        if(candidates.isEmpty())return true;
        io_.wait();
        if(!read())return false;
        for(auto it=candidates.cbegin();it!=candidates.cend();++it){
            const auto record=mapRecord(screen_,it.key());
            if(!record||!reachesS(it.key(),record->score,record->shownS)||record->score!=it.value()||
               (!record->shownS.value_or(false)&&!io_.recordBadge(record->label.at)))continue;
            live_.skipped<<it.key();
            if(io_.info)io_.info(title(it.key())+QString(" · 已确认本期 S 纪录 %1 分，跳过").arg(it.value()));
        }
        return true;
    }
    bool recoverRollover(){
        if(rolloverRecoveries_>=2)return fail("海墟周期弹窗重复出现，未继续点击");
        ++rolloverRecoveries_;
        QString issue;
        if(!enterCurrentMap(io_,screen_,issue))return fail(issue);
        return true;
    }
    bool navigate(){
        if(!enteredMap_){
            QString issue;
            if(!enterCurrentMap(io_,screen_,issue))return fail(issue);
            enteredMap_=true;
        }else if(!until([&]{return isMap(screen_)||seasonRecap(screen_)||tokenUnlockOverlay(screen_);})){
            return fail("未确认海墟地图");
        }else if(seasonRecap(screen_)||tokenUnlockOverlay(screen_)){
            if(!recoverRollover())return false;
        }
        MapSearch search;
        auto ensureMap=[&](const QString &lostReason,bool &recovered)->bool{
            recovered=false;
            if(isMap(screen_))return true;
            if(seasonRecap(screen_)||tokenUnlockOverlay(screen_)){
                if(!recoverRollover())return false;
                search={};
                recovered=true;
                return true;
            }
            return fail(lostReason);
        };
        for(int n=0;n<46;++n){
            bool recovered=false;
            if(!ensureMap("离开海墟地图",recovered))return false;
            if(recovered)continue;
            if(!observeCompleted())return false;
            if(live_.skipped.contains(level_))return true;
            if(!ensureMap("关卡复核期间离开海墟地图",recovered))return false;
            if(recovered)continue;
            auto marker=ship(screen_,level_);
            if(marker&&marker->scoped){
                const auto prior=*marker;
                io_.wait();
                if(!read())return false;
                if(!ensureMap("关卡复核期间离开海墟地图",recovered))return false;
                if(recovered)continue;
                marker=ship(screen_,level_);
                if(marker&&(marker->name!=prior.name||std::abs(marker->target.x()-prior.target.x())>.025||
                           std::abs(marker->target.y()-prior.target.y())>.035))marker.reset();
            }
            if(marker){
                landmark_=*marker;
                io_.select(landmark_.target,.8);
                if(!until([&]{return verify()||seasonRecap(screen_)||tokenUnlockOverlay(screen_);}))
                    return fail("层名或上下半队伍位置未能复核");
                if(seasonRecap(screen_)||tokenUnlockOverlay(screen_)){
                    if(!recoverRollover())return false;
                    search={};
                    continue;
                }
                // If the map badge was absent or cropped, verify the saved
                // record again on the exact floor detail before any setup.
                if(const auto prior=savedDetailScore(screen_,landmark_,level_);prior&&savedDetailIsS(screen_,landmark_,level_,*prior)){
                    const auto version=io_.frameVersion?io_.frameVersion():0;
                    io_.wait();
                    if(!read())return false;
                    const auto second=savedDetailScore(screen_,landmark_,level_);
                    if((io_.frameVersion&&io_.frameVersion()<=version)||!second||*second!=*prior||
                       !savedDetailIsS(screen_,landmark_,level_,*second))
                        return fail(recordReviewHold+"：开打前的已有纪录读数未复核一致，未启动本关");
                    io_.select({.941,.059},.75);
                    if(!until([&]{return isMap(screen_)&&!seasonRecap(screen_);},14))
                        return fail(recordReviewHold+"：已有纪录已核实，但未确认返回地图，未重新挑战");
                    live_.skipped<<level_;
                    if(io_.info)io_.info(title(level_)+QString(" · 详情页两次确认已有 S 纪录 %1 分，跳过").arg(*prior));
                    return true;
                }
                if(io_.info)io_.info(title(level_)+" · 已核对目标关卡及上下半标题");
                for(int half=0;half<2;++half)
                    if(!layout_.enemies[half].isEmpty())enemies_[level_][half]=layout_.enemies[half];
                    else if(layout_.noEnemyTraits[half]){
                        enemies_[level_][half]=QSet<int>{};
                        if(io_.info)io_.info(title(level_)+(half?" 下半":" 上半")+QString("：已读取怪物特性为无，不使用抗性兜底"));
                    }
                    else if(enemies_.value(level_)[half].has_value()&&io_.info)
                        io_.info(title(level_)+(half?" 下半":" 上半")+QString("：画面未读到明确抗性，采用本期关卡资料"));
                return true;
            }
            int direction=mapDirection(screen_,level_);
            if(!direction&&search.swept==0){
                // Give moving map cards a chance to settle before sweeping.
                for(int wait=0;wait<2&&!direction&&!marker;++wait){
                    io_.wait();
                    if(!read())return false;
                    if(!ensureMap("关卡复核期间离开海墟地图",recovered))return false;
                    if(recovered){marker.reset();break;}
                    marker=ship(screen_,level_);
                    direction=mapDirection(screen_,level_);
                }
                if(recovered||marker)continue; // re-enter the same validated branch, no guess
            }
            const auto step=search.next(direction);
            if(!step)return fail("已向两侧查找，仍无法唯一核实目标层；未点击其他关卡");
            if(io_.info&&(n==0||search.swept==1))
                io_.info(title(level_)+(search.swept?" · 地图定位不完整，分段向两侧查找":" · 按已识别的关卡标记滚动查找"));
            io_.scroll({.52,.50},step);
            if(!read())return false;
        }
        return fail("未在地图找到已勾选关卡");
    }
    QStringList observed(int side)const{
        const double y=layout_.teamY.at(side);
        QList<QPair<double,QString>> words;
        for(const auto &w:screen_){
            if(w.x()<.53||w.x()>.783||std::abs(w.y()-y)>.06)continue;
            auto id=dir_.id(w.text);if(!id.isEmpty())words.append({w.x(),id});
        }
        std::sort(words.begin(),words.end());
        QStringList ids;for(const auto &word:words)ids<<word.second;
        if(ids.size()!=3&&io_.lineup){
            const auto visual=io_.lineup(side,y);
            if(!visual.isEmpty())return visual;
        }
        return ids;
    }
    bool atCards()const{
        return has(screen_,"角色详情")||has(screen_,"角色列表")||has(screen_,"选择角色");
    }
    bool editLineup(int side,const QStringList &expected){
        if(expected.isEmpty())return true; // explicit "keep game formation"
        if(observed(side)==expected)return true;
        io_.select({.451,layout_.teamY[side]},.8);
        if(!until([&]{return verify()&&atCards();}))return fail(halves[side]+"角色列表未确认");
        // Remove only positively identified members, in reverse slot order;
        // never probe a different card to learn an unknown portrait.
        for(int edit=0;edit<7;++edit){
            const auto before=observed(side);
            if(before==expected)return true;
            if(before.size()>3||before.contains(QString{}))return fail(halves[side]+"当前队伍识别不完整");
            int keep=0;while(keep<before.size()&&keep<expected.size()&&before[keep]==expected[keep])++keep;
            const bool remove=keep<before.size();
            const auto target=remove?before.last():expected[keep];
            bool found=false;
            for(int pass=0;pass<12;++pass){
                if(!verify()||!atCards())return fail("编队页发生变化");
                const auto visible=unique(screen_,[&](const Word &w){
                    return w.x()>.03&&w.x()<.28&&w.y()>.17&&w.y()<.87&&dir_.id(w.text)==target;
                });
                auto hit=visible?std::optional<QPointF>(visible->at):
                    io_.portrait?io_.portrait(target):std::optional<QPointF>{};
                if(hit&&hit->x()>.03&&hit->x()<.28&&hit->y()>.17&&hit->y()<.87){
                    io_.select(*hit,.48);found=true;break;
                }
                io_.scroll({.16,.53},pass==0?50:-5);
                if(!read())return false;
            }
            if(!found)return fail(halves[side]+"未找到角色："+dir_.display.value(target,target));
            auto after=before;
            if(remove)after.removeLast();else after<<target;
            if(!until([&]{return verify()&&observed(side)==after;},4))return fail(halves[side]+"角色变更未确认："+dir_.display.value(target,target));
        }
        return fail("超出编队校验次数");
    }
    bool openPicker(int side){
        if(!verify())return fail("信物操作前无法确认关卡");
        confirmedPickerNames_.clear();pickerVisits_.clear();pickerPreviewBudget_=24;
        io_.select({.852,layout_.teamY[side]},.9);
        return until([&]{return isSelector(screen_);})||fail("信物一览未打开");
    }
    bool closePicker(){
        io_.closePicker();
        return until([&]{return verify();})||fail("未返回当前层的海域详情");
    }
    QList<Cell> pickerCells()const{return readBank(screen_,io_.pickerCardVisible);}
    std::optional<Cell> sameVisibleCell(const Cell &previous)const{
        const auto cells=pickerCells();
        const auto found=std::find_if(cells.cbegin(),cells.cend(),[&](const Cell &cell){
            return cell.tier==previous.tier&&cell.column==previous.column&&
                std::abs(cell.at.y()-previous.at.y())<=.023&&(!previous.visual||cell.visual);
        });
        return found==cells.cend()?std::optional<Cell>{}:*found;
    }
    std::optional<Cell> preview(const Token &token,bool &blocked){
        const auto bank=s_.inventory.tokens();
        const auto expected=normalized(token.name);
        const auto identity=[&](const QString &title){
            QString key;
            for(const auto &entry:bank)if(tokenTitleMatches(title,entry.name)){
                if(!key.isEmpty())return QString{};
                key=normalized(entry.name);
            }
            return key;
        };
        auto candidates=previewCells(token,pickerCells());
        // No reason to flick through cards whose abbreviated titles already
        // prove they are other known items. Only genuinely ambiguous/blank
        // ones need the right-hand preview as a disambiguator.
        candidates.erase(std::remove_if(candidates.begin(),candidates.end(),[&](const Cell &cell){
            const auto recognized=confirmedPickerNames_.value(pickerSlot(cell));
            if(!recognized.isEmpty()&&recognized!=expected)return true;
            const auto hint=normalized(cell.name);
            if(hint.size()<2||tokenPreviewHint(cell.name,token.name))return false;
            return std::any_of(bank.cbegin(),bank.cend(),[&](const Token &other){
                return other.tier==token.tier&&other.key!=token.key&&!other.name.isEmpty()&&
                       tokenPreviewHint(cell.name,other.name);
            });
        }),candidates.end());
        for(const auto &cell:candidates){
            if(!isSelector(screen_)||pickerPreviewBudget_<=0)return {};
            const auto slot=pickerSlot(cell);
            const auto visit=QString::number(slot)+":"+token.key+
                (tokenPreviewHint(cell.name,token.name)?":"+QString::number(qRound(cell.at.y()*16)):QString{});
            if(pickerVisits_.contains(visit)||!sameVisibleCell(cell))continue;
            pickerVisits_.insert(visit);
            // Already-selected complete title is not enough to associate a
            // counter with a card: every candidate gets its own preview.
            const auto hint=normalized(cell.name);
            if(cell.visual&&!tokenPreviewHint(cell.name,token.name)&&
               confirmedPickerNames_.value(slot)!=expected&&tokenTitleMatches(selectorName(screen_),token.name)){
                // A blank label beside a stale right pane cannot prove selection.
                // Hop to a second verified card first, which is preview-only.
                bool anchored=false;
                for(const auto &other:candidates){
                    if((other.column==cell.column&&other.tier==cell.tier)||!sameVisibleCell(other))continue;
                    if(!previewInput(other))continue;
                    if(until([&]{return isSelector(screen_)&&!selectorName(screen_).isEmpty()&&
                                          !tokenTitleMatches(selectorName(screen_),token.name);},3)){
                        anchored=true;break;
                    }
                    if(!fault_.isEmpty()||!isSelector(screen_))return {};
                }
                if(!anchored)continue;
            }
            tracePicker("点看 "+token.name+" / "+QString::number(slot));
            if(!previewInput(cell))continue;
            QString prior,known;
            int steady=0;
            const bool matched=until([&]{
                if(!isSelector(screen_))return false;
                const auto raw=selectorName(screen_);
                known=identity(raw);
                const auto title=known.isEmpty()?normalized(raw):known;
                if(title.isEmpty()){steady=0;prior.clear();return false;}
                steady=title==prior?steady+1:1;
                prior=title;
                return steady>=2;
            },4);
            tracePicker(QString("取名 %1 / 期望 %2 / 连续 %3").arg(prior,expected).arg(steady));
            if(!matched){
                if(!fault_.isEmpty()||!isSelector(screen_))return {};
                continue;
            }
            const auto stable=sameVisibleCell(cell);
            if(!stable)continue;
            if(!known.isEmpty())confirmedPickerNames_[slot]=known;
            if(known!=expected)continue;
            if(!rejected(screen_)&&action(screen_,{"携带","攜带"}))return stable;
            blocked=true;
            return {};
        }
        tracePicker("当前视口找不到 "+token.name);
        return {};
    }
    std::optional<int> verifiedCount(const Token &token,const Cell &previous)const{
        if(!isSelector(screen_)||!tokenTitleMatches(selectorName(screen_),token.name))return {};
        const auto shown=sameVisibleCell(previous);
        if(!shown)return {};
        const auto focused=shown->left?shown->left:(io_.selectorCount?io_.selectorCount(shown->at):std::optional<int>{});
        if(!focused||*focused<0||*focused>2)return {};
        return focused;
    }
    Route currentPlan(const Decision &locked,const std::array<QString,2> &committed)const{
        auto fixed=s_;
        auto row=s_.effective(level_);
        for(int i=0;i<2;++i){
            row[i].team=locked.teams[i];
            row[i].automatic=false;
            if(!committed[i].isEmpty()){row[i].token=committed[i];row[i].priority.clear();}
        }
        if(fixed.sharing)fixed.setFloorPriority(level_,true);
        fixed.rows[level_-1]=row;
        return plan(fixed,dir_,cfg_,live_,enemies_);
    }
    bool carry(int side,Decision &decision,std::array<QString,2> &committed){
        if(!io_.tokenSlot)return fail("开战前无法确认信物槽");
        const auto requested=s_.effective(level_)[side];
        QString key=requested.ranks()?QString{}:requested.token;
        if(key=="auto"){
            const auto suggested=currentPlan(decision,committed);
            if(!suggested.error.isEmpty())return fail(suggested.error);
            key=suggested.stages.value(level_).tokens[side];
        }
        const bool fallback=!requested.ranks()&&key.isEmpty();
        if(fallback){
            if(!requested.token.isEmpty())return fail(halves[side]+"优先级无已确认且可携带的信物");
            TokenSlot slot=TokenSlot::Unknown,prior=TokenSlot::Unknown;
            if(!until([&]{
                if(!verify()){prior=TokenSlot::Unknown;return false;}
                slot=io_.tokenSlot(side,layout_.teamY[side]);
                const bool stable=slot!=TokenSlot::Unknown&&prior==slot;
                prior=slot;return stable;
            },6))return fail(halves[side]+"信物槽未识别，未开战");
            if(slot==TokenSlot::Equipped){
                if(io_.info)io_.info(halves[side]+"未配置信物，沿用已装备信物");
                return true;
            }
        }
        if(!openPicker(side))return false;
        const auto bank=s_.inventory.tokens();
        const bool unlimitedProbe=fallback||qEnvironmentVariable("OKWW_QA_RAID_SINGLE_BATTLE")=="1";
        tracePicker("进入"+halves[side]+"信物页");
        int scrollBudget=13;
        QSet<QString> scrolledViews;
        const QStringList candidates=requested.ranks()?requested.priority:QStringList{key};
        auto pickKey=[&](const QString &wanted)->std::optional<Token>{
            const auto it=std::find_if(bank.cbegin(),bank.cend(),[&](const auto &t){
                return t.key==wanted&&!t.name.isEmpty()&&(!unlimitedProbe||(!t.finite()&&t.key.startsWith("coin")));
            });
            if(it!=bank.cend())return *it;
            return {};
        };
        for(const auto &candidate:candidates){
            if(!fault_.isEmpty()||!isSelector(screen_))return fail("信物预览期间页面已变化，未携带");
            key=candidate;
            if(scrollBudget<=0||pickerPreviewBudget_<=0)break;
            std::optional<Token> chosen;
            std::optional<Cell> cell;
            bool matchedButBlocked=false;
            const auto inspect=[&]{
                if(!fallback){
                    chosen=pickKey(key);
                    return chosen?preview(*chosen,matchedButBlocked):std::optional<Cell>{};
                }
                const auto cells=pickerCells();
                for(int i=-1;i<elements.size();++i){
                    const int attribute=decision.attributes[side];
                    const int n=i<0?attribute:i;
                    if(n<0||(i>=0&&i==attribute))continue;
                    const auto token=pickKey("coin"+QString::number(n));
                    if(!token||previewCells(*token,cells).isEmpty())continue;
                    bool blocked=false;
                    if(const auto hit=preview(*token,blocked)){chosen=token;return hit;}
                    if(!fault_.isEmpty()||!isSelector(screen_))break;
                }
                return std::optional<Cell>{};
            };
            cell=inspect();
            for(int i=0;i<(fallback?6:4)&&!cell&&!matchedButBlocked&&scrollBudget>0&&pickerPreviewBudget_>0;++i){
                if(!fault_.isEmpty()||!isSelector(screen_))return fail("信物预览期间页面已变化，未携带");
                const int step=i==0?19:-6;
                QString view=key+":"+QString::number(step)+":";
                for(const auto &visible:pickerCells()){
                    view+=QString::number(pickerSlot(visible))+","+QString::number(qRound(visible.at.y()*24))+";";
                }
                if(scrolledViews.contains(view))break; // a clipped/scrolled boundary is unchanged
                scrolledViews<<view;
                --scrollBudget;
                io_.scroll({.34,.53},step);
                if(!read()||!isSelector(screen_))return fail("信物列表已变化");
                if(io_.observePicker)io_.observePicker(i+1);
                tracePicker("滚动"+QString::number(step));
                cell=inspect();
            }
            if(!fault_.isEmpty()||!isSelector(screen_))return fail("信物预览期间页面已变化，未携带");
            if(!cell||!chosen){
                if(!fallback&&requested.ranks()&&!unlimitedProbe&&pickerPreviewBudget_>0){
                    if(io_.info)io_.info(halves[side]+(matchedButBlocked?"已识别但「携带」不可用：":"未找到可核实卡片：")+
                                (chosen?chosen->name:key)+"；按优先级查下一项");
                    continue;
                }
                closePicker();
                if(pickerPreviewBudget_<=0)return fail(halves[side]+"信物核对次数已达上限，保留现场，请检查当前优先级");
                return fail(fallback?halves[side]+"未找到可核对的不限次数古币，未开战":
                                  halves[side]+(matchedButBlocked?"已识别但不可携带：":"指定信物不可见或名称不唯一：")+
                                  (chosen?chosen->name:key));
            }
            const auto &item=*chosen;
            if(!until([&]{
                if(!isSelector(screen_)||rejected(screen_)||!tokenTitleMatches(selectorName(screen_),item.name)||
                   !action(screen_,{"携带","攜带"}))return false;
                if(!unlimitedProbe||(cell->left&&*cell->left==-1))return true;
                QString desc;for(const auto &w:screen_)if(w.x()>.63&&w.y()>.18&&w.y()<.88)desc+=w.text;
                return desc.contains(QRegularExpression("不限制使用次[数數]|不限(?:制)?次[数數]|无使用次数限制|无限次"));
            },5)){
                if(requested.ranks()&&!unlimitedProbe&&fault_.isEmpty()&&isSelector(screen_)){
                    if(io_.info)io_.info(halves[side]+"选定后的全名或「携带」未持续确认："+item.name+"；查下一项");
                    continue;
                }
                return fail("未确认可携带："+item.name);
            }
            if(level_!=endless&&item.finite()){
                const auto remaining=verifiedCount(item,*cell);
                if(remaining)live_.confirmed[key]=*remaining;
                const int required=side==1&&committed[0]==key?2:1;
                if(!remaining||*remaining<required){
                    if(requested.ranks()){
                        if(io_.info)io_.info(halves[side]+(remaining?"当前剩余次数不足：":"剩余次数未读清：")+item.name+"；查下一项");
                        continue;
                    }
                    return fail(item.name+"剩余次数不明或不足，未携带");
                }
            }
            const auto button=action(screen_,{"携带","攜带"});
            if(!button)return fail("未确认携带按钮");
            if(unlimitedProbe&&io_.info)io_.info("已核对不限次数信物："+item.name);
            io_.select(button->at,.85);
            int ready=0;
            if(!until([&]{
                if(!verify()||io_.tokenSlot(side,layout_.teamY[side])!=TokenSlot::Equipped){ready=0;return false;}
                return ++ready>=2;
            },7))return fail(halves[side]+"未确认已装备："+item.name+"，未开战");
            decision.tokens[side]=item.key;
            committed[side]=item.key;
            if(io_.info)io_.info(halves[side]+(fallback?"未配置信物，已装备不限次数的":"已按计划装备：")+item.name);
            return true;
        }
        closePicker();
        return fail(halves[side]+"按设定顺序核对后无可确认信物，未开战");
    }
    bool readyTokens(){
        int ready=0;
        std::array<TokenSlot,2> status{TokenSlot::Unknown,TokenSlot::Unknown};
        if(until([&]{
            if(!verify()||!io_.tokenSlot){ready=0;return false;}
            for(int i=0;i<2;++i)status[i]=io_.tokenSlot(i,layout_.teamY[i]);
            if(std::any_of(status.begin(),status.end(),[](auto s){return s!=TokenSlot::Equipped;})){ready=0;return false;}
            return ++ready>=2;
        },6))return true;
        for(int i=0;i<2;++i)if(status[i]!=TokenSlot::Equipped)return fail(halves[i]+"信物槽为空或未核实，未开战");
        return fail("未核实两队已装备信物，未开战");
    }
    bool verifyLineups(Decision &decision,const QString &phase){
        std::array<QStringList,2> teams;
        std::array<bool,2> matched{};
        int stable=0;
        if(!until([&]{
            if(!verify()){stable=0;return false;}
            for(int i=0;i<2;++i){
                teams[i]=observed(i);
                matched[i]=!teams[i].isEmpty()&&!teams[i].contains(QString{})&&
                    (decision.teams[i].isEmpty()||teams[i]==decision.teams[i]);
            }
            if(!matched[0]||!matched[1]||conflict(teams[0],teams[1])){stable=0;return false;}
            return ++stable>=2;
        },7)){
            for(int i=0;i<2;++i)if(!matched[i])return fail(phase+" · "+halves[i]+"队伍未核实");
            return fail(phase+" · 未能稳定核对两队，或上下半角色重复");
        }
        decision.teams=teams;
        return true;
    }
    bool setup(Decision &decision){
        const auto route=plan(s_.lineupsOnly(),dir_,cfg_,live_,enemies_);
        if(!route.error.isEmpty())return fail(route.error);
        decision=route.stages.value(level_);
        if(decision.level!=level_)return fail("当前关卡不属于执行计划");
        bool reused=true;
        for(int i=0;i<2;++i){
            if(!decision.teams[i].isEmpty()&&observed(i)!=decision.teams[i])reused=false;
            if(!editLineup(i,decision.teams[i]))return false;
        }
        if(!verifyLineups(decision,"选择信物之前"))return false;
        if(io_.info)io_.info(title(level_)+(reused?" · 场内两队与配置一致，已核对，开始选信物":
                                                " · 已完成编队并核对两队，开始选信物"));
        std::array<QString,2> committed{};
        for(int i=0;i<2;++i)if(!carry(i,decision,committed))return false;
        return verifyLineups(decision,"开战前")&&readyTokens();
    }
    void waitForSettlementFrame(){if(io_.waitSettlement)io_.waitSettlement();else io_.wait();}
    bool finish(const Decision &d,int trustedTotal=-1){
        int total=trustedTotal;
        const auto waitForScore=[&](bool allowModal){
            enum class Destination {Unknown,Map,Detail,Result};
            Destination previous=Destination::Unknown;
            auto lastFrame=io_.frameVersion?io_.frameVersion():0;
            // Submitting the score can briefly expose the area under the
            // delayed overwrite dialog. The settlement poll waits 220 ms
            // between reads, so keep looking for the dialog for about 2 s.
            constexpr int firstReturnPoll=9;
            for(int n=0;n<18;++n){
                if(n>0)waitForSettlementFrame();
                if(!read(true,true))return false;
                if(io_.frameVersion){
                    const auto current=io_.frameVersion();
                    if(current<=lastFrame)continue;
                    lastFrame=current;
                }
                if(allowModal&&recordOffer(screen_))return true;
                auto destination=Destination::Unknown;
                if(!recordReviewHeading(screen_)&&!has(screen_,"是否覆盖")){
                    if(isMap(screen_))destination=Destination::Map;
                    else if(detail(screen_,landmark_,level_))destination=Destination::Detail;
                    else if(result(screen_)==Result::Settled)destination=Destination::Result;
                }
                if(n>=firstReturnPoll&&destination!=Destination::Unknown&&destination==previous)return true;
                previous=destination;
            }
            return false;
        };
        if(result(screen_)==Result::NeedsConfirm){
            const auto accept=scoreConfirm(screen_);
            const auto score=settlementConfirmedTotal(screen_);
            if(!accept||!score)return fail("未确认成绩按钮位置或总分");
            total=*score;
            io_.select(accept->at,.22);
            if(io_.info)io_.info(title(level_)+QString(" · 已提交游戏的确认成绩按钮：%1 / %2")
                .arg(landmark_.name.isEmpty()?QString("海域名未读到"):landmark_.name).arg(total));
            if(!waitForScore(true))return fail(recordReviewHold+"：已提交确认成绩，但未核对覆盖弹窗或返回页面；不重复点击");
        }
        if(const auto change=recordOffer(screen_)){
            if(!recordBelongsToRun(*change,level_,landmark_.name,total))
                return fail(recordReviewHold+QString("：未替换原纪录（本场：%1 / %2，弹窗：%3 / %4）")
                    .arg(landmark_.name.isEmpty()?QString("未知海域"):landmark_.name).arg(total)
                    .arg(change->landmark).arg(change->newScore));
            const bool higher=change->newScore>change->oldScore;
            const auto rosterMatches=[&]{return io_.sameRecordRoster&&io_.sameRecordRoster();};
            int rosterFrames=higher&&rosterMatches()?1:0;
            auto lastFrame=io_.frameVersion?io_.frameVersion():0;
            std::optional<RecordChange> verified;
            for(int n=0;n<14;++n){
                waitForSettlementFrame();
                if(!read(true,true))return false;
                if(io_.frameVersion){
                    const auto current=io_.frameVersion();
                    if(current<=lastFrame)continue;
                    lastFrame=current;
                }
                if(const auto stable=recordOffer(screen_)){
                    if(!matchingRecordOffer(*change,*stable,level_))
                        return fail(recordReviewHold+QString("：两帧关卡、分数或按钮不一致，未点击"
                            "（首帧：%1 原 %2 / 新 %3；复核帧：%4 原 %5 / 新 %6）")
                            .arg(change->landmark).arg(change->oldScore).arg(change->newScore)
                            .arg(stable->landmark).arg(stable->oldScore).arg(stable->newScore));
                    if(higher)rosterFrames=rosterMatches()?rosterFrames+1:0;
                    if(!higher||rosterFrames>=2){verified=stable;break;}
                }else if(!recordReviewHeading(screen_)){
                    return fail(recordReviewHold+"：复核期间离开了覆盖弹窗，未点击");
                }else{
                    rosterFrames=0;
                }
            }
            if(!verified)return fail(recordReviewHold+(higher?
                "：未取得连续两张可核对六个角色及站位的新画面，未替换原纪录":
                "：未取得可复核的覆盖弹窗新画面，未点击"));
            io_.select(higher?verified->confirm:verified->cancel,.22);
            if(io_.info)io_.info(higher?
                QString("海墟同角色同站位，已提交更高纪录：%1 → %2").arg(verified->oldScore).arg(verified->newScore):
                QString("海墟本次 %1 分未超过原纪录 %2 分，已选择保留原纪录").arg(verified->newScore).arg(verified->oldScore));
            if(!waitForScore(false))return fail(recordReviewHold+"：已提交选择，但未核实返回，不重复点击");
        }
        if(!isMap(screen_)&&!isDetail(screen_)){
            if(result(screen_)!=Result::Settled)return fail("尚未确认结算");
            const auto back=scoreReturn(screen_);
            if(!back)return fail("没有返回海墟入口");
            const int score=shownTotal(screen_);
            io_.select(back->at,.35);
            if(io_.info)io_.info(title(level_)+(score>=0?QString(" · 已核对结算 %1 分，脚本已点击%2").arg(score).arg(back->text):
                QString(" · 已核对结算，脚本已点击%1").arg(back->text)));
            if(!until([&]{return isMap(screen_)||verify();},14))return fail("返回后未确认当前海域");
        }else if(io_.info){
            io_.info(title(level_)+" · 确认成绩后游戏已直接返回海域，没有再点结算返回按钮");
        }
        if(isDetail(screen_)){
            // Only the verified detail page's close icon; never select reset.
            if(!verify())return fail("无法确认返回到本层详情");
            io_.select({.941,.059},.75);
            if(!until([&]{return isMap(screen_);}))return fail("未能返回海墟地图");
        }
        live_.confirm(d,true,s_.inventory);
        return true;
    }
    bool challenge(const Decision &d,int retries){
        const auto start=action(screen_,{"开启挑战","开始挑战","再次挑战"},.73,.85);
        if(!start||!verify())return fail("未确认当前层开始按钮");
        io_.select(start->at,1.5);
        for(int n=0;n<=retries;++n){
            bool blocked=false,needsTokens=false;
            // The real loading splash may contain both “冥歌海墟” and “海域”.
            // Absence of the menu is not proof of entry either. Wait for HUD
            // or the exact live challenge objective without clicking again.
            const bool observed=until([&]{
                if(has(screen_,"需要携带信物")||has(screen_,"均需要携带")){
                    blocked=needsTokens=true;return true;
                }
                if(has(screen_,"取消")){blocked=true;return true;}
                if(isDetail(screen_)||isSelector(screen_))return false;
                return io_.enteredArena&&io_.enteredArena();
            },24);
            if(needsTokens)return fail("游戏要求上下半队伍都携带信物，未进入挑战");
            if(!observed||blocked)return fail("未确认进入挑战");
            if(io_.info)io_.info(title(level_)+" · 已进入战斗场地");
            io_.battle(d);
            auto outcome=Result::None;
            for(int frame=0;frame<24;++frame){
                if(!read(false,true))return false;
                outcome=result(screen_);
                if(outcome!=Result::None)break;
                if(frame+1<24)waitForSettlementFrame();
            }
            if(outcome==Result::None)return fail("无法确认结算，未扣信物");
            if(result(screen_)==Result::Failed){
                if(n>=retries)return fail("挑战失败，未扣信物");
                const auto retry=action(screen_,{"再次挑战"},.48,.7);
                if(!retry)return fail("未识别重试按钮，未扣信物");
                io_.select(retry->at,1.5);continue;
            }
            return finish(d);
        }
        return fail("挑战未结算");
    }
  public:
    Driver(Stages stages,const Directory &d,const QJsonObject &cfg,Transport io,Enemies fallback={})
        :s_(std::move(stages)),dir_(d),cfg_(cfg),io_(std::move(io)),enemies_(std::move(fallback)){}
    const InventoryView &ledger()const{return live_;}
    QString finishExisting(const Decision &d,int trustedTotal=-1){
        level_=d.level;
        if(d.level==9)landmark_={"急潮",{}}; // bounded local test record
        if(d.level!=9||!read(trustedTotal>0)||
           (result(screen_)!=Result::NeedsConfirm&&result(screen_)!=Result::Settled&&
            !(trustedTotal>0&&recordOffer(screen_))&&!recordedDetailScore(screen_,landmark_,level_,trustedTotal)))
            return "验收未识别到已结束的第 9 层成绩界面";
        if(!finish(d,trustedTotal))return fault_;
        if(io_.info)io_.info(title(level_)+" · 结算已确认并返回地图");
        return {};
    }
    QString returnExisting(const SettledFloor &expected){
        level_=expected.level;
        if(!s_.selected(level_)||!read())return "已有结算不属于所选海墟关卡，保留现场";
        const auto shown=settledFloor(screen_);
        if(!shown||shown->level!=expected.level||shown->total!=expected.total)
            return "已有结算关卡或分数未能复核，保留现场";
        Decision completed;completed.level=level_;
        // Already recorded by the game. Do not account for any live
        // reservations a second time or attempt to overwrite the record.
        if(!finish(completed))return fault_;
        enteredMap_=true;
        if(io_.info)io_.info(title(level_)+" · 已接回当前成绩并返回海墟，未重打");
        return {};
    }
    QString run(int retries){
        if(!s_.enabled||!s_.mask)return "未启用海墟关卡";
        auto initial=plan(s_.lineupsOnly(),dir_,cfg_,live_);
        if(!initial.error.isEmpty())return initial.error;
        for(int n:s_.selectedLevels()){
            if(live_.done(n))continue;
            level_=n;Decision d;
            if(io_.info)io_.info(title(n)+" · 核对层名、纪录、队伍及信物");
            if(!navigate())return fault_;
            if(live_.skipped.contains(n))continue;
            if(!setup(d))return fault_;
            if(io_.inspectOnly){
                if(!action(screen_,{"开启挑战","开始挑战","再次挑战"},.73,.85))return title(n)+" · 验收未确认挑战按钮";
                if(io_.info)io_.info(title(n)+" · 已验证挑战入口，未开战");
                return {};
            }
            if(!challenge(d,std::clamp(retries,0,5)))return fault_;
            if(io_.info)io_.info(title(n)+" · 结算已确认");
        }
        return {};
    }
};
} // namespace okww::runtime::raid::sea
