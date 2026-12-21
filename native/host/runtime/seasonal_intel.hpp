#pragma once
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <array>
#include <optional>

namespace okww::runtime::raid::intel {
inline const QStringList elements{"衍射","导电","热熔","冷凝","气动","湮灭"};
inline constexpr std::array<int,6> apiOrder{5,3,2,1,4,6};
inline constexpr int fileLimit=384*1024;
inline QString clean(QString text,int limit=64){
    if(text.size()>limit||text.contains(QRegularExpression("[<>\\x00-\\x1f]")))return {};
    return text.simplified();
}
struct Enemy {
    int id=0;
    QString name;
    QSet<int> resisted;
    bool known=false;
};
struct Data {
    int cycle=0;
    QDate start,end;
    QDateTime checked,expires;
    QHash<QString,QList<Enemy>> rows;
    QHash<QString,QStringList> buffs;
    QStringList floorBuffs(const QString &key)const{return active()?buffs.value(key):QStringList{};}
    bool active(QDateTime now=QDateTime::currentDateTimeUtc())const{
        const auto date=now.toOffsetFromUtc(28800).date();
        return cycle>0&&checked.isValid()&&checked<=now.addSecs(300)&&
            (expires.isValid()?now<expires:(start.isValid()&&end.isValid()&&date>start&&date<end));
    }
    QList<Enemy> enemies(const QString &key)const{return active()?rows.value(key):QList<Enemy>{};}
    QSet<int> high(const QString &key)const{
        QSet<int> set;for(const auto &m:enemies(key))if(m.known)set.unite(m.resisted);return set;
    }
    // A partially resolved current encounter may still prove a positive high
    // resistance. It must never imply that the remaining elements are safe.
    std::optional<QSet<int>> fallbackHigh(const QString &key)const{
        if(const auto complete=confirmedHigh(key))return complete;
        auto positives=high(key);
        if(positives.isEmpty())return {};
        return positives;
    }
    std::optional<QSet<int>> confirmedHigh(const QString &key)const{
        const auto list=enemies(key);
        if(list.isEmpty()||std::any_of(list.begin(),list.end(),[](const auto &m){return !m.known;}))return {};
        QSet<int> high;for(const auto &m:list)high.unite(m.resisted);
        return high;
    }
};
inline QString key(int a,int b){return QString("%1/%2").arg(a).arg(b);}
inline QString path(const QString &dir,const QString &mode){
    if(dir.isEmpty()||!QDir::isAbsolutePath(dir)||(mode!="toa"&&mode!="whiwa"&&mode!="dpmatrix"))return {};
    return QDir(dir).filePath("cache/seasonal/encore-zh-Hans-Live-v1/"+mode+"-encounters.json");
}
inline QByteArray encode(const Data &data){
    QJsonObject rows;
    for(auto i=data.rows.cbegin();i!=data.rows.cend();++i){
        QJsonArray items;
        for(const auto &m:i.value()){
            QJsonArray r;for(int element=0;element<6;++element)if(m.resisted.contains(element))r<<element;
            items<<QJsonObject{{"id",m.id},{"name",m.name},{"known",m.known},{"high",r}};
        }
        rows[i.key()]=items;
    }
    QJsonObject buffs;
    for(auto i=data.buffs.cbegin();i!=data.buffs.cend();++i)buffs[i.key()]=QJsonArray::fromStringList(i.value());
    return QJsonDocument(QJsonObject{{"version",1},{"cycle",data.cycle},{"start",data.start.toString(Qt::ISODate)},
       {"end",data.end.toString(Qt::ISODate)},{"checked",data.checked.toUTC().toString(Qt::ISODateWithMs)},
       {"expires",data.expires.toUTC().toString(Qt::ISODateWithMs)},{"rows",rows},{"buffs",buffs}}).toJson(QJsonDocument::Compact);
}
inline Data read(const QString &dir,const QString &mode){
    QFile f(path(dir,mode));
    if(QFileInfo(f).isSymLink()||!f.open(QIODevice::ReadOnly)||f.size()>fileLimit)return {};
    const auto o=QJsonDocument::fromJson(f.read(fileLimit+1)).object();
    if(o["version"].toInt()!=1)return {};
    Data next;next.cycle=o["cycle"].toInt();
    next.start=QDate::fromString(o["start"].toString(),Qt::ISODate);
    next.end=QDate::fromString(o["end"].toString(),Qt::ISODate);
    next.checked=QDateTime::fromString(o["checked"].toString(),Qt::ISODateWithMs);
    next.expires=QDateTime::fromString(o["expires"].toString(),Qt::ISODateWithMs);
    const auto rows=o["rows"].toObject();
    if(!next.active()||rows.size()>128)return {};
    for(auto it=rows.begin();it!=rows.end();++it){
        if(!QRegularExpression("^[1-9][0-9]{0,2}/[1-9][0-9]{0,2}$").match(it.key()).hasMatch()||!it.value().isArray())return {};
        const auto items=it.value().toArray();if(items.size()>48)return {};
        auto &enemies=next.rows[it.key()];
        for(const auto &v:items){
            const auto m=v.toObject();
            Enemy e{m["id"].toInt(),clean(m["name"].toString()),{},m["known"].toBool()};
            if(e.id<=0||e.name.isEmpty()||!m["high"].isArray()||!m["known"].isBool())return {};
            for(const auto &x:m["high"].toArray()){
                const int id=x.toInt(-1);if(id<0||id>5||e.resisted.contains(id))return {};e.resisted.insert(id);
            }
            if(!e.known&&!e.resisted.isEmpty())return {};
            enemies<<e;
        }
    }
    const auto buffs=o["buffs"].toObject();
    for(auto i=buffs.begin();i!=buffs.end();++i){
        if(!next.rows.contains(i.key())||!i.value().isArray())continue;
        const auto entries=i.value().toArray();
        if(entries.size()>24)continue;
        auto &out=next.buffs[i.key()];
        for(const auto &entry:entries){
            const auto line=clean(entry.toString(),280);
            if(!line.isEmpty()&&!out.contains(line))out<<line;
        }
    }
    return next;
}
inline std::optional<QSet<int>> readResist(const QJsonObject &properties,double divisor){
    std::array<double,6> p{};QSet<int> out;
    for(int i=0;i<6;++i){
        auto v=properties.value(QString("DamageResistanceElement%1").arg(apiOrder[i]));
        if(!v.isDouble())return {};
        p[i]=v.toDouble()/divisor;if(p[i]<-150||p[i]>150)return {};
    }
    for(int i=0;i<6;++i)if(p[i]>=35)out.insert(i);
    return out;
}
inline Enemy enemy(const QJsonObject &o,bool matrix=false){
    Enemy e;
    e.name=clean(o[matrix?"Name":"name"].toString());
    e.id=o[matrix?"MonsterId":"id"].toInt();
    QJsonObject values;
    for(const auto &v:o["whiteGreenProps"].toArray()){
        const auto a=v.toObject();const auto k=a["key"].toString();
        if(!k.startsWith("DamageResistanceElement"))continue;
        if(values.contains(k)||!a["isPercent"].toBool())return e;
        values[k]=a["value"];
    }
    const auto stat=readResist(values,1.);
    if(stat){e.known=true;e.resisted=*stat;}
    if(matrix){
        for(const auto &v:o["Tags"].toArray()){
            const auto tag=v.toObject();const auto label=tag["Name"].toString();
            for(int i=0;i<6;++i)if(tag["Id"].toInt()==apiOrder[i]&&label==elements[i]+"抗性"){
                e.known=true;e.resisted.insert(i);
            }
        }
    }
    return e;
}
inline void enrich(Data &data,int id,const QJsonObject &detail){
    if(detail["Id"].toInt()!=id)return;
    QJsonObject numbers;const auto stats=detail["Properties"].toObject();
    for(auto it=stats.begin();it!=stats.end();++it)if(it.key().startsWith("DamageResistanceElement"))
        numbers[it.key()]=it.value().toObject()["Value"];
    const auto parsed=readResist(numbers,100.);
    if(!parsed)return;
    const auto name=clean(detail["Name"].toString());
    for(auto &list:data.rows)for(auto &e:list)if(e.id==id&&!e.known&&name==e.name){
        e.known=true;e.resisted=*parsed;
    }
}
inline void append(QList<Enemy> &row,Enemy e){
    if(e.id<=0||e.name.isEmpty()||row.size()>=48)return;
    for(const auto &old:row)if(old.id==e.id)return;
    row<<std::move(e);
}
inline QList<int> lookup(const Data &data){
    QStringList keys=data.rows.keys();
    std::sort(keys.begin(),keys.end(),[](const auto &a,const auto &b){return a.section('/',0,0).toInt()>b.section('/',0,0).toInt();});
    QList<int> ids;
    for(const auto &key:keys)for(const auto &m:data.rows.value(key)){
        if(!m.known&&!ids.contains(m.id))ids<<m.id;
        if(ids.size()==48)return ids;
    }
    return ids;
}
inline QString names(const QSet<int> &set){
    QStringList list;for(int i=0;i<elements.size();++i)if(set.contains(i))list<<elements[i];return list.join("、");
}
inline QString describe(const QList<Enemy> &list){
    QStringList rows;
    for(const auto &m:list)rows<<m.name+(m.known?(m.resisted.isEmpty()?" · 未见高抗":" · 高抗 "+names(m.resisted)):" · 抗性未核实");
    return rows.join("\n");
}
} // namespace okww::runtime::raid::intel
