// Qt Core only: doesn't construct the application, open a game or send input.
#include "../host/runtime/wastes_driver.hpp"
#include "../host/runtime/wastes_recovery.hpp"
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
using namespace okww::runtime::raid;
using namespace okww::runtime::raid::sea;
namespace {
int checks=0;
#define EXPECT(...) do{++checks;if(!(__VA_ARGS__))qFatal("Wastes contract failed at line %d: %s",__LINE__,#__VA_ARGS__);}while(false)
const QStringList upper{"A","B","C"},lower{"D","E","F"};
const QJsonObject cfg{{"Upper Half Team","A,B,C"},{"Lower Half Team","D,E,F"}};
Directory characters(){
    QJsonArray rows;
    for(int i=0;i<9;++i){
        auto id=QString(QChar('A'+i));
        rows<<QJsonObject{{"name","角色"+id},{"id",id},{"role",i%3},{"element",i/3}};
    }
    return Directory(rows);
}
void policy(const Directory &dir){
    Plan original("WastesTask");original.tokens={"旧上","旧下"};original.tokenSlots={1,8};
    const auto old=original.encode();
    EXPECT(!old.contains("wastes"));
    EXPECT(Plan::read(original.mode,old).encode()==old);
    EXPECT(!Plan::read(original.mode,old).wastes);
    Stages stages;
    EXPECT(stages.selectedLevels()==QList<int>({9,10,11,12}));
    EXPECT(zone(1)==zone(6)&&zone(7)==zone(11)&&zone(6)!=zone(7));
    EXPECT(zone(12)=="无尽湍渊");
    stages.mask=4095;
    for(auto &p:stages.rows){p[0].team=upper;p[1].team=lower;}
    original.wastes=stages;
    auto saved=original.encode();
    EXPECT(saved.size()<16384);
    auto reloaded=Plan::read(original.mode,saved);
    // Current UI migrates old per-floor lineups to the two saved base lineups.
    EXPECT(reloaded.error.isEmpty()&&reloaded.wastes&&reloaded.wastes->rows[8][0].team.isEmpty());
    EXPECT(Plan::read(original.mode,reloaded.encode()).encode()==reloaded.encode());
    EXPECT(reloaded.wastes->selectedLevels().size()==12);
    EXPECT(reloaded.tokenSlots[1]==8&&reloaded.tokens[1]=="旧下");
    QJsonObject snapshot=cfg;snapshot[planKey]=saved;snapshot["Battle Start Mode"]="recognition";
    EXPECT(preflight("WastesTask",dir,snapshot).isEmpty());
    EXPECT(upgradeSnapshot("WastesTask",snapshot)==snapshot);
    EXPECT(plan(stages,dir,cfg).stages.size()==12);
    stages.rows[4][0].team={"角色D","A","C"};
    EXPECT(!plan(stages,dir,cfg).error.isEmpty());
    stages.rows[4][0].team={"A","角色A","C"};
    EXPECT(!plan(stages,dir,cfg).error.isEmpty());
    stages.rows[4][0].team={"A","B","未知"};
    EXPECT(!plan(stages,dir,cfg).error.isEmpty());
    stages.mask&=~(1<<4);EXPECT(plan(stages,dir,cfg).error.isEmpty());
    auto malformed=stages.encode();malformed["mask"]=0;EXPECT(!Stages::read(malformed));
    malformed["mask"]=4096;EXPECT(!Stages::read(malformed));
    malformed["mask"]=9.5;EXPECT(!Stages::read(malformed));
    malformed["mask"]=1;malformed["left"]=QJsonArray{0,-1,2,2,2,2,2,2};EXPECT(!Stages::read(malformed));
    stages={};stages.rows[8][0].automatic=true;stages.rows[8][1].automatic=true;
    stages.rows[8][0].configuredAxis=true;EXPECT(!Stages::read(stages.encode()));
    stages.rows[8][0].configuredAxis=false;stages.rows[8][0].resistance=0;
    auto route=plan(stages,dir,cfg);
    EXPECT(route.error.isEmpty());
    auto d=route.stages[9];EXPECT(d.teams[0]==lower&&d.teams[1]==upper);
    EXPECT(!allowAxis(axes(d),lower)&&allowAxis(axes(d),{"B","C","A"}));
    EXPECT(!allowAxis(axes(d),{"B","","A"}));
    Enemies enemies;enemies[9][0]=QSet<int>{1};
    route=plan(stages,dir,cfg,{},enemies);EXPECT(route.stages[9].teams[0]==upper);
    stages.candidates={{"G","H","I"}};enemies[9][0]->insert(0);
    EXPECT(plan(stages,dir,cfg,{},enemies).stages[9].teams[0]==stages.candidates.first());
    EXPECT(!plan(stages,dir,QJsonObject{}).error.isEmpty());
    stages={};
    for(int n:stages.selectedLevels())for(auto &h:stages.rows[n-1])h.token="auto";
    stages.inventory.golden[0]="黄金测试";stages.inventory.affinity[0]=0;
    stages.inventory.remaining[0]=1;
    route=plan(stages,dir,cfg);
    EXPECT(route.stages[11].tokens[0]=="gold1"&&route.stages[12].tokens[0]=="gold1");
    EXPECT(route.stages[9].tokens[0]!="gold1"&&route.stages[10].tokens[0]!="gold1");
    EXPECT(route.reserved["gold1"]==1);
    stages.rows[8][0].token="gold1";route=plan(stages,dir,cfg);
    EXPECT(route.stages[9].tokens[0]=="gold1"&&route.stages[11].tokens[0]!="gold1");
    stages.rows[9][1].token="gold1";EXPECT(!plan(stages,dir,cfg).error.isEmpty());
    stages.rows[9][1].token="contract";
    InventoryView live;
    EXPECT(!live.confirm(route.stages[9],false,stages.inventory)&&live.spent.isEmpty());
    EXPECT(live.confirm(route.stages[12],true,stages.inventory)&&live.spent.isEmpty());
    EXPECT(live.confirm(route.stages[9],true,stages.inventory)&&live.spent["gold1"]==1);
    EXPECT(!live.confirm(route.stages[9],true,stages.inventory)&&live.spent["gold1"]==1);
    EXPECT(!plan(stages,dir,cfg,live).stages.contains(9));
    stages.inventory.remaining.fill(0);stages.rows[8][0].token="auto";
    EXPECT(plan(stages,dir,cfg).stages[9].tokens[0]=="coin0");
    EXPECT(!count("8")&&count("∞")==-1&&count("2/2")==2&&!count("12"));
    EXPECT(elementOf("虚湮效应")==5&&elementOf("光噪 / 导电")==-1);
    EXPECT(normalized("精铸—信物")==normalized("精铸-信物"));
    const Screen coins{{"信物一览",{.08,.06}},{"冷凝-锈蚀.",{.085,.837}},
        {"衍射-锈蚀",{.177,.836}},{"气动-锈蚀。",{.462,.837}},{"∞",{.487,.802}}};
    const auto bank=readBank(coins);
    const auto coin=cellFor(Token{"coin4","气动-锈蚀古币",3},bank);
    EXPECT(bank.size()==3&&coin&&coin->column==4&&coin->left==std::optional<int>(-1));
    EXPECT(readBank({coins[0],coins[3],coins[4]}).isEmpty());
    EXPECT(clean("挑戰 成功")=="挑战成功");
    EXPECT(!ship({{"冥歌海墟",{.1,.05}},{"再生海域",{.1,.11}},{"9",{.35,.4}}},9));
    EXPECT(result({{"挑战结束",{.5,.1}}})==Result::None);
    EXPECT(result({{"挑战失败",{.5,.1}},{"新纪录",{.2,.2}}})==Result::Failed);
}
void prioritized(const Directory &dir){
    Stages s;s.mask=1<<8;
    auto &a=s.rows[8][0],&b=s.rows[8][1];
    a.token="priority";a.priority={"pardon","seal","flag"};s.inventory.remaining[8]=1;
    auto route=plan(s,dir,cfg);EXPECT(route.error.isEmpty()&&route.stages[9].tokens[0]=="pardon");
    EXPECT(route.reserved.value("pardon")==1&&route.reserved.value("seal")==0);
    const auto snapshot=s.encode();auto reloaded=Stages::read(snapshot);
    EXPECT(reloaded&&reloaded->encode()==snapshot&&reloaded->inventory.remaining[8]==1);
    EXPECT(reloaded->inventory.tokens().size()==21);
    b.token="priority";b.priority={"pardon"};
    route=plan(s,dir,cfg);
    EXPECT(route.error.isEmpty()&&route.stages[9].tokens[0]=="seal"&&route.stages[9].tokens[1]=="pardon");
    b.priority={"pardon","pilgrim"};route=plan(s,dir,cfg);
    EXPECT(route.error.isEmpty()&&route.stages[9].tokens[0]=="pardon"&&route.stages[9].tokens[1]=="pilgrim");
    InventoryView live;live.unavailable<<"pardon";live.confirmed["seal"]=0;
    route=plan(s,dir,cfg,live);
    EXPECT(route.error.isEmpty()&&route.stages[9].tokens[0]=="flag"&&route.stages[9].tokens[1]=="pilgrim");
    live.priorityVisible[18]={"seal"};EXPECT(!plan(s,dir,cfg,live).error.isEmpty());
    live.priorityVisible[18]={"flag"};EXPECT(plan(s,dir,cfg,live).error.isEmpty());
    s.mask=1<<11;s.rows[11][0]=a;s.rows[11][1]=b;s.inventory.remaining.fill(0);
    route=plan(s,dir,cfg);EXPECT(route.error.isEmpty()&&route.reserved.isEmpty());
    EXPECT(route.stages[12].tokens[0]=="pardon"&&route.stages[12].tokens[1]=="pardon");
    a.priority={"seal","seal"};EXPECT(!Stages::read(s.encode()));
    a.priority={"bad"};EXPECT(!Stages::read(s.encode()));
    a.priority.clear();EXPECT(!Stages::read(s.encode()));
    Stages old;old.inventory.remaining[2]=1;const auto legacy=old.encode();
    EXPECT(legacy["left"].toArray().size()==8&&Stages::read(legacy)->encode()==legacy);
    Stages full;full.mask=4095;
    for(auto &p:full.rows)for(auto &h:p){
        h.token="priority";for(const auto &t:full.inventory.tokens())h.priority<<t.key;
    }
    Plan packed("WastesTask");packed.wastes=full;
    const auto migrated=Plan::read("WastesTask",packed.encode());
    EXPECT(packed.encode().size()<16384&&migrated.wastes&&migrated.wastes->sharing&&
           Plan::read("WastesTask",migrated.encode()).encode()==migrated.encode());
}
struct Replay {
    int level=9,taps=0,battles=0,carries=0;
    bool firstFails=false,wrongLevel=false,modal=false,missingCount=false,badName=false,unconfirmed=false;
    int recaps=0,unlocks=0,fadeReads=0; mutable int remainingFade=0;
    int loadReads=0; mutable int loading=0;
    bool withUnlock=false,wrongUnlock=false,unlockPersists=false;
    bool recapWrongButton=false,recapPersists=false;
    int pickerSide=0;
    std::array<bool,2> equipped{true,true};
    bool coinFixture=false,bounceCarry=false,noSlotEvidence=false,abbreviated=false;
    enum {Recap,Unlock,Map,DetailScreen,Picker,Battle,Success,Fail} page=Map;
    Screen frame()const{
        if(page==Recap)return {{"上期回顾",{.50,.21}},{"上期奖励进度8/8",{.50,.265}},
            {"本期挑战记录复写",{.65,.37}},{recapWrongButton?"取消":"确定",{.50,.881}}};
        if(page==Unlock)return {{"解锁信物",{.50,.365}},{wrongUnlock?"确定":"点击空白处关闭",{.5,.838}}};
        if(page==Map)return {{"冥歌海墟",{.1,.05}},{"再生海域",{.1,.10}},
                            {QString::number(level),{.35,.4}},{"急潮",{.36,.46}}};
        if(page==DetailScreen){
            Screen s={{"海域详情",{.1,.05}},{wrongLevel?"慢潮-上半":"急潮-上半",{.44,.188}},{"急潮-下半",{.44,.508}},
                {"导电抗性",{.52,.23}},{"队伍一",{.45,.37}},{"队伍二",{.45,.69}},
                {"重置",{.66,.91}},{"开启挑战",{.82,.91}}};
            if(modal)s<<Word{"取消",{.34,.63}};
            for(int i=0;i<3;++i){
                s<<Word{upper[i],{.59+.057*i,.389}};
                if(remainingFade<=0)s<<Word{lower[i],{.59+.057*i,.708}};
            }
            if(remainingFade>0)--remainingFade;
            return s;
        }
        if(page==Picker){
            if(coinFixture)return {{"信物一览",{.10,.05}},{"斑驳信物",{.12,.30}},
                {"衍射-锈蚀古币",{.091,.465}},{"∞",{.115,.431}},{"衍射-锈蚀古币",{.79,.15}},{"携带",{.82,.91}}};
            Screen s={{"信物一览",{.1,.05}},{"精铸信物",{.12,.3}},
                {abbreviated?"狂欢者—...":"狂欢者—船长印章",{.184,.465}},{badName?"其他":"狂欢者—船长印章",{.82,.15}},{"携带",{.82,.91}}};
            if(!missingCount)s<<Word{"2",{.208,.431}};
            return s;
        }
        if(page==Battle&&loading>0){--loading;return {{"冥歌海墟",{.05,.81}},{"这里的海域",{.2,.87}},{"10%",{.95,.95}}};}
        if(page==Fail)return {{"挑战失败",{.52,.2}},{"再次挑战",{.64,.88}}};
        if(page==Success&&!unconfirmed)return {{"挑战成功",{.52,.2}},{"返回海墟",{.35,.88}}};
        return {};
    }
    Transport transport(){
        Transport callbacks;
        callbacks.read=[this]{return frame();};callbacks.wait=[]{};callbacks.scroll=[](QPointF,int){};
        callbacks.closePicker=[this]{EXPECT(page==Picker);page=DetailScreen;};
        callbacks.select=[this](QPointF p,double){
            ++taps;EXPECT(!(page==DetailScreen&&p.y()>.85&&std::abs(p.x()-.66)<.03));
            if(page==Recap){EXPECT(std::abs(p.x()-.5)<.01&&std::abs(p.y()-.881)<.01);++recaps;if(!recapPersists)page=withUnlock?Unlock:Map;return;}
            if(page==Unlock){EXPECT(std::abs(p.x()-.5)<.01&&std::abs(p.y()-.838)<.01);++unlocks;if(!unlockPersists)page=Map;return;}
            if(page==Map){page=DetailScreen;return;}
            if(page==DetailScreen){
                if(p.y()<.8){pickerSide=p.y()>.55?1:0;page=Picker;}
                else{EXPECT(equipped[0]&&equipped[1]);page=Battle;loading=loadReads;}
                return;
            }
            if(page==Picker){if(p.y()>.8){page=DetailScreen;++carries;remainingFade=fadeReads;if(!bounceCarry)equipped[pickerSide]=true;}return;}
            if(page==Fail){page=Battle;return;}
            if(page==Success){page=Map;++level;return;}
            EXPECT(false);
        };
        callbacks.tokenSlot=[this](int side,double){
            return noSlotEvidence?TokenSlot::Unknown:equipped.at(side)?TokenSlot::Equipped:TokenSlot::Empty;
        };
        callbacks.enteredArena=[this]{return page==Battle&&loading==0;};
        callbacks.battle=[this](const Decision &d){
            EXPECT(d.level==level&&d.teams[0]==upper&&d.teams[1]==lower);
            EXPECT(page==Battle);++battles;page=firstFails&&battles==1?Fail:Success;
        };
        return callbacks;
    }
};
const Screen scoredCards{{"冥歌海墟",{.08,.06}},{"禁忌海域",{.08,.13}},
    {"险滩",{.602,.547}},{"积分:3588",{.813,.55}},{"8",{.247,.694}},{"涡流",{.247,.754}},
    {"积分:3500",{.458,.754}}};
void skipsExisting(const Directory &dir){
    const auto seven=mapRecord(scoredCards,7),eight=mapRecord(scoredCards,8);
    EXPECT(seven&&seven->score==3588&&eight&&eight->score==3500);
    EXPECT(!reachesS(6,1599)&&reachesS(6,1600)&&!reachesS(7,2499)&&reachesS(8,2500));
    EXPECT(!reachesS(9,3499)&&reachesS(10,3500)&&reachesS(11,3588));
    EXPECT(!reachesS(endless,4499)&&reachesS(endless,4500)&&!reachesS(99,9999));
    EXPECT(!reachesS(10,3588,false)&&reachesS(7,2500,true));
    EXPECT(!mapRecord(scoredCards,9));
    EXPECT(!mapRecord(scoredCards+Screen{{"6",{.602,.49}}},7));
    EXPECT(!mapRecord(scoredCards+Screen{{"积分:2500",{.81,.54}}},7));
    auto removed=scoredCards;
    removed.removeAt(3);
    EXPECT(!mapRecord(removed,7)&&mapRecord(removed,8));
    Stages all;all.mask=(1<<6)|(1<<7);
    Transport io;
    io.read=[] {return scoredCards;};io.wait=[]{};
    io.recordBadge=[](QPointF){return true;};
    io.select=[](QPointF,double){EXPECT(false);};
    io.battle=[](const Decision&){EXPECT(false);};
    io.scroll=[](QPointF,int){EXPECT(false);};
    Driver noInput(all,dir,cfg,io);
    EXPECT(noInput.run(0).isEmpty()&&noInput.ledger().settled.isEmpty()&&noInput.ledger().spent.isEmpty());
    EXPECT(noInput.ledger().skipped==QSet<int>({7,8}));
    // A nearby score without the clear badge still uses the ordinary entry path.
    Replay fresh;
    auto mixed=fresh.transport();
    mixed.read=[&]{return fresh.page==Replay::Map?fresh.frame()+Screen{
        {"8",{.247,.694}},{"涡流",{.247,.754}},{"积分:3500",{.458,.754}}}:fresh.frame();};
    mixed.recordBadge=[](QPointF pt){return pt.y()>.7;};
    Stages partial;partial.mask=(1<<7)|(1<<8);
    Driver next(partial,dir,cfg,mixed);
    EXPECT(next.run(0).isEmpty()&&fresh.battles==1&&next.ledger().skipped.contains(8)&&next.ledger().settled.contains(9));
    Replay stable;
    auto flicker=stable.transport();
    int badges=0;
    flicker.read=[&]{return stable.page==Replay::Map?stable.frame()+Screen{{"积分:3501",{.56,.46}}}:stable.frame();};
    flicker.recordBadge=[&](QPointF){return ++badges==1;};
    Stages stage;stage.mask=1<<8;
    Driver notSkipped(stage,dir,cfg,flicker);
    EXPECT(notSkipped.run(0).isEmpty()&&stable.battles==1&&notSkipped.ledger().skipped.isEmpty());
    Replay detailOnly;
    auto fallback=detailOnly.transport();int closed=0;
    fallback.read=[&]{return detailOnly.page==Replay::DetailScreen?
        detailOnly.frame()+Screen{{"积分:3588",{.17,.243}}}:detailOnly.frame();};
    const auto prevSelect=fallback.select;
    fallback.select=[&](QPointF pt,double delay){
        if(detailOnly.page==Replay::DetailScreen&&std::abs(pt.x()-.941)<.01&&std::abs(pt.y()-.059)<.01){
            ++closed;detailOnly.page=Replay::Map;return;
        }
        prevSelect(pt,delay);
    };
    Driver verifiedFromDetail(stage,dir,cfg,fallback);
    EXPECT(verifiedFromDetail.run(0).isEmpty()&&closed==1&&detailOnly.battles==0);
    EXPECT(verifiedFromDetail.ledger().skipped.contains(9)&&verifiedFromDetail.ledger().spent.isEmpty());
    Replay underS;
    auto stillRun=underS.transport();
    stillRun.read=[&]{
        if(underS.page==Replay::Map)return underS.frame()+Screen{{"积分:3499",{.56,.46}}};
        if(underS.page==Replay::DetailScreen)return underS.frame()+Screen{{"积分:3499",{.17,.243}}};
        return underS.frame();
    };
    stillRun.recordBadge=[](QPointF){return true;};
    Driver underThreshold(stage,dir,cfg,stillRun);
    EXPECT(underThreshold.run(0).isEmpty()&&underS.battles==1&&underThreshold.ledger().skipped.isEmpty());
}
void customMapRoutes(const Directory &dir){
    const Screen map{{"冥歌海墟",{.08,.06}},{"信物一览",{.13,.64}}};
    const Word titleWord{"原野",{.40,.47}};
    const auto expanded=enrichMapDigits(map+Screen{titleWord},1920,1080,
        [&](const QRect &area)->Screen{
            EXPECT(area.contains(QPoint(768,443)));
            return {{"4",{.40,.41}}};
        });
    const auto card=ship(expanded,4);
    EXPECT(card&&card->name=="原野"&&card->scoped);
    EXPECT(!ship(enrichMapDigits(map+Screen{titleWord},1920,1080,
        [](const QRect &)->Screen{return {{"4",{.15,.41}}};}),4));
    EXPECT(!ship(enrichMapDigits(map+Screen{{"险滩",{.40,.47}}},1920,1080,
        [](const QRect &)->Screen{return {{"4",{.40,.41}}};}),4));
    MapSearch bounded;
    for(int i=0;i<6;++i)EXPECT(bounded.next(1)==11);
    for(int i=0;i<12;++i)EXPECT(bounded.next(1)==8);
    for(int i=0;i<24;++i)EXPECT(bounded.next(1)==-8);
    EXPECT(!bounded.next(1));
    auto verified=[&](QList<int> choices,int initial,bool onlyInspect){
        int viewport=initial,requested=0,taps=0,scrolls=0;
        bool detailPage=false,inArena=false,done=false;
        QList<int> ran;
        Stages plan;plan.mask=0;
        for(const int level:choices)plan.mask|=1<<(level-1);
        Transport io;
        io.wait=[]{};
        io.inspectOnly=onlyInspect;
        io.read=[&]()->Screen{
            const auto level=choices[requested];const QString name=level==endless?"无尽湍渊":"原野";
            if(done)return {{"挑战成功",{.52,.2}},{"返回海墟",{.35,.88}}};
            if(inArena)return {};
            if(detailPage){
                Screen result{{"海域详情",{.10,.05}},{"第"+QString::number(level)+"层",{.10,.21}},
                    {name+"-上半",{.44,.188}},{name+"-下半",{.44,.508}},
                    {"队伍一",{.45,.37}},{"队伍二",{.45,.69}},{"开启挑战",{.82,.91}}};
                for(int i=0;i<3;++i){
                    result<<Word{upper[i],{.59+.057*i,.389}};
                    result<<Word{lower[i],{.59+.057*i,.708}};
                }
                return result;
            }
            if(viewport!=level)return map;
            if(level==endless)return map+Screen{{"无尽湍渊",{.40,.42}}};
            return map+Screen{{QString::number(level),{.40,.41},true},titleWord};
        };
        io.scroll=[&](QPointF,int amount){
            EXPECT(!detailPage&&!inArena&&amount!=0);
            viewport=std::clamp(viewport+(amount<0?1:-1),1,endless);
            ++scrolls;
        };
        io.select=[&](QPointF pt,double){
            if(done){++requested;inArena=false;detailPage=false;done=false;return;}
            if(detailPage){EXPECT(!onlyInspect&&pt.y()>.88);inArena=true;return;}
            EXPECT(viewport==choices[requested]&&!inArena&&pt.x()>.45&&pt.x()<.56);
            ++taps;detailPage=true;
        };
        io.enteredArena=[&]{return inArena;};
        io.tokenSlot=[](int,double){return TokenSlot::Equipped;};
        io.battle=[&](const Decision &d){EXPECT(!onlyInspect&&d.level==choices[requested]);ran<<d.level;done=true;};
        // After clicking Return, the driver rereads the verified map before
        // advancing the loop. Hold the final card for that harmless read.
        auto read=io.read;
        io.read=[&]()->Screen{return requested==choices.size()?map:read();};
        Driver driver(plan,dir,cfg,io);
        const auto err=driver.run(0);
        if(!err.isEmpty())qWarning()<<err<<choices<<initial;
        EXPECT(err.isEmpty()&&taps==choices.size());
        if(onlyInspect)EXPECT(ran.isEmpty());else EXPECT(ran==choices);
        if(initial!=choices.front())EXPECT(scrolls>0);
    };
    for(int first=1;first<=endless;++first)for(int level=1;level<=endless;++level)
        verified({level},first,true);
    verified({1,4,7,12},10,false);
    verified({2,5,11},12,false);
    verified({3,8,10},1,false);
    for(int mask=1;mask<(1<<endless);++mask){
        Stages profile;profile.mask=mask;
        const auto chosen=profile.selectedLevels();
        int observed=0,lastFloor=0;
        for(int level:chosen){EXPECT(level>lastFloor&&level<=endless);observed|=1<<(level-1);lastFloor=level;}
        EXPECT(observed==mask);
    }
}
void sharedPriorityRules(const Directory &dir){
    Stages legacy;legacy.mask=(1<<6)|(1<<8)|(1<<9)|(1<<10)|(1<<11);
    legacy.rows[8][0].token="priority";legacy.rows[8][0].priority={"seal","coin4"};
    legacy.rows[8][1].token="priority";legacy.rows[8][1].priority={"echo","coin2"};
    legacy.rows[10][0].token="priority";legacy.rows[10][0].priority={"flag","coin1"};
    auto parsed=Stages::read(legacy.encode());EXPECT(parsed&&!parsed->sharing);
    parsed->useBaseLineupsAndPriority();
    EXPECT(parsed->sharing&&!parsed->floorPriority(7)&&!parsed->floorPriority(9)&&!parsed->floorPriority(10));
    EXPECT(parsed->floorPriority(11)&&parsed->effective(11)[0].priority==QStringList({"flag","coin1"}));
    for(int f:{1,7,9,10,12}){
        EXPECT(parsed->effective(f)[0].priority==QStringList({"seal","coin4"}));
        EXPECT(parsed->effective(f)[1].priority==QStringList({"echo","coin2"}));
    }
    parsed->editPriority(7,0).priority={"coin4"};
    EXPECT(parsed->effective(10)[0].priority==QStringList({"coin4"}));
    parsed->setFloorPriority(9,true);
    EXPECT(parsed->effective(9)[0].priority==QStringList({"seal","coin4"})); // original saved draft
    parsed->setFloorPriority(10,true);
    EXPECT(parsed->effective(10)[0].priority==QStringList({"coin4"})); // first override seeded
    parsed->editPriority(10,0).priority={"coin5"};
    parsed->setFloorPriority(10,false);
    EXPECT(parsed->effective(10)[0].priority==QStringList({"coin4"}));
    auto restored=Stages::read(parsed->encode());
    EXPECT(restored&&restored->encode()==parsed->encode());
    restored->setFloorPriority(10,true);
    EXPECT(restored->effective(10)[0].priority==QStringList({"coin5"}));
    const auto route=plan(*restored,dir,cfg);
    EXPECT(route.error.isEmpty()&&route.stages[7].tokens[0]=="coin4"&&route.stages[10].tokens[0]=="coin5"&&route.stages[11].tokens[0]=="flag");
    auto raw=restored->encode();raw["priorityOverrides"]=4096;EXPECT(!Stages::read(raw));
    raw=restored->encode();raw["sharedPriority"]=QJsonArray{QJsonArray{"fake-card"},QJsonArray{}};EXPECT(!Stages::read(raw));
}
void allPickerTiers(const Directory &dir){
    const QStringList keys{"gold1","seal","flag","coin4"};
    const QStringList names{"那倒映彼方的明镜","狂欢者—船长印章","审判-遗落令旗","气动-锈蚀古币"};
    const QStringList tierName{"黄金信物","精铸信物","漂流信物","斑驳信物"};
    for(int tier=0;tier<4;++tier){
        Stages s;s.mask=1<<8;s.inventory.golden[0]=names[0];
        s.rows[8][0].token=keys[tier];
        for(bool assign:{false,true}){
            Replay stage;
            int selected=-1,cardsOpened=0,exactCarry=0,counts=0,top=0;
            auto io=stage.transport();const auto baseSelect=io.select;
            io.read=[&]()->Screen{
                if(stage.page!=Replay::Picker)return stage.frame();
                // First viewport clips the tier header. After scrolling, two
                // cards have verified chrome but neither full title is OCR'd.
                if(!top)return {{"信物一览",{.10,.05}},{"截断片段",{.184,.145}},
                              {"其他信物",{.78,.15}},{"携带",{.82,.91}}};
                const QString label=selected==1&&assign?names[tier]:QString("其他信物");
                return {{"信物一览",{.10,.05}},{tierName[tier],{.12,.30}},
                        {label,{.78,.15}},{"携带",{.82,.91}},
                        {tier==3&&selected==1?"不限制使用次数":"卡片效果",{.78,.55}}};
            };
            io.pickerCardVisible=[&](int t,QPointF pt){
                return top>0&&t==tier&&(std::abs(pt.x()-.091)<.005||std::abs(pt.x()-.184)<.005);
            };
            io.selectorCount=[&](QPointF pt)->std::optional<int>{
                EXPECT(selected==1&&assign&&std::abs(pt.x()-.184)<.005);++counts;return 2;
            };
            io.select=[&](QPointF point,double wait){
                if(stage.page==Replay::Picker){
                    if(point.y()<.80){EXPECT(top>0);selected=point.x()>.14?1:0;++cardsOpened;return;}
                    EXPECT(assign&&selected==1);++exactCarry;
                }
                baseSelect(point,wait);
                if(stage.page==Replay::Picker){selected=-1;top=0;}
            };
            io.scroll=[&](QPointF,int delta){EXPECT(stage.page==Replay::Picker&&delta);++top;};
            Driver run(s,dir,cfg,io);
            const auto err=run.run(0);
            if(assign){
                if(!err.isEmpty())qWarning()<<err<<tier;
                EXPECT(err.isEmpty()&&stage.battles==1&&exactCarry==1&&cardsOpened>=2);
                EXPECT(counts==(tier<=1?1:0));
            }else EXPECT(!err.isEmpty()&&stage.battles==0&&exactCarry==0&&counts==0);
        }
    }
    const Screen clipped{{"信物一览",{.10,.05}},{"那倒映彼...",{.091,.153}}};
    Token gold{"gold1",names[0],0,0,2,110};
    EXPECT(previewCells(gold,readBank(clipped,[](int,QPointF){return true;})).isEmpty());
    const Screen full{{"信物一览",{.10,.05}},{"黄金信物",{.10,.156}}};
    auto cells=previewCells(gold,readBank(full,[](int tier,QPointF){return tier==0;}));
    EXPECT(cells.size()==3&&cells.front().name.isEmpty()&&cells.front().visual);
}
void rosterBeforePicker(const Directory &dir){
    for(bool firstAvailable:{true,false}){
        Stages plan;plan.mask=1<<8;
        plan.rows[8][0].token="priority";
        plan.rows[8][0].priority=firstAvailable?QStringList{"seal","echo"}:QStringList{"pardon","seal","echo"};
        Replay stage;
        QStringList actual{"G","B","C"};
        bool editing=false,locks=false;
        int identityClicks=0,pickerOpens=0,cardVisits=0;
        auto io=stage.transport();
        const auto select=io.select;
        const auto read=io.read;
        const auto battle=io.battle;
        io.read=[&]{
            auto s=read();
            if(stage.page!=Replay::DetailScreen)return s;
            s.erase(std::remove_if(s.begin(),s.end(),[](const Word &word){
                return word.x()>.53&&word.x()<.78&&std::abs(word.y()-.389)<.035;
            }),s.end());
            for(int i=0;i<actual.size();++i)s<<Word{actual[i],{.59+.057*i,.389}};
            if(editing){
                s<<Word{"角色列表",{.13,.14}};
                const auto names=QStringList{"A","B","C","G"};
                for(int i=0;i<names.size();++i)s<<Word{names[i],{.15,.31+.11*i}};
            }
            return s;
        };
        io.select=[&](QPointF position,double wait){
            if(stage.page==Replay::DetailScreen&&position.y()<.8){
                if(position.x()>.4&&position.x()<.55){EXPECT(!locks);editing=true;return;}
                if(position.x()<.28){
                    EXPECT(editing&&!locks);
                    const auto names=QStringList{"A","B","C","G"};
                    const int i=qRound((position.y()-.31)/.11);
                    EXPECT(i>=0&&i<names.size());
                    if(actual.contains(names[i]))actual.removeAll(names[i]);else actual<<names[i];
                    ++identityClicks;return;
                }
                EXPECT(locks&&actual==upper);
                ++pickerOpens;
            }
            if(stage.page==Replay::Picker&&position.y()<.8)++cardVisits;
            select(position,wait);
        };
        io.info=[&](const QString &s){if(s.contains("两队")&&s.contains("开始选信物")){EXPECT(actual==upper);locks=true;}};
        io.battle=[&](const Decision &d){EXPECT(locks&&actual==upper&&pickerOpens==1);battle(d);};
        Driver driver(plan,dir,cfg,io);
        const auto error=driver.run(0);
        if(!error.isEmpty())qWarning()<<error;
        EXPECT(error.isEmpty()&&locks&&identityClicks>0&&pickerOpens==1&&cardVisits==1&&stage.carries==1&&stage.battles==1);
    }
}
void boundedPicker(const Directory &dir){
    Stages levels;levels.mask=1<<8;
    levels.rows[8][0].token="priority";
    levels.rows[8][0].priority={"seal","echo"};
    Replay stage;
    int chosen=-1,previews=0,confirmed=0;
    auto io=stage.transport();
    const auto read=io.read;
    const auto click=io.select;
    io.read=[&]{
        if(stage.page!=Replay::Picker)return read();
        Screen s{{"信物一览",{.10,.05}},{"精铸信物",{.12,.30}},
            {"狂欢者…",{.091,.465}},{"编造者…",{.184,.465}},
            {"2",{.115,.431}},{"2",{.208,.431}}};
        if(chosen==0)s<<Word{"狂欢者—船长印章",{.79,.15}};
        else s<<Word{"编造者一长夜孤灯",{.79,.15}};
        if(chosen==1)s<<Word{"携带",{.82,.91}};
        return s;
    };
    io.select=[&](QPointF point,double delay){
        if(stage.page==Replay::Picker){
            if(point.y()<.8){chosen=point.x()<.14?0:1;++previews;return;}
            EXPECT(chosen==1);++confirmed;
        }
        click(point,delay);
    };
    Driver result(levels,dir,cfg,io);
    const auto error=result.run(0);
    if(!error.isEmpty())qWarning()<<error;
    EXPECT(error.isEmpty()&&previews==2&&confirmed==1&&stage.battles==1);

    Stages shared;shared.mask=(1<<8)|(1<<9);shared.sharing=true;
    shared.sharedTokens[0].token="priority";
    shared.sharedTokens[0].priority={"seal","echo","coin4"};
    shared.inventory.remaining[3]=1; // old planning favors the later level
    const auto previous=plan(shared,dir,cfg);
    EXPECT(previous.error.isEmpty()&&previous.stages.value(9).tokens[0]!="seal");
    Replay first;
    auto onlyHere=first.transport();
    onlyHere.inspectOnly=true;
    const auto readOne=onlyHere.read;
    onlyHere.read=[&]{
        auto screen=readOne();
        if(first.page==Replay::Picker)for(auto &w:screen)if(w.text=="2")w.text="1";
        return screen;
    };
    Driver strict(shared,dir,cfg,onlyHere);
    const auto resultFirst=strict.run(0);
    if(!resultFirst.isEmpty())qWarning()<<resultFirst;
    EXPECT(resultFirst.isEmpty()&&first.carries==1&&first.battles==0);
}
void simulation(const Directory &dir){
    Stages s;s.mask=1<<8;s.rows[8][0].token="seal";
    Replay recap;recap.page=Replay::Recap;recap.withUnlock=true;
    Driver resumed(s,dir,cfg,recap.transport());EXPECT(resumed.run(0).isEmpty());
    EXPECT(recap.recaps==1&&recap.unlocks==1&&recap.battles==1&&resumed.ledger().settled.contains(9));
    Replay skip;skip.page=Replay::Unlock;
    Driver afterRecap(s,dir,cfg,skip.transport());EXPECT(afterRecap.run(0).isEmpty()&&skip.unlocks==1);
    Replay wrong;wrong.page=Replay::Unlock;wrong.wrongUnlock=true;
    Driver noBlank(s,dir,cfg,wrong.transport());EXPECT(noBlank.run(0).contains("未核实关闭位置")&&wrong.taps==0);
    Replay frozen;frozen.page=Replay::Unlock;frozen.unlockPersists=true;
    Driver closeOnce(s,dir,cfg,frozen.transport());EXPECT(closeOnce.run(0).contains("未确认本期海墟地图")&&frozen.taps==1);
    Replay probe;
    auto dry=probe.transport();dry.inspectOnly=true;
    Driver inspect(s,dir,cfg,dry);EXPECT(inspect.run(0).isEmpty()&&probe.battles==0&&inspect.ledger().settled.isEmpty());
    Replay wrongRecap;wrongRecap.page=Replay::Recap;wrongRecap.recapWrongButton=true;
    Driver noClick(s,dir,cfg,wrongRecap.transport());EXPECT(noClick.run(0).contains("确定按钮未核实"));
    EXPECT(wrongRecap.taps==0&&wrongRecap.battles==0);
    Replay stuck;stuck.page=Replay::Recap;stuck.recapPersists=true;
    Driver noRepeat(s,dir,cfg,stuck.transport());EXPECT(noRepeat.run(0).contains("未返回本期海墟地图"));
    EXPECT(stuck.taps==1&&stuck.battles==0);
    EXPECT(!recapConfirm({{"确定",{.5,.88}},{"上期回顾",{.5,.21}}}));
    EXPECT(!recapConfirm({{"确定",{.75,.88}},{"上期回顾",{.5,.21}},{"上期奖励进度",{.5,.265}}}));
    // Translucent season recap over the map must not be misread as an interactive map.
    EXPECT(!isMap({{"冥歌海墟",{.1,.05}},{"再生海域",{.1,.10}},{"上期回顾",{.50,.21}},{"上期奖励进度5/8",{.50,.263}},{"确定",{.50,.881}}}));
    // Delayed season recap popping up after initial map load & first scroll (real rollover race).
    {
        Replay delayed;
        delayed.page=Replay::Map;
        bool scrolledOnce=false,triggeredRecap=false,triggeredUnlock=false;
        auto io=delayed.transport();
        io.read=[&]{
            if(delayed.page==Replay::Map&&!scrolledOnce){
                // First map read shows a different floor so navigate() scrolls once.
                return Screen{{"冥歌海墟",{.1,.05}},{"再生海域",{.1,.10}},{"10",{.35,.4}},{"狂澜",{.36,.46}}};
            }
            return delayed.frame();
        };
        io.scroll=[&](QPointF,int){
            scrolledOnce=true;
            if(!triggeredRecap){
                triggeredRecap=true;
                delayed.page=Replay::Recap;
            }
        };
        auto origSelect=io.select;
        io.select=[&](QPointF p,double d){
            if(delayed.page==Replay::Map&&triggeredRecap&&!triggeredUnlock){
                // Simulate delayed token-unlock overlay intercepting the first card tap.
                triggeredUnlock=true;
                delayed.page=Replay::Unlock;
                return;
            }
            origSelect(p,d);
        };
        Driver recovers(s,dir,cfg,io);
        EXPECT(recovers.run(0).isEmpty());
        EXPECT(delayed.recaps==1&&delayed.unlocks==1&&delayed.battles==1&&recovers.ledger().settled.contains(9));
    }
    // Truly leaving the map (non-rollover screen) still fails immediately.
    {
        Replay leftMap;
        leftMap.page=Replay::Map;
        bool scrolled=false;
        auto io=leftMap.transport();
        io.read=[&]{
            if(!scrolled)return Screen{{"冥歌海墟",{.1,.05}},{"再生海域",{.1,.10}},{"10",{.35,.4}},{"狂澜",{.36,.46}}};
            return Screen{{"大世界界面",{.5,.5}}};
        };
        io.scroll=[&](QPointF,int){scrolled=true;};
        Driver fails(s,dir,cfg,io);
        EXPECT(fails.run(0).contains("离开海墟地图")&&leftMap.battles==0);
    }
    Stages timed=s;timed.rows[8][1].team=lower;
    Replay fading;fading.fadeReads=3;
    Driver avoidsFade(timed,dir,cfg,fading.transport());
    EXPECT(avoidsFade.run(0).isEmpty()&&fading.carries==1&&fading.battles==1);
    Replay permanent;permanent.fadeReads=20;
    Driver noGuess(timed,dir,cfg,permanent.transport());
    EXPECT(noGuess.run(0).contains("开战前 · 下半队伍未核实")&&permanent.carries==1&&permanent.battles==0);
    const Screen objective{{"与回音之钥交互开启挑战",{.085,.29}}};
    const auto arena=objective+Screen{{"开启挑战",{.72,.515}}};
    EXPECT(rayKeyObjective(objective)&&!rayKeyPrompt(objective)&&rayKeyPrompt(arena));
    EXPECT(!rayKeyPrompt(arena+Screen{{"退出确认",{.30,.33}}}));
    EXPECT(!rayKeyPrompt({{"与回音之钥交互开启挑战",{.7,.34}},{"开启挑战",{.72,.515}}}));
    const Screen portal{{"前往下半海域",{.08,.27}},{"上半得分:2220",{.08,.305}},{"8米",{.481,.345}}};
    EXPECT(lowerPortalGoal(portal)&&lowerPortalMeter(portal)&&lowerPortalMeter(portal)->text=="8米");
    EXPECT(!lowerPortalGoal({{"前往下半海域",{.72,.5}},{"上半得分:2220",{.08,.305}}}));
    EXPECT(!lowerPortalMeter(portal+Screen{{"12米",{.57,.4}}}));
    EXPECT(lowerArenaReady(objective+Screen{{"急潮-下半",{.065,.265}}}));
    EXPECT(!lowerArenaReady(objective+Screen{{"急潮-上半",{.065,.265}}}));
    const Screen unsettled{{"挑战结束",{.50,.309}},{"上半场",{.32,.39}},{"2220",{.65,.39}},
        {"下半场",{.32,.55}},{"1352",{.65,.55}},{"3572",{.50,.796}},{"确认成绩",{.50,.872}}};
    EXPECT(result(unsettled)==Result::NeedsConfirm);
    auto noisy=unsettled+Screen{{"2086",{.44,.82}}};
    EXPECT(settlementConfirmedTotal(noisy)==3572);
    const Screen noMapName{{"海域详情",{.15,.07}},{"第11层",{.18,.19}},
        {"海魇-上半",{.38,.17}},{"队伍一",{.414,.343}},
        {"海魇-下半",{.39,.487}},{"队伍二",{.414,.672}}};
    auto bound=detail(noMapName,Landmark{},11);
    EXPECT(bound&&bound->confirmedName=="海魇");
    auto wrongHalf=noMapName;wrongHalf[4].text="狂澜-下半";
    EXPECT(!detail(wrongHalf,Landmark{},11)&&!detail(noMapName,Landmark{},10));
    auto wrongTotal=unsettled;wrongTotal[5].text="3571";EXPECT(result(wrongTotal)==Result::None);
    EXPECT(result(unsettled+Screen{{"退出确认",{.5,.23}}})==Result::None);
    // A first threshold unlock explicitly confirms the final score once, then returns.
    Stages scorePlan;scorePlan.mask=1<<8;
    Replay confirmedScore;confirmedScore.page=Replay::Success;
    auto staged=confirmedScore.transport();
    int presses=0;
    staged.read=[&]{return presses?confirmedScore.frame():unsettled;};
    const auto normalSelect=staged.select;
    staged.select=[&](QPointF pt,double wait){if(presses++==0){EXPECT(std::abs(pt.x()-.50)<.01&&std::abs(pt.y()-.872)<.01);return;}normalSelect(pt,wait);};
    Driver fromResult(scorePlan,dir,cfg,staged);
    Decision score;score.level=9;
    EXPECT(fromResult.finishExisting(score).isEmpty()&&presses==2&&fromResult.ledger().settled.contains(9));
    const Screen improved{{"记录覆盖",{.21,.20}},{"是否覆盖急潮的挑战记录",{.50,.26}},
        {"原纪录",{.34,.35}},{"新纪录",{.65,.35}},{"2766",{.34,.63}},{"3572",{.65,.63}},
        {"取消",{.34,.732}},{"确认",{.65,.732}}};
    EXPECT(recordImprovement(improved)&&recordImprovement(improved)->newScore==3572);
    auto floor11=improved;
    floor11[1].text="是否覆盖海魇的挑战记录";
    floor11[4].text="2832";floor11[5].text="2278";
    const auto actual11=recordOffer(floor11);
    EXPECT(actual11&&recordBelongsToRun(*actual11,11,"海魔",2278));
    EXPECT(actual11&&!recordBelongsToRun(*actual11,10,"海魔",2278));
    EXPECT(actual11&&!recordBelongsToRun(*actual11,11,"狂澜",2278));
    EXPECT(actual11&&!recordBelongsToRun(*actual11,11,"海魔",2279));
    auto boosted=floor11;boosted[5].text="3500";
    const auto higher11=recordOffer(boosted);
    EXPECT(higher11&&!recordBelongsToRun(*higher11,11,"海魔",3500));
    EXPECT(higher11&&recordBelongsToRun(*higher11,11,"海魇",3500));
    auto alternate=*actual11;
    alternate.landmark="海魔";
    EXPECT(matchingRecordOffer(*actual11,alternate,11)&&matchingRecordOffer(alternate,*actual11,11));
    EXPECT(!matchingRecordOffer(*actual11,alternate,10));
    alternate.oldScore+=1;
    EXPECT(!matchingRecordOffer(*actual11,alternate,11));
    alternate.oldScore=actual11->oldScore;
    alternate.cancel.rx()+=.03;
    EXPECT(!matchingRecordOffer(*actual11,alternate,11));
    auto higherAlternate=*higher11;
    higherAlternate.landmark="海魔";
    EXPECT(!matchingRecordOffer(*higher11,higherAlternate,11));
    auto degraded=improved;degraded[5].text="1234";EXPECT(!recordImprovement(degraded));
    EXPECT(recordOffer(degraded)&&recordOffer(degraded)->newScore==1234&&recordOffer(degraded)->cancel.x()<.43);
    auto unidentified=degraded;unidentified.removeLast();EXPECT(!recordOffer(unidentified));
    auto rankScore=degraded;rankScore[5].text="B1234";
    EXPECT(recordOffer(rankScore)&&recordOffer(rankScore)->newScore==1234);
    rankScore.append({"B1234",{.65,.635}});EXPECT(recordOffer(rankScore));
    rankScore.append({"1235",{.66,.639}});EXPECT(!recordOffer(rankScore));
    Replay changeScore;changeScore.page=Replay::Success;
    auto overlay=changeScore.transport();int changed=0;
    overlay.read=[&]{return changed?changeScore.frame():improved;};
    const auto oldSelect=overlay.select;
    overlay.select=[&](QPointF pt,double wait){if(changed++==0){EXPECT(pt.x()==.65&&pt.y()==.732);return;}oldSelect(pt,wait);};
    overlay.sameRecordRoster=[](){return false;};
    Driver changedTeam(scorePlan,dir,cfg,overlay);
    EXPECT(!changedTeam.finishExisting(score,3572).isEmpty()&&changed==0);
    // The first readable modal can appear while its portraits are still fading.
    auto fadingRoster=overlay;
    int portraitReads=0, fadeTaps=0;
    quint64 fadeFrame=0;
    fadingRoster.read=fadingRoster.readSettlement=[&]{
        ++fadeFrame;
        return fadeTaps?Screen{{"冥歌海墟",{.10,.05}},{"海域",{.10,.11}}}:improved;
    };
    fadingRoster.frameVersion=[&]{return fadeFrame;};
    fadingRoster.sameRecordRoster=[&]{
        ++portraitReads;
        return portraitReads==2||portraitReads>=4;
    };
    fadingRoster.select=[&](QPointF pt,double){
        EXPECT(++fadeTaps==1&&portraitReads==5&&pt==QPointF(.65,.732));
    };
    Driver settledRoster(scorePlan,dir,cfg,fadingRoster);
    EXPECT(settledRoster.finishExisting(score,3572).isEmpty()&&fadeTaps==1);
    // Even good portraits cannot authorize a click if the verifier receives
    // the same post-fade frame twice instead of two fresh observations.
    portraitReads=0;fadeTaps=0;fadeFrame=0;
    fadingRoster.read=fadingRoster.readSettlement=[&]{
        if(fadeFrame<2)++fadeFrame;
        return improved;
    };
    fadingRoster.sameRecordRoster=[&]{return ++portraitReads>1;};
    Driver frozenRoster(scorePlan,dir,cfg,fadingRoster);
    EXPECT(frozenRoster.finishExisting(score,3572).contains(recordReviewHold)&&fadeTaps==0&&portraitReads==2);
    overlay.sameRecordRoster=[](){return true;};
    auto stale=overlay;stale.frameVersion=[](){return quint64(1);};
    Driver staleRecord(scorePlan,dir,cfg,stale);
    EXPECT(staleRecord.finishExisting(score,3572).contains(recordReviewHold)&&changed==0);
    auto changedBetween=overlay;
    int observations=0;
    changedBetween.read=[&]{return ++observations>=2?degraded:improved;};
    Driver unstableRecord(scorePlan,dir,cfg,changedBetween);
    EXPECT(unstableRecord.finishExisting(score,3572).contains(recordReviewHold)&&changed==0);
    Driver unchangedTeam(scorePlan,dir,cfg,overlay);
    EXPECT(unchangedTeam.finishExisting(score,3572).isEmpty()&&changed==2);
    // A lower record that exposes a result button must produce one actual
    // return tap; if the game already returned to map, no tap is permitted.
    for(bool autoReturn:{false,true}){
        Replay base;base.page=Replay::Success;
        auto click=base.transport();
        int phase=0,returnTaps=0,focused=0,confirmationReads=0;
        quint64 frame=0;
        QStringList notes;
        const Screen mapFrame{{"冥歌海墟",{.10,.05}},{"海域",{.10,.11}}};
        click.read=[&]{return unsettled;};
        click.frameVersion=[&]{return frame;};
        click.readSettlement=[&]() -> Screen{
            ++focused;++frame;
            if(phase==3||autoReturn)return mapFrame;
            return {{"挑战结束",{.52,.30}},{"新纪录",{.50,.71}},{"返回海墟",{.35,.88}},
                    {"继续挑战",{.65,.88}}};
        };
        // The result total has to agree with the proposed record in both branches.
        auto valid=degraded;valid[4].text="4000";valid[5].text="3572";
        const auto prior=click.readSettlement;
        auto incomplete=valid;incomplete.removeAt(5);
        EXPECT(recordReviewVisible(incomplete)&&!recordOffer(incomplete));
        click.readSettlement=[&]{
            if(phase==1&&!autoReturn){
                ++focused;++frame;++confirmationReads;
                // The game first shows the underlying area for over a
                // second, then the record dialog animates in.
                if(confirmationReads<=6)return mapFrame;
                if(confirmationReads==7||confirmationReads==9)return incomplete;
                return valid;
            }
            return prior();
        };
        click.read=[&]{return phase>=3?mapFrame:noisy;};
        click.info=[&](const QString &line){notes<<line;};
        click.select=[&](QPointF pt,double delay){
            EXPECT(delay<.40);
            if(phase==0)EXPECT(pt==QPointF(.50,.872));
            if(phase==1)EXPECT(pt==QPointF(.34,.732));
            if(phase==2){EXPECT(pt==QPointF(.35,.88));++returnTaps;}
            ++phase;
        };
        Driver flow(scorePlan,dir,cfg,click);
        EXPECT(flow.finishExisting(score).isEmpty()&&focused>=4);
        EXPECT(phase==(autoReturn?1:3)&&returnTaps==(autoReturn?0:1));
        EXPECT(autoReturn?confirmationReads==0:confirmationReads>=10);
        EXPECT(notes.join(" ").contains(autoReturn?"游戏已直接返回":"脚本已点击返回海墟"));
    }
    // A repeated capture of the same post-click background cannot prove a return.
    Replay stalledCapture;
    auto frozenClick=stalledCapture.transport();
    int submitted=0;
    quint64 frozenFrame=6;
    frozenClick.read=[&]{return unsettled;};
    frozenClick.readSettlement=[]()->Screen{return {{"冥歌海墟",{.10,.05}},{"海域",{.10,.11}}};};
    frozenClick.select=[&](QPointF at,double){
        EXPECT(at==QPointF(.50,.872));++submitted;++frozenFrame;
    };
    frozenClick.frameVersion=[&]{return frozenFrame;};
    Driver stalledReturn(scorePlan,dir,cfg,frozenClick);
    EXPECT(stalledReturn.finishExisting(score).contains(recordReviewHold)&&submitted==1);
    EXPECT(!scoreReturn({{"返回海墟",{.35,.88}}}));
    EXPECT(!scoreReturn({{"挑战结束",{.5,.30}},{"返回海墟",{.35,.88}},{"退出确认",{.3,.3}}}));
    EXPECT(!scoreReturn({{"挑战结束",{.5,.30}},{"返回海墟",{.70,.88}}}));
    Replay recorded;recorded.page=Replay::DetailScreen;
    auto backOnly=recorded.transport();
    backOnly.read=[&]{return recorded.page==Replay::DetailScreen?recorded.frame()+Screen{{"积分:3572",{.17,.243}}}:recorded.frame();};
    backOnly.select=[&](QPointF pt,double){EXPECT(std::abs(pt.x()-.941)<.01&&std::abs(pt.y()-.059)<.01);recorded.page=Replay::Map;};
    Driver alreadySaved(scorePlan,dir,cfg,backOnly);
    EXPECT(alreadySaved.finishExisting(score,3572).isEmpty());
    Replay splash;splash.loadReads=8;
    Driver afterLoading(timed,dir,cfg,splash.transport());
    EXPECT(afterLoading.run(0).isEmpty()&&splash.battles==1);
    Replay stuckLoad;stuckLoad.loadReads=25;
    Driver waitLimit(timed,dir,cfg,stuckLoad.transport());
    EXPECT(waitLimit.run(0).contains("未确认进入挑战")&&stuckLoad.battles==0);
    Replay replay;replay.firstFails=true;
    Driver driver(s,dir,cfg,replay.transport());
    auto error=driver.run(1);if(!error.isEmpty())qWarning()<<error;
    EXPECT(error.isEmpty()&&replay.battles==2&&replay.carries==1);
    EXPECT(driver.ledger().spent.value("seal")==1&&driver.ledger().settled.size()==1);
    for(int i=0;i<5;++i){
        Replay bad;bad.wrongLevel=i==0;bad.modal=i==1;bad.missingCount=i==2;bad.badName=i==3;bad.unconfirmed=i==4;
        Driver blocked(s,dir,cfg,bad.transport());
        EXPECT(!blocked.run(1).isEmpty());EXPECT(blocked.ledger().spent.isEmpty());
        EXPECT(bad.battles==(i==4?1:0));
    }
    Stages ordered;ordered.mask=1<<8;
    auto &half=ordered.rows[8][0];half.token="priority";half.priority={"pardon","seal","echo"};
    Replay shortLabel;shortLabel.abbreviated=true;shortLabel.missingCount=true;
    auto focus=shortLabel.transport();int scopedReads=0;
    focus.selectorCount=[&](QPointF p)->std::optional<int>{
        EXPECT(shortLabel.page==Replay::Picker&&std::abs(p.x()-.184)<.005);++scopedReads;return 2;
    };
    Driver fullNameThenCount(ordered,dir,cfg,focus);
    EXPECT(fullNameThenCount.run(0).isEmpty()&&shortLabel.carries==1&&shortLabel.battles==1&&scopedReads==1);
    Replay wrongName;wrongName.abbreviated=true;wrongName.missingCount=true;wrongName.badName=true;
    auto wrongTransport=wrongName.transport();
    wrongTransport.selectorCount=[](QPointF)->std::optional<int>{EXPECT(false);return 2;};
    Driver neverGuess(ordered,dir,cfg,wrongTransport);
    EXPECT(!neverGuess.run(0).isEmpty()&&wrongName.carries==0&&wrongName.battles==0);
    Replay noCopies;noCopies.abbreviated=true;noCopies.missingCount=true;
    auto zero=noCopies.transport();zero.selectorCount=[](QPointF)->std::optional<int>{return 0;};
    Driver refusesExhausted(ordered,dir,cfg,zero);
    EXPECT(!refusesExhausted.run(0).isEmpty()&&noCopies.carries==0&&noCopies.battles==0);
    const auto crop=selectorCountCrop({.091,.257},1920,1080);
    EXPECT(crop.contains(QPoint(226,310))&&!crop.contains(QPoint(174,347)));
    EXPECT(selectorCountCrop({.92,.39},1920,1080).isEmpty());
    Replay selected;
    Driver ranked(ordered,dir,cfg,selected.transport());EXPECT(ranked.run(0).isEmpty());
    EXPECT(selected.carries==1&&ranked.ledger().spent.value("seal")==1&&ranked.ledger().spent.value("pardon")==0);
    Replay none;none.missingCount=true;
    Driver unusable(ordered,dir,cfg,none.transport());EXPECT(!unusable.run(0).isEmpty());
    EXPECT(none.battles==0&&none.carries==0&&unusable.ledger().spent.isEmpty());
    Replay multi;s.mask|=1<<9;
    Driver two(s,dir,cfg,multi.transport());EXPECT(two.run(0).isEmpty());
    EXPECT(multi.battles==2&&two.ledger().settled.size()==2&&multi.carries==1);
}
} // namespace
static void combatRecovery() {
    const QString prefix = "本轮连招中断次数达到上限，未记录为完成：";
    EXPECT(recoverableCombatBreak(prefix + "解放动画超时或战斗已经结束"));
    EXPECT(recoverableCombatBreak(prefix + "队伍界面尚未恢复，保留任务并尝试重新识别"));
    EXPECT(recoverableCombatBreak(prefix + "切换角色时队伍界面消失"));
    EXPECT(!recoverableCombatBreak(prefix + "角色切换超时"));
    EXPECT(!recoverableCombatBreak("队伍界面尚未恢复"));
    using R = CombatRead;
    const QString unexpected="unexpected controller exit";
    const QString exact="连招中断后未恢复队伍界面，未记录为完成";
    EXPECT(recoverableCombatBreak(exact));
    auto recover=[](const QString &msg,bool allow,QList<R> frames){
        return afterCombatInterruption(msg,allow,frames.size(),[&]{return frames.takeFirst();},[]{});
    };
    EXPECT(recover(unexpected,false,{R::Result})==CombatReturn::Result);
    EXPECT(recover(exact,false,{R::SameHalf,R::SameHalf,R::Unknown,R::Result})==CombatReturn::Result);
    EXPECT(recover(exact,true,{R::Unknown,R::Result})==CombatReturn::Result);
    EXPECT(recover(exact,false,{R::SameHalf,R::SameHalf,R::SameHalf})==CombatReturn::Unconfirmed);
    EXPECT(recover(exact,true,{R::Unsafe,R::Result})==CombatReturn::Unconfirmed);
    auto run = [](QList<R> steps, int &waits) {
        return observeCombatReturn(steps.size(), [&] { return steps.takeFirst(); }, [&] { ++waits; });
    };
    int waits = 0;
    EXPECT(run({R::Unknown,R::SameHalf,R::Unknown,R::SameHalf,R::SameHalf},waits) == CombatReturn::SameHalf && waits == 4);
    waits = 0;
    EXPECT(run({R::Unknown,R::Result,R::SameHalf},waits) == CombatReturn::Result && waits == 1);
    waits = 0;
    EXPECT(run({R::SameHalf,R::Unsafe,R::SameHalf},waits) == CombatReturn::Unconfirmed && waits == 1);
    waits = 0;
    EXPECT(run({R::Unknown,R::SameHalf},waits) == CombatReturn::Unconfirmed && waits == 1);
}
int main(int argc,char **argv){
    combatRecovery();
    auto dir=characters();
    if(argc!=2){policy(dir);prioritized(dir);}
    simulation(dir);
    skipsExisting(dir);
    customMapRoutes(dir);
    allPickerTiers(dir);
    sharedPriorityRules(dir);
    rosterBeforePicker(dir);
    boundedPicker(dir);
    const Screen mapBase{{"冥歌海墟",{.1,.06}},{"再生海域-海隙",{.1,.129}}};
    EXPECT(mapDirection(mapBase+Screen{{"急潮",{.66,.67}}},7)==1);
    EXPECT(mapDirection(mapBase+Screen{{"急潮",{.66,.67}}},10)==-1);
    EXPECT(mapDirection(mapBase+Screen{{"涡流",{.25,.09}},{"急潮",{.66,.67}}},8)==1);
    EXPECT(mapDirection(mapBase+Screen{{"险滩",{.60,.86}},{"急潮",{.66,.67}}},7)==-1);
    EXPECT(mapDirection(mapBase+Screen{{"狂澜",{.22,.81}},{"急潮",{.66,.67}}},10)==-1);
    EXPECT(mapDirection(mapBase+Screen{{"海魇",{.50,.82}},{"狂澜",{.22,.45}}},11)==-1);
    EXPECT(mapDirection(mapBase+Screen{{"海魔",{.50,.20}},{"无尽湍渊",{.50,.65}}},11)==1);
    {
        const auto hit11=ship(mapBase+Screen{{"海魔",{.36,.46}}},11);
        EXPECT(hit11&&hit11->name=="海魇");
        const auto hit11b=ship(mapBase+Screen{{"海魇",{.36,.46}}},11);
        EXPECT(hit11b&&hit11b->name=="海魇");
        // Exact ppocrv6-small reading on floor 11 roster drawer: 海魔-上半 + 队伍-
        const Screen floor11Roster{
            {"海域详情",{.083,.064}},{"角色列表",{.097,.142}},
            {"海魔-上半",{.392,.190}},{"队伍-",{.422,.381}},
            {"海魔-下半",{.392,.519}},{"队伍二",{.425,.710}},
            {"角色详情",{.665,.915}}
        };
        const auto d11=detail(floor11Roster,*hit11b,11);
        EXPECT(d11&&d11->confirmedName=="海魇");
        MapSearch damped;
        EXPECT(damped.next(-1)==-11);
        EXPECT(damped.next(1)==5);
        EXPECT(damped.next(-1)==-5);
    }
    EXPECT(mapDirection(mapBase+Screen{{"急潮",{.66,.67}},{"是否重置",{.47,.44}},{"取消",{.36,.67}}},7)==0);
    EXPECT(mapDirection(Screen{{"冥歌海墟",{.1,.06}},{"再生海域奖励",{.18,.86}}},7)==0);
    Stages tokens;tokens.mask=1<<8;
    Replay empty;empty.equipped={false,false};empty.coinFixture=true;
    Driver picks(tokens,dir,cfg,empty.transport());
    const auto picked=picks.run(0); if(!picked.isEmpty())qWarning()<<picked<<empty.carries<<empty.battles; EXPECT(picked.isEmpty()&&empty.carries==2&&empty.battles==1&&picks.ledger().spent.isEmpty());
    Replay single;single.equipped={true,false};single.coinFixture=true;
    Driver onlyMissing(tokens,dir,cfg,single.transport());
    EXPECT(onlyMissing.run(0).isEmpty()&&single.carries==1&&single.battles==1);
    Replay bounce;bounce.equipped={false,false};bounce.coinFixture=true;bounce.bounceCarry=true;
    Driver noPrematureStart(tokens,dir,cfg,bounce.transport());
    EXPECT(noPrematureStart.run(0).contains("未开战")&&bounce.carries==1&&bounce.battles==0);
    Replay unknown;unknown.noSlotEvidence=true;
    Driver noBlindEquip(tokens,dir,cfg,unknown.transport());
    EXPECT(noBlindEquip.run(0).contains("未开战")&&unknown.carries==0&&unknown.battles==0);
    if(argc==2||argc==3||argc==4){
        QFile f(QString::fromLocal8Bit(argv[1]));EXPECT(f.open(QIODevice::ReadOnly));
        const auto j=QJsonDocument::fromJson(f.readAll()).object();
        const auto size=j["image_size"].toArray();
        EXPECT(size.size()==2&&size[0].toInt()>0&&size[1].toInt()>0);
        Screen s;
        for(const auto &v:j["lines"].toArray()){
            const auto w=v.toObject();const auto b=w["box"].toArray();
            if(b.size()!=4||w["confidence"].toDouble()<.8)continue;
            s<<Word{clean(w["text"].toString()),{(b[0].toDouble()+b[2].toDouble()/2)/size[0].toDouble(),
                                              (b[1].toDouble()+b[3].toDouble()/2)/size[1].toDouble()}};
        }
        if(argc==4&&QString::fromLocal8Bit(argv[3])=="floor-11-record"){
            const int total=QString::fromLocal8Bit(argv[2])=="-"?2696:QString::fromLocal8Bit(argv[2]).toInt();
            const auto captured=recordOffer(s);
            EXPECT(captured&&captured->oldScore==2832&&captured->newScore==total);
            EXPECT(recordBelongsToRun(*captured,11,"海魔",total));
            auto otherReading=*captured;
            otherReading.landmark=captured->landmark=="海魔"?"海魇":"海魔";
            EXPECT(matchingRecordOffer(*captured,otherReading,11));
            EXPECT(captured->cancel.x()<.43&&captured->confirm.x()>.55);
        }else if(argc==4&&QString::fromLocal8Bit(argv[3])=="settled-floor"){
            EXPECT(result(s)==Result::Settled);
            const auto exact=settledFloor(s);EXPECT(exact&&exact->level==10&&exact->total==3588);
            auto wrongTotal=s,unknownFloor=s;
            for(auto &word:wrongTotal)if(word.text=="3588")word.text="3500";
            for(auto &word:unknownFloor)if(word.text.startsWith("即将前往"))word.text="即将前往海魇";
            EXPECT(!settledFloor(wrongTotal)&&!settledFloor(unknownFloor));
            const Screen map{{"冥歌海墟",{.08,.06}},{"再生海域-海隙",{.10,.12}}};
            int taps=0;
            Transport io;
            io.read=[&]{return taps?map:s;};io.wait=[]{};
            io.scroll=[](QPointF,int){EXPECT(false);};
            io.battle=[](const Decision&){EXPECT(false);};
            io.select=[&](QPointF pos,double){EXPECT(++taps==1&&pos.x()>.30&&pos.x()<.43&&pos.y()>.83);};
            Stages wrong;wrong.mask=1<<8;
            Driver untouched(wrong,dir,cfg,io);
            EXPECT(!untouched.returnExisting(*exact).isEmpty()&&taps==0);
            Stages ten;ten.mask=1<<9;
            Driver resume(ten,dir,cfg,io);
            EXPECT(resume.returnExisting(*exact).isEmpty()&&taps==1&&resume.ledger().settled.contains(10));
            EXPECT(resume.run(0).isEmpty()&&taps==1&&resume.ledger().spent.isEmpty());
        }else if(argc==4&&QString::fromLocal8Bit(argv[3])=="purple-title"){
            EXPECT(isSelector(s)&&action(s,{"携带","攜带"}));
            const auto raw=selectorName(s);
            EXPECT(raw=="编造者一长夜孤灯"&&tokenTitleMatches(raw,"编造者—长夜孤灯"));
            EXPECT(!tokenTitleMatches(raw,"慰藉者—长夜孤灯"));
            EXPECT(!tokenTitleMatches("编一造者—长夜孤灯","编造者—长夜孤灯"));
            EXPECT(!tokenTitleMatches("那一倒映彼方的明镜","那倒映彼方的明镜"));
            EXPECT(tokenPreviewHint("编造者一长","编造者—长夜孤灯"));
            EXPECT(!tokenPreviewHint("镌刻者一长","编造者—长夜孤灯"));
        }else if(argc==4&&QString::fromLocal8Bit(argv[3])=="map-back"){
            EXPECT(isMap(s)&&!ship(s,7)&&!mapRecord(s,7));
            EXPECT(mapRecord(s,9)&&mapRecord(s,9)->score==3612);
            EXPECT(mapDirection(s,7)==1);
            int scrolls=0;
            Transport replay;
            replay.read=[&]{return scrolls?scoredCards:s;};
            replay.wait=[]{};
            replay.recordBadge=[](QPointF){return true;};
            replay.select=[](QPointF,double){EXPECT(false);};
            replay.battle=[](const Decision&){EXPECT(false);};
            replay.scroll=[&](QPointF,int delta){EXPECT(delta==11&&scrolls==0);++scrolls;};
            Stages plan;plan.mask=(1<<6)|(1<<7)|(1<<8);
            Driver navigation(plan,dir,cfg,replay);
            EXPECT(navigation.run(0).isEmpty()&&scrolls==1&&navigation.ledger().skipped==QSet<int>({7,8,9}));
            EXPECT(navigation.ledger().spent.isEmpty());
        }else if(argc==4&&QString::fromLocal8Bit(argv[3])=="endless-detail"){
            const auto page=detail(s,Landmark{"无尽湍渊",{}},endless);
            EXPECT(page&&page->noEnemyTraits[0]&&page->noEnemyTraits[1]);
            EXPECT(page&&std::abs(page->teamY[1]-.706)<.02);
            EXPECT(!detail(s,Landmark{"急潮",{}},9));
            auto noSubtitle=s;
            for(auto &word:noSubtitle)
                if(word.text=="推荐等级100"&&word.y()>.68)word.text="未识别";
            EXPECT(!detail(noSubtitle,Landmark{"无尽湍渊",{}},endless));
            auto wrongHalf=s;
            for(auto &word:wrongHalf)if(word.text=="无尽湍渊-下半")word.text="海魇-下半";
            EXPECT(!detail(wrongHalf,Landmark{"无尽湍渊",{}},endless));
        }else if(argc==4){
            QFile pixels(QString::fromLocal8Bit(argv[2]));EXPECT(pixels.open(QIODevice::ReadOnly));
            const auto data=pixels.readAll();const int w=size[0].toInt(),h=size[1].toInt();
            EXPECT(data.size()==qsizetype(w)*h*3&&isDetail(s));
            const auto mode=QString::fromLocal8Bit(argv[3]);const auto expected=mode=="empty"?TokenSlot::Empty:TokenSlot::Equipped;
            for(int side=0;side<2;++side){
                const auto row=unique(s,[&](const Word &word){
                    return word.x()>.36&&word.x()<.49&&word.y()>(side?.56:.30)&&word.y()<(side?.79:.52)&&
                        (word.text.startsWith(side?"队伍二":"队伍一")||(!side&&(word.text=="队伍"||word.text=="队伍-"||word.text=="队伍—")));
                });
                EXPECT(row);
                const auto result=readTokenSlot(row->y()+.018,w,h,[&](int x,int y){
                    const auto i=(qsizetype(y)*w+x)*3;
                    return std::array<int,3>{(unsigned char)data[i],(unsigned char)data[i+1],(unsigned char)data[i+2]};
                });
                EXPECT(result==((mode=="mixed"&&side==1)?TokenSlot::Empty:expected));
            }
        }else if(argc==3){
            QFile pixels(QString::fromLocal8Bit(argv[2]));EXPECT(pixels.open(QIODevice::ReadOnly));
            const auto data=pixels.readAll();const int w=size[0].toInt(),h=size[1].toInt();
            EXPECT(data.size()==qsizetype(w)*h*3);
            auto same=[&](QPointF point){return completionBadge(point,w,h,[&](int x,int y){
                const auto i=(qsizetype(y)*w+x)*3;
                return std::array<int,3>{(unsigned char)data[i],(unsigned char)data[i+1],(unsigned char)data[i+2]};
            });};
            const auto seven=mapRecord(s,7),eight=mapRecord(s,8);
            EXPECT(seven&&seven->score==2900&&same(seven->label.at));
            EXPECT(eight&&eight->score==3000&&same(eight->label.at));
            EXPECT(!same({.4,.41})&&!mapRecord(s,9));
            Transport repro;
            repro.read=[&]{return s;};repro.wait=[]{};
            repro.recordBadge=same;
            repro.select=[](QPointF,double){EXPECT(false);};
            repro.battle=[](const Decision&){EXPECT(false);};
            repro.scroll=[](QPointF,int){EXPECT(false);};
            Stages recovered;recovered.mask=(1<<6)|(1<<7);
            Driver actual(recovered,dir,cfg,repro);
            EXPECT(actual.run(0).isEmpty()&&actual.ledger().skipped==QSet<int>({7,8}));
            EXPECT(actual.ledger().spent.isEmpty()&&actual.ledger().settled.isEmpty());
        }else if(seasonRecap(s)){
            const auto hit=recapConfirm(s);
            EXPECT(!isMap(s)&&hit&&hit->x()>.48&&hit->x()<.52&&hit->y()>.86&&hit->y()<.91);
        }else if(tokenUnlockOverlay(s)){
            const auto hit=tokenUnlockDismiss(s);
            EXPECT(!isMap(s)&&hit&&hit->x()>.47&&hit->x()<.53&&hit->y()>.80&&hit->y()<.89);
        }else{
            const auto page=detail(s,Landmark{"急潮",{}},9);
            EXPECT(page&&page->enemies[0].size()==1&&page->enemies[1].size()==1);
            EXPECT(!detail(s,Landmark{"其他海域",{}},9));
            for(int n=0;n<s.size();++n)if(s[n].text=="队伍二"){s.removeAt(n);break;}
            EXPECT(!detail(s,Landmark{"急潮",{}},9));
        }
        qInfo()<<"Sea captured-frame OCR validated without input.";
    }
    qInfo()<<"Sea policy / synthetic screen assertions:"<<checks;
}
