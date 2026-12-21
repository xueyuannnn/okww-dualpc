#pragma once
#include "runtime/seasonal_intel.hpp"
#include "seasonal_buff_catalog.hpp"
#include <QCryptographicHash>

namespace okww::seasonal::recommend {
namespace intel=runtime::raid::intel;
struct Advice {
    std::array<int,6> score{};
    QSet<int> high, raised, lowered, damage;
    QStringList tags, effects, options;
    bool full=false;
    int rank(int element)const{
        if(element<0||element>=6)return -300;
        return score[element];
    }
    QStringList preferred()const{
        if(!full && raised.isEmpty() && lowered.isEmpty() && damage.isEmpty())return {};
        int best=-10000;
        QStringList result;
        for(int i=0;i<6;++i){
            if(high.contains(i)||raised.contains(i))continue;
            if(score[i]>best){best=score[i];result.clear();}
            if(score[i]==best)result<<intel::elements[i];
        }
        return result;
    }
};
inline QString plain(QString s){
    if(s.size()>1800)return {};
    s.remove(QRegularExpression("<[^<>]{1,256}>"));
    s.replace("&nbsp;"," ").replace("&amp;","&").replace("&#37;","%");
    return intel::clean(s.simplified(),280);
}
inline Advice build(const intel::Data &data,const QString &key,const QStringList &additional={}){
    Advice a;
    a.full=data.confirmedHigh(key).has_value();a.high=data.high(key);
    a.effects=data.floorBuffs(key);
    for(const auto &line:additional)if(!line.isEmpty()&&!a.effects.contains(line))a.effects<<line;
    const auto tag=[&](const QString &s){if(!a.tags.contains(s))a.tags<<s;};
    for(const auto &effect:a.effects){
        for(auto sentence:effect.split(QRegularExpression("[。；;！!]"),Qt::SkipEmptyParts)){
            sentence.remove(QRegularExpression("\\s+"));
            if(sentence.contains("协奏能量")&&sentence.contains("回复至100%"))tag("变奏起手");
            if(sentence.contains("共鸣能量")&&sentence.contains("回复至100%"))tag("解放起手");
            const bool positive=sentence.contains(QRegularExpression("提升|提高|增加|加成|加深"));
            const bool conditional=sentence.contains(QRegularExpression("异常效应|同奏|变奏|附加|施放|护盾|处于|响应|谐度|震谐|持续"));
            if(positive){
                if(sentence.contains("虚湮效应"))tag("虚湮");
                if(sentence.contains("霜渐效应"))tag("霜渐");
                if(sentence.contains("电磁效应"))tag("电磁");
                if(sentence.contains("异常效应")&&!sentence.contains("抗性提升"))tag("异常效应");
                if(sentence.contains(QRegularExpression("谐度|集谐|震谐")))tag("谐度破坏");
                if(sentence.contains("同奏"))tag("同奏");
                if(sentence.contains("护盾"))tag("护盾");
                if(sentence.contains("声骸技能"))tag("声骸技能");
                if(sentence.contains(QRegularExpression("普攻|普通攻击")))tag("普攻");
                if(sentence.contains("重击"))tag("重击");
                if(sentence.contains("共鸣解放"))tag("共鸣解放");
                if(sentence.contains("共鸣技能")&&!sentence.contains("共鸣解放"))tag("共鸣技能");
            }
            // Split resistance clauses independently. Do not treat elemental
            // enemy resistance as the player's damage bonus, or a named status as generic elemental damage.
            for(const auto &clause:sentence.split(QRegularExpression("[，,]"),Qt::SkipEmptyParts)){
                const auto down=QRegularExpression("抗性(?:降低|下降|减少)([0-9]{1,3})%").match(clause);
                const auto up=QRegularExpression("抗性(?:提升|提高|增加)([0-9]{1,3})%").match(clause);
                for(int i=0;i<6;++i){
                    const auto e=intel::elements[i];
                    if(clause.contains(e+"抗性")){
                        if(down.hasMatch()){a.lowered.insert(i);a.score[i]+=qMin(35,down.captured(1).toInt());}
                        if(up.hasMatch()){a.raised.insert(i);a.score[i]-=qMin(80,up.captured(1).toInt()+24);}
                    }
                    const auto hit=QRegularExpression(e+"(?:属性)?(?:最终)?伤害(?:加成|最终)?(?:提升|提高|增加|加深)([0-9]{1,3})%").match(clause);
                    if(hit.hasMatch()){
                        a.damage.insert(i);a.score[i]+=qMin(conditional?20:55,hit.captured(1).toInt());
                    }
                }
            }
        }
    }
    for(const int i:a.high)a.score[i]-=120; // do not assume an unknown base resistance crosses the threshold
    return a;
}
inline bool current(const Catalog &c,QDateTime now=QDateTime::currentDateTimeUtc()){
    const auto status=classify(c,{c.checkedAt,false},now);
    return status==State::NetworkReference||status==State::CachedReference;
}
inline QString revision(const Card &b){
    const QJsonArray fields{b.key,b.name,b.effect,b.describedMaxUses,b.quality};
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(fields).toJson(QJsonDocument::Compact),
           QCryptographicHash::Sha256).toHex());
}
inline QStringList matrixEffects(const Catalog &c,const QJsonObject &seasonal,bool stable,int team,QStringList &options,const QString &configuredName={}){
    if(!current(c)||c.mode!="dpmatrix")return {};
    const auto protocol=stable?"稳态协议":"奇点扩张";
    for(const auto &p:c.protocols){
        if(p.name!=protocol)continue;
        const auto all=seasonal["dpmatrix"].toObject()["choices"].toObject();
        const auto suffix="/"+QString::number(p.id);
        auto refs=all["team"+QString::number(team)+suffix].toArray();
        if(refs.isEmpty())refs=all["default"+suffix].toArray();
        QStringList effects;
        for(const auto &card:p.cards){
            const auto effect=plain(card.effect);
            if(effect.isEmpty())continue;
            bool chosen=!configuredName.isEmpty()&&card.name==configuredName;
            for(const auto &v:refs){
                const auto entry=v.toObject();
                if(configuredName.isEmpty())chosen|=entry["key"].toString()==card.key&&entry["revision"].toString()==revision(card);
            }
            if(chosen)effects<<effect;
            else options<<card.name+"："+effect;
        }
        return effects;
    }
    return {};
}
}
