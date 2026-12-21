#pragma once
#include "matrix_return.hpp"
#include "matrix_start.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace okww::runtime::raid::matrix {

struct PrestartWitness {
    QString accountDigest;
    qint64 total=-1;
    int team=-1;
    bool stable=false;
    qint64 saved=0;
    bool validAt(qint64 now)const{
        static const QRegularExpression hash("^[0-9a-f]{64}$");
        return hash.match(accountDigest).hasMatch()&&team>=1&&team<=64&&total>=0&&
               saved>0&&now>=saved&&now-saved<=6*3600;
    }
    static QString digest(const QString &account){
        return QString::fromLatin1(QCryptographicHash::hash(account.toLatin1(),QCryptographicHash::Sha256).toHex());
    }
    bool agrees(const QString &account,bool mode,qint64 now)const{
        return validAt(now)&&stable==mode&&!account.isEmpty()&&digest(account)==accountDigest;
    }
    static QString path(const QString &root){return root+"/matrix-resume-prestart.json";}
    static void record(const QString &root,const ProgressView &p){
        if(root.isEmpty()||p.partyScore!=0||p.account.isEmpty()||p.total<0||p.team<1||p.team>64)return;
        QSaveFile file(path(root));
        if(!file.open(QIODevice::WriteOnly))return;
        const auto bytes=QJsonDocument(QJsonObject{{"schema",1},{"account_sha256",digest(p.account)},
            {"total",p.total},{"team",p.team},{"stable",p.stable},{"saved",QDateTime::currentSecsSinceEpoch()}}).toJson(QJsonDocument::Compact);
        if(file.write(bytes)==bytes.size())file.commit();
    }
    static std::optional<PrestartWitness> read(const QString &root,qint64 now){
        if(root.isEmpty())return {};
        QFile file(path(root));
        if(file.size()>2048||!file.open(QIODevice::ReadOnly))return {};
        const auto data=QJsonDocument::fromJson(file.read(2049)).object();
        if(data["schema"]!=1||!data["stable"].isBool())return {};
        PrestartWitness p{data["account_sha256"].toString(),data["total"].toInteger(-1),
                         data["team"].toInt(-1),data["stable"].toBool(),data["saved"].toInteger()};
        return p.validAt(now)?std::optional<PrestartWitness>{p}:std::nullopt;
    }
};

inline bool resumeArenaShell(const sea::Screen &screen){
    if(!startScreenSafe(screen)||!sea::rayKeyObjective(screen)||sea::lowerPortalGoal(screen)||
       sea::has(screen,"上半")||sea::has(screen,"下半")||sea::has(screen,"无尽湍渊"))return false;
    const auto inBand=[](const sea::Word &w){return w.x()<.27&&w.y()>.255&&w.y()<.41;};
    const auto normalized=[](QString title){
        return title.replace(u'內',u'内').replace(u'時',u'时').replace(u'盡',u'尽').replace(u'敵',u'敌');
    };
    if(sea::unique(screen,[&](const sea::Word &w){
        return inBand(w)&&normalized(w.text)=="在时限内尽可能击败敌人";
    }))return true;
    // Capture OCR may split this exact objective into two neighboring boxes.
    const auto left=sea::unique(screen,[&](const sea::Word &w){
        return inBand(w)&&w.x()<.12&&normalized(w.text)=="在时限内尽可";
    });
    const auto right=sea::unique(screen,[&](const sea::Word &w){
        return left&&inBand(w)&&w.x()>left->x()&&w.x()-left->x()<.12&&
            std::abs(w.y()-left->y())<.018&&normalized(w.text)=="能击败敌人";
    });
    return right.has_value();
}
inline bool dailyPrestartEscapeCue(const sea::Screen &screen){
    // The two Matrix-specific objectives are positive evidence even before
    // the character HUD is visible. This authorizes ESC, never a click.
    return resumeArenaShell(screen)&&!exitflow::raidRetryPrompt(screen)&&
        !exitflow::at(screen,.18,.24,.40,.40,"^(提示|退出确认|退出確認|确认离开|確認離開)$");
}
inline QString resumeArenaAccount(const sea::Screen &screen){
    QStringList footer;
    for(const auto &w:screen)if(w.x()>=.84&&w.y()>=.964&&w.y()<1.&&
        w.text.contains(QRegularExpression("^(?:UID|特征码|特徵碼)")))footer<<w.text;
    return isolatedMatrixAccount(footer);
}
}
