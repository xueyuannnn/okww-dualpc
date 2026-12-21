#pragma once
// Sea configuration is an optional, self-contained member of Raid Plan v1.
// It never owns a game capture, a workshop script, or live inventory.
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <array>
#include <optional>

namespace okww::runtime::raid::sea {
constexpr int endless = 12; // local key, never an OCR label for "第12层"
constexpr int last = 11;
constexpr int defaultMask = (1<<8)|(1<<9)|(1<<10)|(1<<11);
constexpr int unknown = -1;
inline const QStringList elements{"衍射","导电","热熔","冷凝","气动","湮灭"};
inline const QStringList effects{"光噪","电磁","聚爆","霜渐","风蚀","虚湮"};
inline const QStringList categories{"黄金","精铸（紫）","漂流（蓝）","斑驳"};
inline const QStringList halves{"上半","下半"};
inline QString title(int level){return level==endless?QString("无尽湍渊"):QString("第 %1 层").arg(level);}
inline QString zone(int level){return level<=6?QString("禁忌海域"):level<=last?QString("再生海域"):title(level);}
inline QString keyForSide(int side){return side?QStringLiteral("Lower Half Team"):QStringLiteral("Upper Half Team");}
inline QString normalized(QString name){
    return name.normalized(QString::NormalizationForm_KC).toCaseFolded()
        .remove(QRegularExpression(QStringLiteral("[\\s—–·.。…－-]")));
}
inline bool label(const QJsonValue &s,int n=48){
    return s.isString()&&s.toString().size()<=n&&
        !s.toString().contains(QRegularExpression(QStringLiteral("[\\x00-\\x1F<>]")));
}
inline int elementOf(const QString &text){
    int result=-1;
    for(int i=0;i<6;++i)if(text.contains(elements.at(i))||text.contains(effects.at(i))){
        if(result!=-1)return -1;
        result=i;
    }
    return result;
}
struct Token {
    QString key,name;
    int tier=0,element=-1,remaining=-1,weight=0; // -1 is unlimited, never a guessed count
    bool finite() const{return remaining>=0;}
};
struct Inventory {
    std::array<QString,3> golden{};
    std::array<int,3> affinity{-1,-1,-1};
    // Keep Rev9's first eight finite counters byte-compatible. The last three
    // are reference-only purple seals from Encore /whiwa/0; never auto-pick
    // these unless the player names them and the selector confirms availability.
    std::array<int,11> remaining{2,2,2,2,2,2,2,2,2,2,2};
    QList<Token> tokens()const{
        QList<Token> out;
        for(int i=0;i<3;++i)out<<Token{"gold"+QString::number(i+1),golden[i],0,affinity[i],remaining[i],110};
        out<<Token{"seal","狂欢者—船长印章",1,-1,remaining[3],90}
           <<Token{"echo","编造者—长夜孤灯",1,-1,remaining[4],84}
           <<Token{"effect","慰藉者—长夜孤灯",1,-1,remaining[5],83}
           <<Token{"interference","希冀者—长夜孤灯",1,-1,remaining[6],82}
           <<Token{"shock","镌刻者—长夜孤灯",1,-1,remaining[7],81}
           <<Token{"pardon","赦免者—船长印章",1,-1,remaining[8],0}
           <<Token{"pilgrim","朝圣者—船长印章",1,-1,remaining[9],0}
           <<Token{"plunder","掠夺者—船长印章",1,-1,remaining[10],0}
           <<Token{"contract","眷属-珍奇契约",1,-1,-1,0}
           <<Token{"flag","审判-遗落令旗",2,-1,-1,40}
           <<Token{"sermon","布道-遗落令旗",2,-1,-1,0}
           <<Token{"hunt","游猎-遗落令旗",2,-1,-1,0};
        for(int i=0;i<6;++i)out<<Token{"coin"+QString::number(i),elements[i]+"-锈蚀古币",3,i,-1,64};
        return out;
    }
};
struct Half {
    QStringList team; // canonical character ids; empty inherits saved upper/lower defaults
    bool automatic=false;
    bool configuredAxis=false; // false = native, true = user's existing team mode, not script text
    int resistance=-1; // fallback if not reliably read from the detail page
    QString token; // empty=keep, "auto"=score, "priority"=ordered allowlist, otherwise exact key
    QStringList priority; // per floor & half. No positional guesses or implicit automatic fallback.
    bool ranks() const{return token=="priority";}
    bool flexible() const{return ranks()||token=="auto";}
    QJsonObject encode(int side)const{
        QJsonObject o;
        if(!team.isEmpty())o["team"]=QJsonArray::fromStringList(team);
        if(automatic)o["auto"]=true;
        if(configuredAxis!=bool(side))o["axis"]=configuredAxis?"team":"builtin";
        if(resistance>=0)o["resist"]=resistance;
        if(!token.isEmpty())o["token"]=token;
        if(!priority.isEmpty())o["priority"]=QJsonArray::fromStringList(priority);
        return o;
    }
};
using Pair=std::array<Half,2>;
using Squads=std::array<QStringList,2>;
inline Pair defaults(){Pair p{};p[1].configuredAxis=true;return p;}
inline bool readPeople(const QJsonValue &v,QStringList &dst){
    if(!v.isArray()||v.toArray().isEmpty()||v.toArray().size()>3)return false;
    for(const auto &e:v.toArray()){
        if(!label(e)||e.toString().trimmed().isEmpty())return false;
        dst<<e.toString().trimmed();
    }
    return true;
}
struct Stages {
    int mask=defaultMask;
    bool enabled=true;
    std::array<Pair,endless> rows;
    Pair sharedTokens=defaults();
    bool sharing=false;
    int overrides=0,savedOverrides=0;
    Inventory inventory;
    // Explicitly selected candidate teams are frozen into the snapshot. Never
    // assume the whole character library is owned, trained, or an available team.
    QList<QStringList> candidates;
    Stages(){rows.fill(defaults());}
    static void tokenFrom(Half &dst,const Half &src){dst.token=src.token;dst.priority=src.priority;}
    bool floorPriority(int n)const{return n>=1&&n<=endless&&(overrides&(1<<(n-1)));}
    Pair effective(int n)const{
        auto pair=rows.at(n-1);
        if(sharing&&!floorPriority(n))for(int i=0;i<2;++i)tokenFrom(pair[i],sharedTokens[i]);
        return pair;
    }
    Half &editPriority(int n,int side){return floorPriority(n)?rows.at(n-1)[side]:sharedTokens[side];}
    void setFloorPriority(int n,bool enabled){
        if(n<1||n>endless)return;
        const int bit=1<<(n-1);
        if(enabled){
            if(!(savedOverrides&bit)){
                for(int i=0;i<2;++i)tokenFrom(rows.at(n-1)[i],sharedTokens[i]);
                savedOverrides|=bit;
            }
            overrides|=bit;
        }else overrides&=~bit;
    }
    void migratePriorities(){
        if(sharing)return;
        sharing=true;
        // Old "empty" rows had no rule. Use the first explicitly configured
        // rule for each half as the shared default; keep every distinct saved
        // rule as an override instead of discarding the player's settings.
        auto order=selectedLevels();
        for(int n=1;n<=endless;++n)if(!selected(n))order<<n;
        for(int i=0;i<2;++i)for(int n:order)if(!rows[n-1][i].priority.isEmpty()){
            tokenFrom(sharedTokens[i],rows[n-1][i]);break;
        }
        for(int n=1;n<=endless;++n){
            auto &row=rows[n-1];bool different=false,saved=false;
            for(int i=0;i<2;++i)if(!row[i].priority.isEmpty()){
                saved=true;
                if(row[i].priority!=sharedTokens[i].priority)different=true;
            }
            if(saved){
                for(int i=0;i<2;++i)if(row[i].priority.isEmpty())tokenFrom(row[i],sharedTokens[i]);
                savedOverrides|=1<<(n-1);
                if(different)overrides|=1<<(n-1);
            }
        }
    }
    // The previous page owns the only two lineups. Preserve floors, combat
    // axes, resistance, inventory and explicit priorities from older plans.
    void useBaseLineupsAndPriority(){
        const auto known=inventory.tokens();
        candidates.clear();
        for(auto &pair:rows)for(auto &half:pair){
            half.team.clear();half.automatic=false;
            if(half.priority.isEmpty()&&!half.token.isEmpty()){
                for(const auto &candidate:known)if(candidate.key==half.token){
                    half.priority<<candidate.key;break;
                }
            }
            half.token=half.priority.isEmpty()?QString{}:QStringLiteral("priority");
        }
        migratePriorities();
    }
    Stages lineupsOnly()const{
        auto copy=*this;
        const auto clear=[](Pair &pair){for(auto &half:pair){half.token.clear();half.priority.clear();}};
        clear(copy.sharedTokens);
        for(auto &pair:copy.rows)clear(pair);
        return copy;
    }
    bool selected(int n)const{return n>=1&&n<=endless&&(mask&(1<<(n-1)));}
    QList<int> selectedLevels()const{
        QList<int> out;for(int n=1;n<=endless;++n)if(selected(n))out<<n;
        return out;
    }
    QString summary()const{
        QStringList out;
        for(int n:selectedLevels())out<<((n==endless)?QString("无尽"):QString::number(n));
        return QString("海墟 · %1 · %2 关").arg(out.join(" / ")).arg(out.size());
    }
    QJsonObject encode()const{
        QJsonObject o{{"v",1},{"mask",mask}},data;
        if(!enabled)o["enabled"]=false;
        for(int n=1;n<=endless;++n){
            const auto &p=rows[n-1];
            const auto top=p[0].encode(0),bottom=p[1].encode(1);
            if(!top.isEmpty()||!bottom.isEmpty())data[QString::number(n)]=QJsonArray{top,bottom};
        }
        if(!data.isEmpty())o["floors"]=data;
        if(sharing){
            o["sharedPriority"]=QJsonArray{QJsonArray::fromStringList(sharedTokens[0].priority),
                                          QJsonArray::fromStringList(sharedTokens[1].priority)};
            if(overrides)o["priorityOverrides"]=overrides;
            if(savedOverrides)o["priorityDrafts"]=savedOverrides;
        }
        QJsonArray names,attrs,counts,teams;
        for(const auto &s:inventory.golden)names<<s;
        for(int e:inventory.affinity)attrs<<e;
        for(int c:inventory.remaining)counts<<c;
        for(const auto &team:candidates)teams<<QJsonArray::fromStringList(team);
        if(inventory.golden!=Inventory{}.golden||inventory.affinity!=Inventory{}.affinity){
            o["gold"]=names;o["elements"]=attrs;
        }
        if(inventory.remaining!=Inventory{}.remaining){
            if(inventory.remaining[8]==2&&inventory.remaining[9]==2&&inventory.remaining[10]==2)
                while(counts.size()>8)counts.removeLast();
            o["left"]=counts;
        }
        if(!teams.isEmpty())o["teams"]=teams;
        return o;
    }
    static std::optional<Stages> read(const QJsonValue &v){
        const auto o=v.toObject();
        Stages s;s.mask=o["mask"].toInt(-1);
        if(o["v"].toInt()!=1||s.mask<=0||s.mask>=(1<<endless))return {};
        if(o.contains("enabled")&&!o["enabled"].isBool())return {};
        s.enabled=o["enabled"].toBool(true);
        auto ints=[](QJsonArray a,auto &dest,int lo,int hi){
            if(a.size()!=int(dest.size()))return false;
            int ix=0;
            for(const auto &e:a){int i=e.toInt(-99);if(i<lo||i>hi)return false;dest[ix++]=i;}
            return true;
        };
        if(o.contains("left")){
            auto left=o["left"].toArray();
            if(left.size()==8)while(left.size()<11)left.append(2);
            if(!ints(left,s.inventory.remaining,0,2))return {};
        }
        if(o.contains("gold")||o.contains("elements")){
            if(o["gold"].toArray().size()!=3||!ints(o["elements"].toArray(),s.inventory.affinity,-1,5))return {};
            for(int i=0;i<3;++i){
                const auto name=o["gold"].toArray().at(i);
                if(!label(name,40))return {};
                s.inventory.golden[i]=name.toString().trimmed();
            }
        }
        QSet<QString> keys{"","auto","priority"},names;
        for(const auto &t:s.inventory.tokens()){
            keys<<t.key;
            if(t.name.isEmpty())continue;
            const auto normal=normalized(t.name);
            if(normal.isEmpty()||names.contains(normal))return {};
            names<<normal;
        }
        if(o.contains("sharedPriority")){
            const auto shared=o["sharedPriority"].toArray();
            if(shared.size()!=2)return {};
            s.sharing=true;
            s.overrides=o["priorityOverrides"].toInt(o.contains("priorityOverrides")?-1:0);
            s.savedOverrides=o["priorityDrafts"].toInt(o.contains("priorityDrafts")?-1:s.overrides);
            if(s.overrides<0||s.savedOverrides<0||s.overrides>=(1<<endless)||s.savedOverrides>=(1<<endless)||
               (s.overrides&~s.savedOverrides))return {};
            for(int i=0;i<2;++i){
                const auto list=shared.at(i);
                if(!list.isArray()||list.toArray().size()>21)return {};
                for(const auto &value:list.toArray()){
                    const auto key=value.toString();
                    if(key.isEmpty()||key=="auto"||key=="priority"||!keys.contains(key)||s.sharedTokens[i].priority.contains(key))return {};
                    s.sharedTokens[i].priority<<key;
                }
                if(!s.sharedTokens[i].priority.isEmpty())s.sharedTokens[i].token="priority";
            }
        }else if(o.contains("priorityOverrides")||o.contains("priorityDrafts"))return {};
        if(o.contains("teams")){
            if(!o["teams"].isArray()||o["teams"].toArray().size()>24)return {};
            for(auto item:o["teams"].toArray()){
                QStringList people;if(!readPeople(item,people))return {};s.candidates<<people;
            }
        }
        if(o.contains("floors")&&!o["floors"].isObject())return {};
        const auto saved=o.value("floors").toObject();
        for(auto it=saved.begin();it!=saved.end();++it){
            int n=it.key().toInt();
            if(n<1||n>endless||QString::number(n)!=it.key()||it.value().toArray().size()!=2)return {};
            for(int side=0;side<2;++side){
                const auto row=it.value().toArray().at(side);if(!row.isObject())return {};
                const auto h=row.toObject();
                auto &out=s.rows[n-1][side];
                if(h.contains("team")&&!readPeople(h["team"],out.team))return {};
                if(h.contains("auto")&&!h["auto"].isBool())return {};
                out.automatic=h["auto"].toBool();
                if(out.automatic&&!out.team.isEmpty())return {};
                if(h.contains("axis")){
                    if(h["axis"]!="builtin"&&h["axis"]!="team")return {};
                    out.configuredAxis=h["axis"]=="team";
                }
                if(side==0&&out.automatic&&out.configuredAxis)return {};
                if(h.contains("resist")){
                    out.resistance=h["resist"].toInt(-1);
                    if(out.resistance<0||out.resistance>5)return {};
                }
                if(h.contains("token")&&(!h["token"].isString()||!keys.contains(h["token"].toString())))return {};
                out.token=h["token"].toString();
                if(h.contains("priority")){
                    if(!h["priority"].isArray()||h["priority"].toArray().size()>21)return {};
                    for(const auto &item:h["priority"].toArray()){
                        const auto key=item.toString();
                        if(key.isEmpty()||key=="auto"||key=="priority"||!keys.contains(key)||out.priority.contains(key))return {};
                        out.priority<<key;
                    }
                }
                if(out.ranks()&&out.priority.isEmpty())return {};
            }
        }
        return s;
    }
};

template<class D> inline QStringList resolve(const D &d,const QStringList &people){
    QStringList ids;
    for(auto name:people){
        const auto id=d.id(name);
        if(id.isEmpty()||ids.contains(id))return {};
        ids<<id;
    }
    return ids.size()<=3?ids:QStringList{};
}
template<class D> inline Squads baseSquads(const D &dir,const QJsonObject &cfg){
    Squads out;
    for(int i=0;i<2;++i)out[i]=resolve(dir,cfg.value(keyForSide(i)).toString()
        .split(QRegularExpression("[\\s,，、/|]+"),Qt::SkipEmptyParts));
    return out;
}
inline bool conflict(const QStringList &a,const QStringList &b){
    for(const auto &x:a)if(b.contains(x))return true;
    return false;
}
inline QStringList signature(QStringList people){people.sort();return people;}
template<class D> inline int affinity(const D &d,const QStringList &team){
    QSet<int> main,all;
    for(const auto &id:team){
        const int element=d.elements.value(id,-1);if(element<0||element>=6)continue;
        all<<element;if(d.jobs.value(id,-1)==0)main<<element;
    }
    if(main.size()==1)return *main.cbegin();
    return all.size()==1?*all.cbegin():-1;
}
struct Decision {
    int level=0;
    Squads teams;
    std::array<QString,2> tokens;
    std::array<bool,2> configured{};
    std::array<int,2> attributes{-1,-1};
    bool useConfigured(const QStringList &observed)const{
        if(observed.isEmpty()||observed.size()>3||observed.contains(QString{}))return false;
        for(int i=0;i<2;++i)
            if(signature(teams[i])==signature(observed))return configured[i];
        // Never run a custom start-up sequence on an unrecognised/full-concerto party.
        return false;
    }
};
struct InventoryView {
    QHash<QString,int> confirmed; // observed remaining from a live selector; absent means unknown
    QSet<QString> unavailable;
    // Optional evidence per half. Empty means that this verified selector
    // did not expose a usable priority target. Missing means "planning only".
    QHash<int,QSet<QString>> priorityVisible;
    QHash<QString,int> spent;
    QSet<int> settled;
    QSet<int> skipped;
    bool done(int level)const{return settled.contains(level)||skipped.contains(level);}
    bool confirm(const Decision &d,bool consumptionConfirmed,const Inventory &inv){
        if(!consumptionConfirmed||d.level<1||d.level>endless||settled.contains(d.level))return false;
        settled<<d.level;
        if(d.level!=endless)for(const auto &t:inv.tokens())if(t.finite())
            for(const auto &chosen:d.tokens)if(chosen==t.key){
                ++spent[t.key];
                if(confirmed.contains(t.key))confirmed[t.key]=std::max(0,confirmed.value(t.key)-1);
            }
        return true;
    }
};
struct Route {
    QMap<int,Decision> stages;
    QHash<QString,int> reserved;
    QString error;
};
using Enemies=QMap<int,std::array<std::optional<QSet<int>>,2>>;
inline int benefit(const Token &token,int att){
    if(!token.weight||token.name.isEmpty())return 0;
    if((token.tier==0||token.tier==3)&&(att<0||token.element!=att))return 0;
    return token.weight;
}
inline int candidatesScore(int affinity,bool resisted,int level){
    return (affinity>=0?2:0)-(resisted?180+3*level:0);
}
// No fatigue carries between levels. Reserve explicit picks before planning
// other slots, then assign the scarcer buffs to the harder floors first.
// Scans and provisional choices do not consume inventory.
template<class D> Route plan(const Stages &s,const D &dir,const QJsonObject &cfg,
                             const InventoryView &live={},const Enemies &enemies={}){
    Route route;
    auto bad=[&](const QString &msg){route.error=msg;return route;};
    if(!s.mask||s.mask<0||s.mask>=(1<<endless))return bad("至少勾选一个海墟关卡");
    const auto home=baseSquads(dir,cfg);
    QList<QStringList> pool;
    auto add=[&](QStringList team){
        if(team.isEmpty()||team.size()>3)return;
        for(const auto &existing:pool)if(signature(existing)==signature(team))return;
        pool<<team;
    };
    for(const auto &t:home)add(t);
    for(const auto &t:s.candidates){
        auto team=resolve(dir,t);
        if(team.isEmpty())return bad("海墟备选队有重复或未识别的角色");
        add(team);
    }
    auto bank=s.inventory.tokens();
    QHash<QString,int> left;
    for(const auto &t:bank)if(t.finite()){
        left[t.key]=std::max(0,t.remaining-live.spent.value(t.key));
        if(live.confirmed.contains(t.key))left[t.key]=std::min(left.value(t.key),live.confirmed.value(t.key));
    }
    auto levels=s.selectedLevels();
    for(int n:levels){
        if(live.done(n))continue;
        const auto p=s.effective(n);
        for(int i=0;i<2;++i){
            const auto &h=p[i];
            auto subject=title(n)+halves[i];
            if(!h.team.isEmpty()){
                const auto team=resolve(dir,h.team);
                if(team.isEmpty())return bad(subject+"需指定三名不同且可识别的角色");
                add(team);
            }
            if(!h.token.isEmpty()&&!h.flexible()){
                const auto it=std::find_if(bank.cbegin(),bank.cend(),[&](const Token &t){return t.key==h.token;});
                if(it==bank.cend()||it->name.isEmpty())return bad(subject+"信物名称未确认，请先填写本期库存");
                if(live.unavailable.contains(it->key))return bad(subject+"指定信物当前不可用："+it->name);
                if(it->finite()&&n!=endless){
                    if(left.value(it->key)<1)return bad(subject+"超出库存："+it->name);
                    --left[it->key];++route.reserved[it->key];
                }
            }
        }
    }
    std::reverse(levels.begin(),levels.end());
    // Match explicit preference lists before scoring optional auto choices. A
    // named fixed selection above has already been reserved. Try higher stages
    // first; reassign only when that frees a slot for an otherwise blocked
    // team. An unresolved list never silently falls through to a random buff.
    QHash<int,QString> ranked;
    QHash<QString,QList<int>> owners;
    QHash<int,QStringList> eligible;
    for(int n:levels)if(!live.done(n)){
        for(int side=0;side<2;++side){
            const auto h=s.effective(n)[side];
            if(!h.ranks())continue;
            const int slot=2*n+side;
            for(const auto &id:h.priority){
                if(live.unavailable.contains(id))continue;
                if(live.priorityVisible.contains(slot)&&!live.priorityVisible.value(slot).contains(id))continue;
                const auto token=std::find_if(bank.cbegin(),bank.cend(),[&](const Token &t){return t.key==id;});
                if(token==bank.cend()||token->name.isEmpty())continue;
                if(n!=endless&&token->finite()&&left.value(id)<=0)continue;
                eligible[slot]<<id;
            }
            QSet<int> visited;
            auto place=[&](auto &&self,int cursor)->bool{
                if(visited.contains(cursor))return false;
                visited<<cursor;
                // Retain the earlier half/floor's first choice where possible.
                for(const auto &key:eligible.value(cursor)){
                    if(ranked.value(cursor)==key)continue;
                    if(cursor/2==endless||!left.contains(key)||owners.value(key).size()<left.value(key)){
                        if(cursor/2!=endless&&left.contains(key))owners[key]<<cursor;
                        ranked[cursor]=key;return true;
                    }
                }
                for(const auto &key:eligible.value(cursor)){
                    if(ranked.value(cursor)==key)continue;
                    const auto occupants=owners.value(key);
                    for(auto owner:occupants)if(self(self,owner)){
                        owners[key].removeOne(owner);owners[key]<<cursor;ranked[cursor]=key;return true;
                    }
                }
                return false;
            };
            if(!place(place,slot))return bad(title(n)+halves[side]+"优先级内没有可用信物，请补充候选或检查库存");
        }
    }
    for(auto it=owners.cbegin();it!=owners.cend();++it){
        const int count=int(it.value().size());left[it.key()]-=count;route.reserved[it.key()]+=count;
    }
    for(int n:levels){
        if(live.done(n))continue;
        const auto p=s.effective(n);const auto foes=enemies.value(n);
        std::array<QList<QStringList>,2> choices;
        for(int i=0;i<2;++i){
            if(p[i].automatic)choices[i]=pool;
            else choices[i]<<(!p[i].team.isEmpty()?resolve(dir,p[i].team):home[i]);
            if(choices[i].isEmpty())return bad(title(n)+halves[i]+"没有可自动选择的完整队伍");
        }
        int best=-100000;Decision chosen;chosen.level=n;
        for(const auto &top:choices[0])for(const auto &bottom:choices[1]){
            if(conflict(top,bottom))continue;
            Decision d;d.level=n;d.teams={top,bottom};
            int score=0;
            std::array<QList<const Token*>,2> alternatives;
            for(int i=0;i<2;++i){
                d.configured[i]=p[i].configuredAxis&&!(i==0&&p[i].automatic);
                const auto att=d.attributes[i]=affinity(dir,d.teams[i]);
                const bool resisted=att!=-1&&(foes[i]?foes[i]->contains(att):p[i].resistance==att);
                score+=candidatesScore(att,resisted,n)+(d.teams[i]==home[i]?1:0);
                const auto key=p[i].ranks()?ranked.value(2*n+i):p[i].token;
                if(key.isEmpty())alternatives[i]<<nullptr;
                else for(const auto &t:bank){
                    if(key=="auto"){
                        if(live.unavailable.contains(t.key)||!benefit(t,att))continue;
                        if(t.finite()&&n!=endless&&left.value(t.key)<=0)continue;
                    }else if(t.key!=key)continue;
                    alternatives[i]<<&t;
                }
                std::stable_sort(alternatives[i].begin(),alternatives[i].end(),[&](auto a,auto b){
                    return (a?benefit(*a,att):0)>(b?benefit(*b,att):0);
                });
                // Only contention is for one token shared with the other half.
                if(alternatives[i].size()>2)alternatives[i].resize(2);
            }
            for(auto a:alternatives[0])for(auto b:alternatives[1]){
                if(n!=endless&&a&&a==b&&a->finite()&&p[0].token=="auto"&&p[1].token=="auto"&&left.value(a->key)<2)continue;
                const int value=score+(a?benefit(*a,d.attributes[0]):0)+(b?benefit(*b,d.attributes[1]):0);
                if(value<=best)continue;
                d.tokens={a?a->key:QString{},b?b->key:QString{}};
                chosen=d;best=value;
            }
        }
        if(best==-100000)return bad(title(n)+"上下半角色重复，或没有可用的信物组合");
        for(int i=0;i<2;++i)if(n!=endless&&p[i].token=="auto"&&left.contains(chosen.tokens[i])){
            --left[chosen.tokens[i]];++route.reserved[chosen.tokens[i]];
        }
        route.stages[n]=chosen;
    }
    return route;
}
} // namespace okww::runtime::raid::sea
