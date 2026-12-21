
#pragma once

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <cmath>

namespace okww::runtime {
class AxisTaskTrace {
    QString root_, id_, task_, startDate_, oldKey_, oldText_;
    QJsonArray rows_;
    double began_=0.;
    int dropped_=0;
    static QString directory(const QString &data,bool create){
        if(data.isEmpty())return {};
        const auto root=QFileInfo(data).canonicalFilePath();
        if(root.isEmpty()||root.startsWith("//"))return {};
        for(const QString &part:{QString("logs"),QString("logs/axis_tasks")}){
            const auto path=root+"/"+part;
            if(create&&!QDir().mkpath(path))return {};
            const QFileInfo f(path);
            if(!f.isDir()||f.isSymLink()||f.canonicalFilePath()!=path)return {};
        }
        return root+"/logs/axis_tasks";
    }
    static bool validId(const QString &id){
        static const QRegularExpression name(R"(^task-\d{8}-\d{6}-\d{3}-[0-9a-f]{12}$)");
        return name.match(id).hasMatch();
    }
    static QString redact(QString line){
        line=line.left(250).simplified();
        line.replace(QRegularExpression(R"((?i)\bhttps?://\S+)"),"[链接]");
        line.replace(QRegularExpression(R"((?i)(?:[a-z]:[\\/]|[\\/]{2})\S+)"),"[本地路径]");
        line.replace(QRegularExpression(R"((?i)(?:特征码|UID|账号)\s*[:：]?\s*\d{5,})"),"[账号信息]");
        return line;
    }
    void flush(){
        if(!validId(id_)||root_.isEmpty())return;
        QSaveFile file(root_+"/"+id_+".json");
        if(QFileInfo(file.fileName()).isSymLink()||!file.open(QIODevice::WriteOnly))return;
        const auto bytes=QJsonDocument(QJsonObject{{"schema",1},{"id",id_},{"task",task_},
             {"started_at",startDate_},{"dropped",dropped_},{"events",rows_}}).toJson(QJsonDocument::Compact);
        if(file.write(bytes)==bytes.size())file.commit();
    }
  public:
    static constexpr int MaxEvents=480;
    static constexpr qint64 MaxBytes=512*1024;
    static bool enabledTask(const QString &task){
        return task=="TowerTask"||task=="MatrixTask"||task=="WastesTask";
    }
    QString id()const{return id_;}
    double began()const{return began_;}
    void begin(const QString &data,const QString &task,double now){
        *this=AxisTaskTrace{};
        if(!enabledTask(task)||!std::isfinite(now))return;
        root_=directory(data,true);if(root_.isEmpty())return;
        id_="task-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz")+"-"+QUuid::createUuid().toString(QUuid::Id128).left(12);
        task_=task;began_=now;startDate_=QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        record(now,"任务","开始执行",0);
        QDir clips(root_);
        const auto files=clips.entryInfoList({"task-*.json"},QDir::Files|QDir::NoSymLinks,QDir::Name|QDir::Reversed);
        int count=0;
        for(const auto &file:files){
            const auto tag=file.completeBaseName();
            if(!validId(tag))continue;
            if(++count>30&&tag!=id_&&file.canonicalPath()==root_)QFile::remove(file.absoluteFilePath());
        }
    }
    static bool stateKey(const QString &key){
        return QStringList{"逆境深塔","深塔编队","深塔敌人资料","冥歌海墟","终焉矩阵",
          "高难副本","战斗提示","当前阶段"}.contains(key);
    }
    void record(double now,QString key,QString detail,quint64 frame,bool important=false){
        if(id_.isEmpty()||!std::isfinite(now))return;
        key=key.left(32);detail=redact(detail);
        if((key==oldKey_&&detail==oldText_)||detail.isEmpty())return;
        if(rows_.size()>=MaxEvents-1&&!important){++dropped_;return;}
        if(rows_.size()>=MaxEvents)rows_.removeLast();
        rows_<<QJsonObject{{"t",qMax(0.,now-began_)},{"key",key},{"detail",detail},{"frame",QString::number(frame)}};
        oldKey_=key;oldText_=detail;flush();
    }
    static QStringList recent(const QString &data){
        QStringList out;
        const auto dir=directory(data,false);if(dir.isEmpty())return out;
        for(const auto &file:QDir(dir).entryInfoList({"task-*.json"},QDir::Files|QDir::NoSymLinks,QDir::Name|QDir::Reversed))
            if(validId(file.completeBaseName())&&file.size()>0&&file.size()<=MaxBytes){
                out<<file.completeBaseName();if(out.size()>=30)break;
            }
        return out;
    }
    static QJsonObject read(const QString &data,const QString &id){
        const auto root=directory(data,false);if(root.isEmpty()||!validId(id))return {};
        const QFileInfo file(root+"/"+id+".json");
        if(!file.isFile()||file.isSymLink()||file.canonicalPath()!=root||file.size()>MaxBytes)return {};
        QFile f(file.filePath());
        if(!f.open(QIODevice::ReadOnly))return {};
        const auto json=QJsonDocument::fromJson(f.read(MaxBytes+1)).object();
        if(json["schema"]!=1||json["id"]!=id||!enabledTask(json["task"].toString()))return {};
        return json;
    }
};
} // namespace okww::runtime

