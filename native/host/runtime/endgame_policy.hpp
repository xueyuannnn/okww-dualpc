#pragma once
#include <QString>
#include <QStringList>
#include <QRegularExpression>
#include <QSet>
#include <optional>
namespace okww::runtime {

// Tower animations pause the in-game countdown. Allow settlement to arrive
// normally without removing the independent wall-clock hang guard.
struct RaidOpeningWindow {
    static constexpr double activeLimit=15., wallLimit=36., observationSlice=3.;
    double begin, previous, active=0.;
    bool confirmed=false, animated=false;
    explicit RaidOpeningWindow(double started):begin(started),previous(started){}
    void observe(double now,bool playingLiberation,bool engaged){
        if(now<previous)return;
        if(!confirmed&&!animated)active+=now-previous;
        previous=now;
        animated=playingLiberation;
        confirmed=confirmed||engaged;
    }
    bool expired(double now)const{return !confirmed&&(active>=activeLimit||now-begin>=wallLimit);}
};
constexpr double endgameStageTimeoutSeconds(bool tower) noexcept {
    return tower ? 480.0 : 360.0;
}

inline QString towerTeamKey(QString sharedKey, bool split, int listRow) {
    if (split && listRow>=0 && listRow<2) sharedKey.replace(" Tower Team"," Tower Upper Team");
    return sharedKey;
}
inline QString duplicateMember(const QList<QStringList> &teams) {
    QSet<QString> selected;
    for (const auto &team:teams) for(const auto &name:team) {
        const auto key=name.trimmed().toCaseFolded();
        if(key.isEmpty()) continue;
        if(selected.contains(key))return name;
        selected.insert(key);
    }
    return {};
}
// Never infer a score from event counts or seconds. Only accept a directly
// labelled result from the game's settlement screen; a missing value is unknown.
inline std::optional<qint64> matrixResultNumber(const QString &text,bool total) {
    const auto key=total ? QStringLiteral("(?:当前总积分|當前總積分|累计总分|累計總分)") :
                           QStringLiteral("(?:队伍得分|隊伍得分)");
    const auto match=QRegularExpression(key+QStringLiteral(R"(\s*[:：]?\s*([0-9](?:[0-9,，]*[0-9])?)(?![0-9.,，]))")).match(text);
    if(!match.hasMatch()) return {};
    QString number=match.captured(1);number.replace(QChar(0xff0c),QChar(','));
    if(number.contains(',') && !QRegularExpression(QStringLiteral(R"(^\d{1,3}(,\d{3})+$)")).match(number).hasMatch())return {};
    bool ok=false;const auto result=number.remove(',').toLongLong(&ok);
    if(!ok || result<0 || result>9999999999LL)return {};
    return result;
}
inline QString selectedBattleMode(const QString &saved,const QString &clicked){
    return saved==clicked?QStringLiteral("off"):clicked;
}
struct EndgameStartPolicy {
    bool startWithF, autoCombat, forceAfterF, recognitionOnly;
};
inline EndgameStartPolicy endgameStartPolicy(const QString &mode, bool legacyF, bool legacyAuto) {
    if(mode=="off")return {false,false,false,false};
    if(mode=="recognition") return {false,true,false,true};
    if(mode=="forced_f") return {true,true,true,false};
    return {legacyF,legacyAuto,false,false};
}
} // namespace okww::runtime
