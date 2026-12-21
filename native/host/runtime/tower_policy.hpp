#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <array>

namespace okww::runtime::raid {
// Skip changes execution only: an assigned skipped floor still reserves stamina.
// Legacy replay/prior-crew fields are accepted only for migration.
struct TowerPolicy {
    enum class Action { Challenge, Excluded };
    static inline constexpr std::array<int,3> runOrder{0,2,1};
    int replay=0; // 0, 2 or 3; both side towers, never the middle tower
    std::array<bool,2> lateOnly{}; // left/right: skip 1 and 2
    std::array<bool,2> skipThird{}; // also skip 3, preserved when opening older plans
    std::array<QString,6> previous{}; // left 1..3, right 1..3
    int customMask=-1; // -1 = existing preset; 12 bits: left, middle, right
    static constexpr int allFloors=(1<<12)-1;
    static constexpr int floorBit(int tower,int floor){return 1<<(tower*4+floor);}
    bool replayCleared=false; // legacy queues skip floors with all three marks

    static int previousIndex(int tower,int floor){return (tower==2?3:0)+floor;}
    int skipCount(int tower)const{
        if(tower!=0&&tower!=2)return 0;
        return qMax(replay,skipThird[tower/2]?3:lateOnly[tower/2]?2:0);
    }
    bool legacyFloor(int tower,int floor)const{
        return (tower==0||tower==2)&&floor>=0&&floor<replay;
    }
    Action action(int tower,int floor)const{
        if(tower<0||tower>2||floor<0||floor>=4)return Action::Excluded;
        if(customMask>=0)return (customMask&floorBit(tower,floor))?Action::Challenge:Action::Excluded;
        return floor<skipCount(tower)?Action::Excluded:Action::Challenge;
    }
    // A filled star row corroborates a claim, but does not identify the crew.
    // Never silently treat missing evidence or a wrong tower as "already done".
    enum class Settlement { None, Success, Failure };
    static Settlement settlement(QString title) {
        title.remove(QRegularExpression("\\s+"));
        if(title=="挑战成功"||title=="挑戰成功"||title=="通关"||title=="通關")
            return Settlement::Success;
        if(title=="挑战失败"||title=="挑戰失敗"||title=="时间耗尽"||title=="時間耗盡")
            return Settlement::Failure;
        return Settlement::None;
    }
    static bool canRetry(Settlement result, int attempt, int maximum,
                         bool returnVisible, bool retryVisible) {
        return result==Settlement::Failure&&attempt>=0&&attempt<maximum&&returnVisible&&retryVisible;
    }
    enum class Decision { Fight, Skip, Stop };
    Decision decision(int tower,int floor,bool titleConfirmed,int marks)const{
        if(!titleConfirmed||tower<0||tower>2||floor<0||floor>3||marks<0||marks>3)
            return Decision::Stop;
        switch(action(tower,floor)){
        case Action::Excluded:return Decision::Skip;
        case Action::Challenge:return marks==3&&!replayCleared?Decision::Skip:Decision::Fight;
        }
        return Decision::Stop;
    }
    static int titleTower(QString title){
        title.remove(QRegularExpression("\\s+"));
        title.replace("殘響","残响");
        const QStringList names{"残响之塔","深境之塔","回音之塔"};
        int matched=-1;
        for(int i=0;i<3;++i)if(title.contains(names[i])){
            if(matched>=0)return -1; // a tower map, not one floor list
            matched=i;
        }
        return matched;
    }
    QString scope(int tower)const{
        QStringList out;
        for(int f=0;f<4;++f)if(action(tower,f)==Action::Challenge)out<<QString::number(f+1);
        return out.join("、");
    }
    QString summary()const{
        if(customMask>=0){
            const auto picked=[&](int t){const auto a=scope(t);return a.isEmpty()?QString("不打"):a+"层";};
            return QString("自定义 · 左塔 %1 · 右塔 %2 · 中塔 %3 · %4").arg(
                picked(0),picked(2),picked(1),replayCleared?"满星重打":"跳过满星");
        }
        return QString("左塔打 %1 层 · 右塔打 %2 层 · %3").arg(scope(0),scope(2),replayCleared?"满星重打":"跳过满星");
    }
    QJsonObject encode()const{
        if(customMask>=0)return {{"customMask",customMask},{"replayCleared",replayCleared}};
        if(!replay){
            if(!skipCount(0)&&!skipCount(2)&&!replayCleared)return {};
            return {{"skipFirst",QJsonArray{skipCount(0),skipCount(2)}},{"replayCleared",replayCleared}};
        }
        QJsonArray crews;
        for(const auto &s:previous)crews<<s;
        return {{"replay",replay},{"lateOnly",QJsonArray{lateOnly[0],lateOnly[1]}},
                {"previous",crews},{"replayCleared",replayCleared}};
    }
    bool read(const QJsonValue &item){
        if(item.isUndefined()){*this=TowerPolicy{};return true;}
        const auto o=item.toObject();
        if(o.contains("customMask")){
            const int mask=o["customMask"].toInt(-1);
            if(o.size()!=2||mask<1||mask>allFloors||!o["replayCleared"].isBool())return false;
            TowerPolicy p;p.customMask=mask;p.replayCleared=o["replayCleared"].toBool();
            *this=p;return true;
        }
        if(o.contains("skipFirst")){
            auto skip=o["skipFirst"].toArray();
            if(o.size()!=2||skip.size()!=2||!o["replayCleared"].isBool())return false;
            TowerPolicy result;result.replayCleared=o["replayCleared"].toBool();
            for(int i=0;i<2;++i){
                const int n=skip[i].toInt(-1);if(n!=0&&n!=2&&n!=3)return false;
                result.lateOnly[i]=n>=2;result.skipThird[i]=n==3;
            }
            *this=std::move(result);return true;
        }
        const int copy=o["replay"].toInt(-1);
        const auto late=o["lateOnly"].toArray(),crews=o["previous"].toArray();
        if(!item.isObject()||o.size()!=4||(copy!=0&&copy!=2&&copy!=3)||
           late.size()!=2||!late[0].isBool()||!late[1].isBool()||
           !o["replayCleared"].isBool()||crews.size()!=6)return false;
        static const QRegularExpression controls("[\\x00-\\x1f\\x7f]");
        TowerPolicy result;
        result.replay=copy;
        result.lateOnly={late[0].toBool(),late[1].toBool()};
        result.replayCleared=o["replayCleared"].toBool();
        for(int n=0;n<6;++n){
            const auto text=crews[n].toString();
            if(!crews[n].isString()||text.size()>160||text.contains(controls))return false;
            result.previous[n]=text;
        }
        *this=std::move(result);return true;
    }
};
} // namespace okww::runtime::raid
