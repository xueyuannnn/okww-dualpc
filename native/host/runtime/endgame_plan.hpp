#pragma once

#include "endgame_policy.hpp"
#include "tower_policy.hpp"
#include "matrix_options.hpp"
#include "wastes_plan.hpp"
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QVector>
#include <algorithm>
#include <array>

// One pure, device-independent policy for the editor, saved profiles, queue
// snapshots and runner. A plan is metadata about an existing task, not a script.
namespace okww::runtime::raid {
inline const QString planKey="Raid Plan";
inline const QStringList towerKeys{"Echo Tower Team","Resonance Tower Team","Overdrive Tower Team"};
inline const QStringList towerNames{"左塔","中塔","右塔"};
inline bool validFloor(int tower,int floor){return tower>=0&&tower<3&&floor>=0&&floor<4;}
inline QString floorKey(int tower,int floor){
    // UI drafts and team reservations use the same stable physical location.
    return validFloor(tower,floor)?QString("Tower Floor/%1/%2").arg(tower).arg(floor):QString{};
}
inline bool supported(const QString &mode){return mode=="TowerTask"||mode=="WastesTask"||mode=="MatrixTask";}
inline int cost(int tower,int floor){return tower==1?5:floor+1;} // zero-based, in the displayed list order
inline QString normal(QString name){
    name=name.normalized(QString::NormalizationForm_KC).trimmed().toCaseFolded();
    name.replace(QChar(0x30fb),QChar(0xb7));
    if(name=="清霄")return "清宵";
    if(name=="锁瞑")return "锁暝";
    return name;
}
inline QStringList members(const QString &v){return v.split(QRegularExpression("[\\s,，、/|]+"),Qt::SkipEmptyParts);}
inline QStringList rows(const QString &v){
    auto lines=v.split(QRegularExpression("[;；\\n]+"),Qt::SkipEmptyParts);
    lines.removeIf([](const auto &line){return line.trimmed().isEmpty();});return lines;
}
// Persist the override, not the resolved default. Consumers receive a concrete
// value only at execution/snapshot boundaries. "off" is a real override.
inline QJsonObject resolvedBattle(QJsonObject config, const QJsonValue &global){
    if(config.value("Battle Start Mode")=="inherit"){
        if(global=="recognition"||global=="forced_f")config["Battle Start Mode"]=global;
        else config["Battle Start Mode"]="off"; // missing or invalid global data cannot authorize combat
    }
    return config;
}
inline QJsonObject values(const QJsonObject &task){
    QJsonObject result;
    for(auto v:task.value("fields").toArray()){
        const auto f=v.toObject();
        if(!f["key"].toString().isEmpty())result[f["key"].toString()]=f.value("value");
    }
    if(supported(task.value("id").toString()))
        return resolvedBattle(result,task.value("global_battle_mode"));
    return result;
}

// The engine, existing profiles and immutable queue snapshots all use the
// original three keys. Only the profile keeps a private copy of the inactive
// protocol. Switching is a single profile write, never a series of edits that
// could briefly charge one protocol for the other protocol's teams.
inline const QString matrixProtocolKey="Run Stable Protocol";
inline const QString matrixBankKey="_matrix_other_protocol";
inline QJsonObject matrixLedger(const QJsonObject &config){
    return {{matrixProtocolKey,config.value(matrixProtocolKey).toBool()},
            {"Team List",config.value("Team List").toString()},
            {planKey,config.value(planKey).toString()}};
}
inline bool selectMatrixProtocol(QJsonObject &config,bool stable){
    const auto flag=config.value(matrixProtocolKey);
    if(!flag.isUndefined()&&!flag.isBool())return false;
    if(flag.toBool()==stable)return true;
    const auto backup=config.value(matrixBankKey);
    const auto other=backup.toObject();
    // A legacy profile owns only the active ledger. Do not silently clone it
    // into an unseen protocol, or overwrite a damaged/future private bank.
    if((!backup.isUndefined()&&(!backup.isObject()||other.size()!=3||
        !other.value(matrixProtocolKey).isBool()||other.value(matrixProtocolKey).toBool()!=stable||
        !other.value("Team List").isString()||!other.value(planKey).isString()))||
        !config.value("Team List").isString()||!config.value(planKey).isString())return false;
    config[matrixBankKey]=matrixLedger(config);
    config[matrixProtocolKey]=stable;
    config["Team List"]=other.value("Team List").toString();
    config[planKey]=other.value(planKey).toString();
    return true;
}
// Queue editing can inspect either protocol without changing the live page.
// The inactive bank is catalog metadata, not a field and not part of a queue
// snapshot. An invalid bank yields no snapshot rather than the wrong roster.
inline QJsonObject matrixSnapshot(const QJsonObject &task,bool stable){
    if(task.value("id")!="MatrixTask")return {};
    auto result=values(task);
    if(!result.value(matrixProtocolKey).isBool())return {};
    if(task.contains("matrix_other_protocol"))result[matrixBankKey]=task.value("matrix_other_protocol");
    if(!selectMatrixProtocol(result,stable))return {};
    result.remove(matrixBankKey);
    return result;
}

struct Directory {
    QHash<QString,QString> byName,display;
    QHash<QString,int> jobs,elements;
    QStringList ids;
    explicit Directory(const QJsonArray &characters={}){
        for(auto v:characters){
            const auto r=v.toObject();
            const auto id=r["id"].toString(),name=r["name"].toString();
            if(id.isEmpty()||name.isEmpty())continue;
            ids<<id;byName[normal(id)]=id;byName[normal(name)]=id;display[id]=name;
            jobs[id]=r["role"].toInt(-1);
            elements[id]=r["element"].toInt(-1);
        }
    }
    QString id(const QString &name)const{return byName.value(normal(name));}
    int baseLimit(const QString &id)const{return jobs.value(id,-1)==2?2:1;}
    QString canonical(const QString &name)const{
        const auto result=id(name);return result.isEmpty()?"?"+normal(name):result;
    }
};

struct Plan {
    static constexpr int version=1;
    QString mode,cycle,error;
    std::array<int,3> upper{3,3,3}; // bits 0..3, two groups; default rows 1–2 and 3–4
    std::array<QString,12> effects{};
    // v1's six shared/upper fields stay untouched. v2 stores all twelve
    // physical floors together with their coverage in one immutable Raid Plan.
    // Keeping the version distinct prevents older clients from silently
    // dispatching the old shared crews when opening a per-floor queue.
    static constexpr int towerFloorVersion=2;
    using FloorTeams=std::array<QString,12>;
    std::optional<FloorTeams> floorTeams;
    static Plan freshTower(){
        Plan p("TowerTask");p.sidePolicy.lateOnly={true,true};p.sidePolicy.skipThird={true,true};p.floorTeams.emplace();
        return p;
    }
    QString towerCrew(const QJsonObject &cfg,int tower,int floor)const{
        if(mode!="TowerTask"||!error.isEmpty()||!validFloor(tower,floor))return {};
        if(sidePolicy.legacyFloor(tower,floor)){
            const auto saved=sidePolicy.previous[TowerPolicy::previousIndex(tower,floor)];
            if(!saved.isEmpty())return saved;
        }
        if(floorTeams)return (*floorTeams)[4*tower+floor];
        return cfg.value(field(tower,floor,cfg.value("Split Tower Teams").toBool())).toString();
    }
    static bool validCrew(const QString &crew){
        static const QRegularExpression controls("[\\x00-\\x1f\\x7f]");
        return crew.size()<=256&&!crew.contains(controls)&&members(crew).size()<=3;
    }
    void migrateTowerSkip(const QJsonObject &cfg){
        if(mode!="TowerTask"||!sidePolicy.replay)return;
        FloorTeams migrated{};
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)
            migrated[4*t+f]=members(towerCrew(cfg,t,f)).join(',');
        floorTeams=std::move(migrated);
        for(int i=0;i<2;++i){
            const int skip=sidePolicy.skipCount(i*2);
            sidePolicy.lateOnly[i]=skip>=2;sidePolicy.skipThird[i]=skip==3;
        }
        sidePolicy.replay=0;sidePolicy.previous={};
    }
    bool setTowerCrew(const QJsonObject &cfg,int tower,int floor,const QString &crew){
        if(mode!="TowerTask"||!error.isEmpty()||!validFloor(tower,floor)||!validCrew(crew))return false;
        migrateTowerSkip(cfg);
        if(!floorTeams){
            // Snapshot all legacy assignments BEFORE editing. A blank saved
            // floor now really means blank, not "fall back to the old squad".
            FloorTeams migrated{};
            for(int t=0;t<3;++t)for(int f=0;f<4;++f){
                // The legacy parser also accepted tabs/newlines as separators.
                // Preserve its identities, not control characters, in v2.
                const auto team=members(towerCrew(cfg,t,f)).join(',');
                if((t!=tower||f!=floor)&&!validCrew(team))return false;
                migrated[4*t+f]=team;
            }
            floorTeams=std::move(migrated);
        }
        (*floorTeams)[4*tower+floor]=crew.trimmed();
        return true;
    }
    TowerPolicy sidePolicy;
    bool towerRun(int tower,int floor)const{
        return sidePolicy.action(tower,floor)==TowerPolicy::Action::Challenge;
    }
    std::array<QString,2> tokens{};
    std::array<int,2> tokenSlots{};
    std::optional<sea::Stages> wastes;
    QMap<QString,int> limits;
    MatrixOptions matrix;
    int circuit=1;
    std::array<int,8> byTeam{},byRound{};

    // Optional display references only. Never a circuit ordinal, click position or trigger.
    // Existing v1 plans encode identically until the user authors a card or preference.
    QJsonObject seasonal;
    void remapReferences(const QList<int> &source){
        matrix.remap(source);
        auto scope=seasonal.value("dpmatrix").toObject();
        const auto old=scope["choices"].toObject();
        if(old.isEmpty())return;
        QJsonObject next;
        for(auto it=old.constBegin();it!=old.constEnd();++it){
            const auto key=it.key();
            if(!key.startsWith("team")||key.size()<7||key[5]!='/'||key[4]<'0'||key[4]>'7'){
                next[key]=it.value();continue; // default/… and other non-team preferences
            }
            const int at=source.indexOf(key[4].digitValue());
            if(at>=0)next["team"+QString::number(at)+key.mid(5)]=it.value();
        }
        scope["choices"]=next;
        seasonal["dpmatrix"]=scope;
    }

    explicit Plan(QString id={}):mode(std::move(id)){}
    int limit(const Directory &dir,const QString &id) const {
        if(mode=="TowerTask")return 10;
        if(mode=="MatrixTask")return limits.value(id,dir.baseLimit(id));
        return 1;
    }
    bool useUpper(int tower,int floor,bool split)const{
        return (split||tower==1)&&(upper.at(tower)&(1<<floor));
    }
    QString field(int tower,int floor,bool split) const {
        return towerTeamKey(towerKeys.value(tower),useUpper(tower,floor,split),0);
    }
    int teamCost(int tower,bool first,bool split) const {
        int sum=0;
        for(int f=0;f<4;++f)if(!sidePolicy.legacyFloor(tower,f)&&useUpper(tower,f,split)==first)sum+=cost(tower,f);
        return sum;
    }
    QString floors(int tower,bool first,bool split)const{
        QStringList result;
        for(int f=0;f<4;++f)if(towerRun(tower,f)&&useUpper(tower,f,split)==first)result<<QString::number(f+1);
        return result.join("、");
    }
    // The team index belongs to the saved formation, not its dynamic play order.
    QString circuitName(int team,int round)const{
        if(round>=0&&round<8&&byRound[round])return {};
        return team>=0&&team<8?matrix.names[team]:QString{};
    }
    int circuitPosition(int team,int round)const{
        if(round>=0&&round<8&&byRound[round])return byRound[round];
        return team>=0&&team<8&&byTeam[team]?byTeam[team]:circuit;
    }
    int circuitAt(int ordinal)const{
        return circuitPosition(ordinal,ordinal);
    }
    QString describe()const{
        if(!error.isEmpty())return error;
        auto prefix=cycle.isEmpty()?QString{}:cycle+" · ";
        if(mode=="TowerTask"){
            return prefix+sidePolicy.summary()+(sidePolicy.customMask<0?" · 中塔 1–4 层":"")+" · 三塔逐层配队 · 每人 10 体力";
        }
        if(mode=="WastesTask"){
            if(wastes&&wastes->enabled)return prefix+wastes->summary();
            QStringList items;
            for(int i=0;i<2;++i)items<<(i?QString("下半"):QString("上半"))+
                (tokenSlots[i]?QString(" #%1").arg(tokenSlots[i]):QString{})+" "+
                (tokens[i].isEmpty()?tokenSlots[i]?QString("按序号"):QString("未指定"):tokens[i]);
            return prefix+items.join(" / ")+" · 游戏内手选";
        }
        QStringList items;for(int i=0;i<8;++i){
            const auto name=circuitName(i,i);
            items<<(name.isEmpty()?QString::number(circuitAt(i)):name);
        }
        if(matrix.prepareOnly)prefix+="仅编队 · ";
        if(matrix.maxTeams>0)prefix+=QString("最多 %1 队 · ").arg(matrix.maxTeams);
        return prefix+QString("主副 C 1 次，辅助 2 次 · 特例 %1 人 · 回路 ").arg(limits.size())+items.join(" / ");
    }
    template<class T> static QJsonArray array(const T &a){
        QJsonArray out;for(const auto &v:a)out<<v;return out;
    }
    QString encode() const {
        QJsonObject item{{"v",version},{"mode",mode},{"cycle",cycle}};
        if(!seasonal.isEmpty()&&(mode=="WastesTask"||mode=="MatrixTask"))item["seasonalRefs"]=seasonal;
        if(mode=="TowerTask"){
            if(floorTeams){item["v"]=towerFloorVersion;item["floorTeams"]=array(*floorTeams);}
            else item["upper"]=array(upper);
            item["effects"]=array(effects);
            const auto opt=sidePolicy.encode();if(!opt.isEmpty())item["tower"]=opt;
        }
        if(mode=="WastesTask"){item["tokens"]=array(tokens);item["tokenSlots"]=array(tokenSlots);
            if(wastes)item["wastes"]=wastes->encode();
        }
        if(mode=="MatrixTask"){
            QJsonObject bindings;
            for(auto it=limits.cbegin();it!=limits.cend();++it)bindings[it.key()]=it.value();
            const auto rules=matrix.encode();if(!rules.isEmpty())item["matrix"]=rules;
            item["limits"]=bindings;item["circuit"]=circuit;item["byTeam"]=array(byTeam);item["byRound"]=array(byRound);
        }
        return QString::fromUtf8(QJsonDocument(item).toJson(QJsonDocument::Compact));
    }
    static Plan read(const QString &mode,const QString &raw){
        Plan result(mode);
        if(raw.isEmpty())return result; // an old profile/queue has no overrides
        auto bad=[&](QString msg){Plan rejected(mode);rejected.error=std::move(msg);return rejected;};
        if(!supported(mode)||raw.size()>16384)return bad("副本方案过大或模式异常");
        const auto obj=QJsonDocument::fromJson(raw.toUtf8()).object();
        const bool byFloor=mode=="TowerTask"&&obj["v"].toInt(-1)==towerFloorVersion;
        if(obj["mode"].toString()!=mode||(!byFloor&&obj["v"].toInt()!=version)||
           obj.contains("floorTeams")!=byFloor)return bad("副本方案版本或模式不匹配");
        auto validText=[](const QJsonValue &v,int n){
            return v.isString()&&v.toString().size()<=n&&!v.toString().contains(QRegularExpression("[\\x00-\\x1f]"));
        };
        auto texts=[&](QString key,auto &out) {
            const auto input=obj[key].toArray();if(input.size()!=int(out.size()))return false;
            for(int i=0;i<input.size();++i){if(!validText(input[i],64))return false;out[i]=input[i].toString();}
            return true;
        };
        auto integers=[&](QString key,auto &out,int low,int high) {
            const auto input=obj[key].toArray();if(input.size()!=int(out.size()))return false;
            for(int i=0;i<input.size();++i){int v=input[i].toInt(-1);if(v<low||v>high)return false;out[i]=v;}
            return true;
        };
        if(!validText(obj["cycle"],24))return bad("周期名称无效");
        result.cycle=obj["cycle"].toString().trimmed();
        if(mode=="WastesTask"||mode=="MatrixTask")result.seasonal=obj["seasonalRefs"].toObject();
        if(mode=="TowerTask"){
            if(!result.sidePolicy.read(obj["tower"]))return bad("深塔挑战范围无效：自定义模式至少选一层");
            if(!texts("effects",result.effects))return bad("深塔楼层备注无效");
            if(byFloor){
                const auto teams=obj["floorTeams"].toArray();
                if(teams.size()!=12||obj.contains("upper"))return bad("深塔逐层队伍数量或版本无效");
                auto &bound=result.floorTeams.emplace();
                for(int i=0;i<12;++i){
                    if(!teams[i].isString()||!validCrew(teams[i].toString()))return bad("深塔逐层队伍内容无效");
                    bound[i]=teams[i].toString();
                }
                const bool legacyCopy=result.sidePolicy.replay!=0;
                result.migrateTowerSkip({});
                // Only the discontinued copy-mode conversion retains the old
                // three-layer default. Explicit v2 skipFirst values stay exact.
                if(legacyCopy){
                    result.sidePolicy.lateOnly={true,true};
                    result.sidePolicy.skipThird={true,true};
                }
            }else{
                if(!integers("upper",result.upper,0,15))return bad("旧版深塔层数无效");
                if(qPopulationCount(quint32(result.upper[1]))!=2)return bad("旧版中塔每队必须分配两层，每人消耗 5 × 2");
            }
        }else if(mode=="WastesTask"){
            if(!integers("tokenSlots",result.tokenSlots,0,99)||!texts("tokens",result.tokens))return bad("海墟信物配置无效");
            if(obj.contains("wastes")){
                result.wastes=sea::Stages::read(obj["wastes"]);
                if(!result.wastes)return bad("海墟关卡、队伍或信物库存无效");
                result.wastes->useBaseLineupsAndPriority();
            }
        }else{
            if(!result.matrix.decode(obj.value("matrix")))return bad("矩阵自动编队或回路名称配置无效");
            result.circuit=obj["circuit"].toInt(-1);
            if(result.circuit<1||result.circuit>4||!integers("byTeam",result.byTeam,0,4)||
               !integers("byRound",result.byRound,0,4))return bad("增幅回路编号应为 1–4");
            auto map=obj["limits"].toObject();
            if(!obj["limits"].isObject()||map.size()>256)return bad("矩阵次数配置无效");
            for(auto it=map.constBegin();it!=map.constEnd();++it){
                const int n=it.value().toInt();
                if(!QRegularExpression("^[A-Za-z0-9_]{1,48}$").match(it.key()).hasMatch()||n<1||n>3)
                    return bad("矩阵特例次数应为 1–3");
                result.limits[it.key()]=n;
            }
        }
        return result;
    }
};

// Each reservation key represents a distinct charge (never a slot, frame, or
// retry). Saved and pending members of another team are reserved as a union.
struct Unit {
    QString field,title;
    int row=0,charge=1;
    QStringList people;
    QString key()const{return field=="Team List"?field+"/"+QString::number(row):field;}
};
inline QList<Unit> units(const Plan &plan,const QJsonObject &cfg,int draftRows=0,bool editFloor=false){
    QList<Unit> list;
    if(plan.mode=="TowerTask"){
        const auto split=cfg["Split Tower Teams"].toBool();
        for(int t=0;t<3;++t){
            for(int f=0;f<3;++f){
                if(!plan.sidePolicy.legacyFloor(t,f))continue;
                list<<Unit{floorKey(t,f),towerNames[t]+QString("第 %1 层（跳过）").arg(f+1),
                           0,cost(t,f),members(plan.towerCrew(cfg,t,f))};
            }
            if(plan.floorTeams||editFloor){
                for(int f=0;f<4;++f){
                    if(plan.sidePolicy.legacyFloor(t,f))continue; // counted above for v1 compatibility
                    list<<Unit{floorKey(t,f),towerNames[t]+QString("第 %1 层").arg(f+1),
                               0,cost(t,f),members(plan.towerCrew(cfg,t,f))};
                }
                continue;
            }
            // Compatibility for callers still editing one legacy shared field.
            for(bool first:{true,false}){
                const int charge=plan.teamCost(t,first,split);if(!charge)continue;
                const auto field=towerTeamKey(towerKeys[t],first,0);
                list<<Unit{field,towerNames[t]+(t!=1&&!split?"共用":first?"第一队":"第二队"),0,charge,members(cfg[field].toString())};
            }
        }
    }else if(plan.mode=="WastesTask"){
        for(const QString &key:QStringList{"Upper Half Team","Lower Half Team"})
            list<<Unit{key,key.startsWith("Upper")?"上半":"下半",0,1,members(cfg[key].toString())};
    }else if(plan.mode=="MatrixTask"){
        const auto teams=rows(cfg["Team List"].toString());
        for(int i=0;i<std::max(int(teams.size()),draftRows);++i)
            list<<Unit{"Team List",QString("第 %1 队").arg(i+1),i,1,members(teams.value(i))};
    }
    return list;
}
struct Usage {
    QHash<QString,int> spent;
    QHash<QString,QStringList> owners;
    QString error;
    int activeCost=0;
    QString chargeText(const Plan &plan,const Directory &dir,const QString &id)const{
        const auto total=plan.limit(dir,id),used=spent.value(id);
        if(used+activeCost<=total)return {};
        const auto tags=owners.value(id).join("、");
        if(plan.mode=="WastesTask")return tags+"已用";
        if(plan.mode=="MatrixTask")return tags+QString("已用 · %1/%2").arg(used).arg(total);
        return QString("余 %1 · 需 %2 · %3").arg(qMax(0,total-used)).arg(activeCost).arg(tags);
    }
};
inline Usage account(const Plan &plan,const Directory &dir,const QJsonObject &cfg,
                     const QString &editing={},const QHash<QString,QStringList> &pending={},int draftRows=0){
    Usage out;
    if(!plan.error.isEmpty()){out.error=plan.error;return out;}
    if(plan.mode=="TowerTask"&&plan.sidePolicy.customMask==0){out.error="请至少选择一个挑战楼层";return out;}
    const bool editFloor=plan.mode=="TowerTask"&&(editing.startsWith("Tower Floor/")||
        std::any_of(pending.keyBegin(),pending.keyEnd(),[](const QString &key){return key.startsWith("Tower Floor/");}));
    const auto groups=units(plan,cfg,draftRows,editFloor);
    if(plan.mode=="MatrixTask"&&groups.size()>8){out.error="矩阵最多支持 8 队";return out;}
    auto warn=[&](const QString &s){if(out.error.isEmpty())out.error=s;};
    int center=0;QString firstOver;
    for(const auto &group:groups){
        if(group.key()==editing){out.activeCost=group.charge;continue;}
        if(group.field.startsWith("Resonance ")&&!group.people.isEmpty())++center;
        if(plan.mode=="TowerTask"&&group.key().startsWith("Tower Floor/")&&
           (group.title.contains("跳过")||[&]{
               for(int t:{0,2})for(int f=0;f<plan.sidePolicy.skipCount(t);++f)
                   if(group.key()==floorKey(t,f))return true;
               return false;
           }())){
            // A skipped floor may have been played solo or in a duo.
            if(group.people.isEmpty()||group.people.size()>3)
                warn(group.title+"：请配置跳过层的 1–3 名角色以计算体力");
        }else if(group.people.size()>3)
            warn(group.title+"最多可编入 3 名角色");
        QSet<QString> seen;
        auto add=[&](const QString &name,bool draft){
            if(name.trimmed().isEmpty())return;
            const auto id=dir.canonical(name);
            if(seen.contains(id)){
                if(!draft)warn(group.title+"队内重复："+name);
                return;
            }
            if(id.startsWith('?'))warn(group.title+"角色未识别："+name);
            seen.insert(id);
            out.spent[id]+=group.charge;
            out.owners[id]<<group.title+(draft?" · 草稿":"");
            const auto limit=plan.limit(dir,id);
            if(out.spent[id]>limit&&firstOver.isEmpty())firstOver=id;
        };
        for(auto &name:group.people)add(name,false);
        for(auto &name:pending.value(group.key()))add(name,true);
    }
    if(!firstOver.isEmpty()){
        const auto name=dir.display.value(firstOver,firstOver);
        if(plan.mode=="WastesTask")warn("上下半队角色重复："+name);
        else warn(QString("%1%2超限 %3/%4（%5）").arg(name,plan.mode=="TowerTask"?"体力":"次数")
            .arg(out.spent[firstOver]).arg(plan.limit(dir,firstOver)).arg(out.owners[firstOver].join("、")));
    }
    if(editing.isEmpty()&&plan.mode=="TowerTask"&&center==1)
        warn("中塔只配置了一队，请补齐另一队或将两队都设为沿用当前编队");
    if(plan.mode=="WastesTask"&&plan.wastes&&plan.wastes->enabled&&editing.isEmpty()&&out.error.isEmpty())
        out.error=sea::plan(plan.wastes->lineupsOnly(),dir,cfg).error;
    return out;
}
inline QString preflight(const QString &mode,const Directory &dir,const QJsonObject &cfg){
    if(!supported(mode))return {};
    if(cfg.contains("Battle Start Mode")&&!cfg.value("Battle Start Mode").isString())return "战斗启动方式类型无效";
    const auto choice=cfg.value("Battle Start Mode").toString("recognition");
    if(choice=="off")return "战斗已关闭，请先选择自动战斗或按 F 启动";
    if(choice!="recognition"&&choice!="forced_f"&&choice!="legacy")return "未识别的战斗方式，请重新选择";
    if(cfg.contains(planKey)&&!cfg[planKey].isString())return "副本方案类型无效";
    const auto plan=Plan::read(mode,cfg.value(planKey).toString());
    const auto issue=account(plan,dir,cfg).error;
    if(!issue.isEmpty())return issue;
    // Editing may save only one floor at a time. Launch/queue, in contrast,
    // must not silently consume a previous in-game crew with unknown fatigue.
    if(mode=="TowerTask"&&plan.floorTeams){
        for(int t=0;t<3;++t)for(int f=0;f<4;++f)
            if(plan.towerRun(t,f)&&members(plan.towerCrew(cfg,t,f)).isEmpty())
                return towerNames[t]+QString("第 %1 层：请先选择至少 1 名角色").arg(f+1);
    }
    return {};
}

// Older queues predate both the split editor and the planning panel. Never
// borrow values from a different (possibly newer) live profile.
inline QJsonObject upgradeSnapshot(const QString &mode,QJsonObject saved){
    if(!supported(mode))return saved;
    if(!saved.contains(planKey))saved[planKey]=QString{};
    if(!saved.contains("Battle Start Mode"))
        saved["Battle Start Mode"]=saved.contains("Auto Combat")||saved.contains("Start with F")?"legacy":"recognition";
    if(mode=="TowerTask"&&!saved.contains("Split Tower Teams")){
        saved["Split Tower Teams"]=false;
        for(auto key:towerKeys){
            key=towerTeamKey(key,true,0);if(!saved.contains(key))saved[key]=QString{};
        }
    }
    return saved;
}

// Validate an explicit editor operation against the persisted list, not merely
// the row count. Identical support-only teams may legally appear twice with
// different circuit preferences; their identities cannot be inferred from names.
inline std::optional<QString> editMatrix(const QString &raw,const QString &before,const QString &after,
                                         const QJsonObject &edit){
    if(edit["expected"].toString()!=before||!edit["expected"].isString())return {};
    auto existing=rows(before);const auto next=rows(after);
    const int from=edit["from"].toInt(-1),to=edit["to"].toInt(-1);
    if(existing.size()>8||next.size()>8||from<0||from>=8)return {};
    auto plan=Plan::read("MatrixTask",raw);if(!plan.error.isEmpty())return {};
    auto &bound=plan.byTeam;
    QList<int> source{0,1,2,3,4,5,6,7};
    if(edit["op"]=="remove"){
        if(from>=existing.size())return {};
        existing.removeAt(from);source.removeAt(from);
        for(int i=from;i<7;++i)bound[i]=bound[i+1];
        bound[7]=0;
    }else if(edit["op"]=="move"){
        if(from>=existing.size()||to<0||to>=existing.size())return {};
        existing.move(from,to);source.move(from,to);
        const auto move=bound[from];
        for(int i=from;i!=to;){
            const auto j=i+(to>from?1:-1);bound[i]=bound[j];i=j;
        }
        bound[to]=move;
    }else if(edit["op"]=="edit"){
        if(from>existing.size()||from>=next.size())return {};
        if(from==existing.size()){existing<<next[from];bound[from]=0;source[from]=-1;}
        else existing[from]=next[from];
    }else return {};
    if(existing!=next)return {};
    plan.remapReferences(source);
    return raw.isEmpty()?QString{}:plan.encode();
}

// A matrix team override follows its formation; the round override deliberately
// stays with the ordinal. Do both remapping and the team write in one JSON update.
inline QString remapMatrix(const QString &raw,const QString &before,const QString &after){
    if(raw.isEmpty()||before==after)return raw;
    auto plan=Plan::read("MatrixTask",raw);
    if(!plan.error.isEmpty())return raw; // an unrecognized/newer preference is never rewritten
    const auto old=rows(before),next=rows(after);
    if(old.size()>8||next.size()>8)return raw;
    auto identity=[](const QString &line){
        auto names=members(line);for(auto &name:names)name=normal(name);
        names.sort();return names.join('/');
    };
    QSet<int> taken;
    std::array<int,8> moved{};
    QList<int> mapped(8,-1);
    QList<int> unmatched;
    for(int n=0;n<next.size();++n){
        int source=-1;
        for(int o=0;o<old.size();++o)if(!taken.contains(o)&&identity(old[o])==identity(next[n])){source=o;break;}
        if(source<0)unmatched<<n;
        else {taken.insert(source);moved[n]=plan.byTeam[source];mapped[n]=source;}
    }
    // Editing one lineup in place must not discard its preference.
    if(old.size()==next.size())for(int n:unmatched)if(!taken.contains(n)){moved[n]=plan.byTeam[n];mapped[n]=n;}
    plan.remapReferences(mapped);
    plan.byTeam=moved;return plan.encode();
}
} // namespace okww::runtime::raid
