#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <array>

namespace okww::runtime::raid {

// Only user-authored rules belong to the plan. OCR observations, fatigue,
// completed formations and captures live for one run, never in a preset.
struct MatrixOptions {
    int maxTeams=0, threshold=90;
    bool avoidResist=true, prepareOnly=false, capture=false, useTemplate=true;
    bool fallback=true, autoFill=false;
    QSet<QString> templates;
    std::array<QString,8> names{};

    void remap(const QList<int> &source){
        const auto previous=names;
        names.fill({});
        for(int i=0;i<int(names.size());++i){
            const int from=source.value(i,-1);
            if(from>=0&&from<int(names.size()))names[i]=previous[from];
        }
    }

    QJsonObject encode()const{
        QJsonObject obj;
        if(maxTeams)obj["maxTeams"]=maxTeams;
        if(threshold!=90)obj["threshold"]=threshold;
        if(!avoidResist)obj["avoidResist"]=false;
        if(prepareOnly)obj["prepareOnly"]=true;
        if(capture)obj["capture"]=true;
        if(!useTemplate)obj["useTemplate"]=false;
        if(!fallback)obj["fallback"]=false;
        if(autoFill)obj["autoFill"]=true;
        if(!templates.isEmpty()){
            auto ids=templates.values();std::sort(ids.begin(),ids.end());
            obj["templates"]=QJsonArray::fromStringList(ids);
        }
        QJsonObject bindings;
        for(int i=0;i<8;++i)if(!names[i].isEmpty())bindings[QString::number(i)]=names[i];
        if(!bindings.isEmpty())obj["names"]=bindings;
        return obj;
    }

    bool decode(const QJsonValue &raw){
        if(raw.isUndefined()){*this=MatrixOptions{};return true;}
        if(!raw.isObject())return false;
        const auto obj=raw.toObject();
        MatrixOptions next;
        for(auto it=obj.begin();it!=obj.end();++it){
            const auto key=it.key();
            const auto value=it.value();
            if(key=="maxTeams"||key=="threshold"){
                const int n=value.toInt(-1);
                if(key=="maxTeams"){
                    if(n<0||n>99)return false;
                    next.maxTeams=n;
                }else{
                    if(n<1||n>90)return false;
                    next.threshold=n;
                }
            }else if(key=="names"){
                if(!value.isObject())return false;
                const auto namesObj=value.toObject();
                for(auto name=namesObj.begin();name!=namesObj.end();++name){
                    if(!QRegularExpression("^[0-7]$").match(name.key()).hasMatch())return false;
                    const auto s=name.value().toString();
                    if(s.trimmed().isEmpty()||s.size()>64||s.contains(QRegularExpression("[\\x00-\\x1f\\x7f]")))return false;
                    next.names[name.key().toInt()]=s.trimmed();
                }
            }else if(key=="templates"){
                const auto ids=value.toArray();
                if(!value.isArray()||ids.size()>256)return false;
                for(const auto &v:ids){
                    const auto id=v.toString();
                    if(!QRegularExpression("^[A-Za-z0-9_]{1,48}$").match(id).hasMatch()||next.templates.contains(id))return false;
                    next.templates.insert(id);
                }
            }else{
                if(!value.isBool())return false;
                if(key=="avoidResist")next.avoidResist=value.toBool();
                else if(key=="prepareOnly")next.prepareOnly=value.toBool();
                else if(key=="capture")next.capture=value.toBool();
                else if(key=="useTemplate")next.useTemplate=value.toBool();
                else if(key=="fallback")next.fallback=value.toBool();
                else if(key=="autoFill")next.autoFill=value.toBool();
                else return false; // don't drop unknown/future policy on next save
            }
        }
        *this=std::move(next);
        return true;
    }
};

} // namespace okww::runtime::raid
