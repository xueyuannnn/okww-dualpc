#pragma once
#include "wastes_read.hpp"
#include "matrix_return.hpp"
#include <QStringList>

namespace okww::runtime::raid::exitflow {
using sea::Screen;
using sea::Word;
enum class State { Unknown, Guide, Unsafe, WorldConfirm, TowerRecord,
                   TowerResult, TowerFloor, TowerOverview, TowerRegions,
                   MatrixScore, MatrixTeam, MatrixProgress, MatrixSeason,
                   SeaRecap, SeaUnlock, SeaMap, SeaDetail, SeaSelector, GameMenu, GameSettings, WorldMap };
struct Step {
    State state=State::Unknown;
    std::optional<QPointF> click{};
    bool escape=false;
};
inline QString text(QString s){
    s=s.normalized(QString::NormalizationForm_KC);
    s.remove(QRegularExpression("\\s+"));
    return s;
}
inline std::optional<Word> at(const Screen &s,double l,double t,double r,double b,const char *pattern){
    const QRegularExpression re(QString::fromUtf8(pattern));
    return sea::unique(s,[&](const Word &w){
        return w.x()>=l&&w.x()<=r&&w.y()>=t&&w.y()<=b&&re.match(text(w.text)).hasMatch();
    });
}
inline std::optional<QPointF> towerKeep(const Screen &s,int tower,int floor){
    if(tower<0||tower>2||floor<0||floor>3||
       !at(s,.14,.13,.40,.26,"^确认纪[录錄]$|^確認紀[录錄]$")||
       !at(s,.15,.32,.43,.47,"^原纪[录錄]$|^原紀[录錄]$")||
       !at(s,.48,.32,.71,.47,"^新纪[录錄]$|^新紀[录錄]$")||
       !at(s,.60,.67,.76,.78,"^(确认|確認)$"))return {};
    const auto line=at(s,.25,.23,.83,.34,"^是否覆盖.*挑战成绩[?？]?$|^是否覆蓋.*挑戰成績[?？]?$");
    const auto cancel=at(s,.24,.67,.39,.78,"^取消$");
    if(!line||!cancel)return {};
    const QString digits="一二三四";
    const auto prompt=text(line->text);
    const QRegularExpression expected(
        QString("(?:深境区|深境區)[·•—-]?(?:%1)[·•—-]?第(?:%2|%3)[层層]")
        .arg(QStringList{"残响之塔|殘響之塔","深境之塔","回音之塔"}.at(tower))
        .arg(floor+1).arg(digits.at(floor)));
    if(!expected.match(prompt).hasMatch())return {};
    return cancel->at;
}
inline matrix::ProtocolHeader matrixExitHeader(const Screen &s){
    struct Line{QString text;QPointF pos;QPointF center()const{return pos;}};
    QList<Line> lines;
    for(const auto &w:s) lines<<Line{w.text,w.at};
    return matrix::readProtocolHeader(lines,1.,1.);
}
inline bool matrixTeamShell(const Screen &s){
    return at(s,.02,.02,.25,.11,"^(终焉矩阵|終焉矩陣)$")&&
           at(s,.03,.31,.27,.43,"^(当前队伍得分|當前隊伍得分)$")&&
           at(s,.44,.56,.58,.64,"^(角色编队|角色編隊)$")&&
           at(s,.70,.86,.99,.95,"^(?:⚡?1)?前往$");
}
inline bool isGameMenu(State s) {
    return s == State::GameMenu || s == State::GameSettings;
}
inline State safeGameMenu(const Screen &s) {
    const auto sees=[&](double l,double t,double r,double b,const char *pattern){
        const QRegularExpression re(QString::fromUtf8(pattern));
        return std::any_of(s.cbegin(),s.cend(),[&](const Word &w){
            return w.x()>=l&&w.x()<=r&&w.y()>=t&&w.y()<=b&&re.match(text(w.text)).hasMatch();
        });
    };
    // Don't treat an actual confirmation or the remote-control client's
    // toolbar as a game menu. In particular, never close a challenge prompt.
    if(sea::destructivePrompt(s) ||
       sees(0.,0.,1.,.55,"^.{0,2}(?:被控端声音|控制中心|远程控制|显示屏[0-9]+).*$") ||
       (sees(.21,.37,.80,.82,"^取消$")&&sees(.24,.37,.82,.82,"^(?:确认|確認|确定|確定)$")))
        return State::Unknown;
    const bool commerce=sees(.39,.18,.87,.41,"^(?:活动|活動|商城|先约电台|先約電台)$");
    const int team=int(sees(.39,.40,.91,.68,"^共鸣者$|^共鳴者$"))+
        int(sees(.39,.40,.91,.68,"^编队$|^編隊$"))+
        int(sees(.39,.40,.91,.68,"^数据坞$|^數據塢$"))+
        int(sees(.39,.40,.96,.68,"^飞讯$|^飛訊$"));
    const bool guide=sees(.38,.68,.76,.93,"^索拉指南$");
    if(commerce&&team>=2&&guide) return State::GameMenu;
    // This game's options pages use their own tab title instead of
    // a generic Settings heading. Only accept the observed audio layout:
    // the left-hand rows and their vertical order distinguish it from
    // a desktop/remote client's generic audio page.
    const bool audio=sees(.025,.02,.15,.11,"^(?:声音|聲音)$")&&
        sees(.09,.105,.32,.185,"^音量$")&&
        sees(.09,.17,.37,.28,"^主音量$")&&
        sees(.09,.27,.37,.38,"^(?:语音音量|語音音量)$")&&
        sees(.09,.37,.37,.49,"^(?:音乐音量|音樂音量)$")&&
        sees(.09,.69,.39,.91,"^(?:界面音量|介面音量|后台运行自动静音|後台運行自動靜音|後臺運行自動靜音)$");
    if(audio)return State::GameSettings;
    if(!sees(0.,.01,.34,.17,"^(?:设置|設置|游戏设置|遊戲設置)$"))return State::Unknown;
    const bool systems=sees(0.,.24,.48,.72,"^系统功能$|^系統功能$")&&
        sees(0.,.28,.51,.86,"^(?:日志上传|日誌上傳|兑换码|兌換碼)$")&&
        (sees(0.,.41,.52,.96,"^资源管理$|^資源管理$")||
         sees(0.,.46,.60,.97,"^(?:资源下载|資源下載|资源清理|資源清理)$"));
    if(systems)return State::GameSettings;
    return State::Unknown;
}
inline bool remoteToolbarOrDesktop(const Screen &s){
    return std::any_of(s.cbegin(),s.cend(),[](const Word &w){
        const auto label=text(w.text);
        return (w.y()<.18&&label.contains(QRegularExpression("^(?:显示屏|顯示屏)[0-9]+(?:\\(.*\\))?$")))||
               label=="退出全屏"||label=="退出远控"||
               (w.x()<.14&&w.y()<.47&&(label=="此电脑"||label=="回收站"));
    });
}
inline bool officialLauncherEntry(const Screen &s){
    const auto entry=at(s,.50,.55,.96,.94,"^(?:进入游戏|進入遊戲)$");
    const auto directX=at(s,.50,.60,.98,.98,"^(?:使用DX11启动|使用DX11啟動).*$");
    if(!entry||!directX||directX->y()<=entry->y()||directX->y()-entry->y()>.12||
       std::abs(directX->x()-entry->x())>.13)return false;
    return at(s,.07,.05,.41,.36,"^(?:鸣潮|鳴潮)$")&&
           at(s,.48,.04,.91,.38,"^(?:充值中心|儲值中心)$");
}
inline bool gameLoginEntry(const Screen &s){
    if(officialLauncherEntry(s))return true;
    if(remoteToolbarOrDesktop(s))return false;
    return at(s,.34,.78,.66,.99,"^(?:点击连接|點擊連接|ClicktoConnect)$").has_value()||
           at(s,.53,.53,.97,.98,"^(?:开始游戏|開始遊戲|进入游戏|進入遊戲|EnterGame)$").has_value();
}
inline bool overworldMap(const Screen &s){
    if(remoteToolbarOrDesktop(s)||sea::destructivePrompt(s)||sea::isMap(s)||
       sea::isSelector(s)||sea::isDetail(s))return false;
    // Require independent controls on both sides of the exact world-map UI.
    return at(s,.015,.04,.23,.20,"^(?:探索度|探索進度|探索进度)[0-9]{1,3}%$")&&
           at(s,.68,.85,.97,.99,"^(?:切换地图|切換地圖)$");
}
inline bool periodicGuide(const Screen &s){
    return !remoteToolbarOrDesktop(s)&&!sea::destructivePrompt(s)&&
        at(s,.008,.013,.24,.13,"^(?:周期挑战|週期挑戰)$")&&
        (at(s,.08,.12,.37,.50,"^逆境深塔$")||at(s,.08,.12,.37,.50,"^冥歌海墟$")||
         at(s,.08,.12,.37,.50,"^(?:终焉矩阵|終焉矩陣)$"));
}
inline std::optional<QPointF> periodicPortal(const Screen &s,const char *target){
    // More than one row has the same Go label. Take only a button on the
    // corresponding named card, never whichever Go OCR returns first.
    if(remoteToolbarOrDesktop(s)||sea::destructivePrompt(s)||
       !at(s,.008,.013,.24,.13,"^(?:周期挑战|週期挑戰)$"))return {};
    const QRegularExpression wanted(QString::fromUtf8(target));
    static const QRegularExpression zones("^(?:再生海域|禁忌海域|深境区|深境區|稳定区|穩定區|超载区|超載區|稳态协议|穩態協議|奇点扩张|奇點擴張)$");
    static const QRegularExpression go("^(?:⚡?1)?前往$");
    std::optional<QPointF> point;
    for(const auto &button:s){
        if(button.x()<.72||button.x()>.97||button.y()<.18||button.y()>.94||
           !go.match(text(button.text)).hasMatch())continue;
        const Word *anchor=nullptr;
        for(const auto &group:s){
            const auto dy=button.y()-group.y();
            if(group.x()<.36||group.x()>.72||dy<.012||dy>.19||
               !zones.match(text(group.text)).hasMatch())continue;
            if(!anchor||group.y()>anchor->y())anchor=&group;
        }
        if(!anchor||!wanted.match(text(anchor->text)).hasMatch())continue;
        if(point)return {}; // duplicated matches are not clickable
        point=button.at;
    }
    return point;
}
inline Step classify(const Screen &s){
    const auto has=[&](const char *key){return sea::has(s,QString::fromUtf8(key));};
    const auto sees=[&](double l,double t,double r,double b,const char *pattern){
        return at(s,l,t,r,b,pattern).has_value();
    };
    if(remoteToolbarOrDesktop(s))return {State::Unsafe};
    if(overworldMap(s))return {State::WorldMap,{},true};
    if((has("覆盖")||has("覆蓋"))&&sees(.14,.13,.40,.26,"^确认纪录$|^確認紀錄$"))
        return {State::TowerRecord};
    if(sea::destructivePrompt(s)||has("消耗星声")||has("消耗星聲"))return {State::Unsafe};
    const bool titled=sees(.18,.24,.38,.39,"^(退出确认|退出確認|提示)$");
    const auto world=at(s,.33,.40,.67,.55,
        "^(?:是否确认返回大世界|是否確認返回大世界|是否[离離][开開]逆境深塔[,，]返回大世界)[?？]?$");
    if(world){
        auto cancel=at(s,.26,.57,.40,.68,"^取消$");
        auto confirm=at(s,.60,.57,.74,.68,"^(确认|確認)$");
        if(titled&&cancel&&confirm)return {State::WorldConfirm,confirm->at};
        return {State::Unsafe};
    }
    if(sees(0.,0.,.35,.105,"^(?:(?:索拉指南)[·•—-]?)?(周期挑战|週期挑戰|索拉指南|活跃行迹|活躍行跡|素材获取|素材獲取|每周挑战|每週挑戰)$"))
        return {State::Guide};
    const auto matrixHeader=matrixExitHeader(s);
    const bool protocol=matrixHeader.mode==matrix::ProtocolSeen::Singularity||matrixHeader.mode==matrix::ProtocolSeen::Stable;
    if(matrixTeamShell(s)&&!protocol)return {State::Unsafe};
    if(matrixHeader.title&&protocol){
        if(sees(.025,.18,.21,.29,"^(队伍得分|隊伍得分)$")&&
           sees(.025,.30,.27,.40,"^(当前总积分|當前總積分)$")&&
           sees(.025,.37,.27,.49,"^(挑战进度|挑戰進度)$")){
            const auto back=at(s,.62,.84,.79,.96,"^返回$");
            return back?Step{State::MatrixScore,back->at}:Step{State::Unsafe};
        }
        if(sees(.025,.31,.27,.43,"^(当前队伍得分|當前隊伍得分)$"))return {State::MatrixTeam,{},true};
        if(sees(.025,.42,.42,.62,"^(当前累计积分|當前累計積分)$")&&
           sees(.025,.60,.42,.76,"^(当前进度|當前進度)$"))
            return {State::MatrixProgress,{},true};
    }
    if((has("周期规则")||has("週期規則"))&&(has("稳态协议")||has("穩態協議"))&&
       (has("奇点扩张")||has("奇點擴張")))return {State::MatrixSeason,{},true};
    if((has("周期勋章")||has("週期勳章"))&&(has("阶段奖励")||has("階段獎勵"))&&
       (has("本阶段剩余时间")||has("本階段剩餘時間")||has("当前周期持续到")||has("當前週期持續到")))
        return {State::MatrixSeason,{},true};
    const bool tower=sees(.02,.02,.25,.11,"^逆境深塔$");
    if(tower&&(has("稳定区")||has("穩定區"))&&(has("超载区")||has("超載區"))&&has("回音之塔"))
        return {State::TowerRegions,{},true};
    if(tower&&(has("残响之塔")||has("殘響之塔"))&&has("回音之塔")){
        if(const auto leave=at(s,.10,.83,.30,.97,"^(离开深境区|離開深境區)$"))
            return {State::TowerOverview,leave->at};
    }
    if(sees(.02,.02,.33,.11,"^(?:深境[区區][·•—-]?)?(?:残响之塔|殘響之塔|深境之塔|回音之塔)$")&&
       (has("挑战目标")||has("挑戰目標"))&&(has("挑战开始")||has("挑戰開始")||has("通关上一层挑战后解锁")))
        return {State::TowerFloor,{},true};
    if(sees(.35,.21,.65,.55,"^(挑战失败|挑戰失敗|挑战成功|挑戰成功)$")){
        const auto back=at(s,.10,.66,.73,.98,"^返回深塔$");
        if(back)return {State::TowerResult,back->at};
    }
    if(sea::seasonRecap(s)){
        const auto accept=sea::recapConfirm(s);
        return accept?Step{State::SeaRecap,accept->at}:Step{State::Unsafe};
    }
    if(sea::tokenUnlockOverlay(s)){
        const auto dismiss=sea::tokenUnlockDismiss(s);
        return dismiss?Step{State::SeaUnlock,dismiss->at}:Step{State::Unsafe};
    }
    if(sea::isMap(s))return {State::SeaMap,{},true};
    if(sea::isDetail(s))return {State::SeaDetail,QPointF(.941,.059)};
    if(sea::isSelector(s))return {State::SeaSelector,{},true};
    const auto menu=safeGameMenu(s);
    if(isGameMenu(menu))return {menu,{},true};
    return {};
}
// Matrix startup may resume behind the exact game-owned world-return
// prompt. A second fresh classification must identify the same button.
// Never substitute a nearby confirmation from a score/reset dialog.
inline std::optional<QPointF> verifiedMatrixWorldExit(const Step &first,const Step &second){
    if(first.state!=State::WorldConfirm||second.state!=State::WorldConfirm||
       !first.click||!second.click||qAbs(first.click->x()-second.click->x())>.022||
       qAbs(first.click->y()-second.click->y())>.022)return {};
    return second.click;
}
enum class TowerStartupAction { ConfirmScore, ReturnToTower, KeepPrevious };
struct TowerStartupStep { TowerStartupAction action; QPointF click; };
inline bool towerSettlementShell(const Screen &s) {
    if (!at(s,.35,.21,.65,.52,"^(挑[战戰]成功|挑[战戰][失]?[败敗])$")) return false;
    // Unlike the live arena, the deep tower settlement lists the star goals
    // in the middle of the screen. Do not treat a generic score button as a tower result.
    const QRegularExpression goal(QStringLiteral("^(?:通[关關]挑[战戰]|通[关關]剩[余餘][时時][间間][0-9]{1,3}秒)$"));
    QStringList labels;
    QList<double> rows;
    for (const auto &w : s) {
        if (w.x()<.36||w.x()>.68||w.y()<.38||w.y()>.69) continue;
        const auto label=text(w.text);
        if (!goal.match(label).hasMatch() || labels.contains(label) ||
            std::any_of(rows.cbegin(),rows.cend(),[&](double y){return std::abs(y-w.y())<.015;})) continue;
        rows<<w.y();
        labels<<label;
    }
    return rows.size()>=2;
}
inline std::optional<TowerStartupStep> towerStartupStep(const Screen &s) {
    const auto step=classify(s);
    if (step.state==State::TowerRecord) {
        std::optional<QPointF> cancel;
        for (int tower=0;tower<3;++tower) for (int floor=0;floor<4;++floor) {
            if (const auto verified=towerKeep(s,tower,floor)) {
                if (cancel) return {};
                cancel=verified;
            }
        }
        if (cancel) return TowerStartupStep{TowerStartupAction::KeepPrevious,*cancel};
        return {};
    }
    if (step.state==State::TowerResult && step.click)
        return TowerStartupStep{TowerStartupAction::ReturnToTower,*step.click};
    if (step.state!=State::Unknown || !towerSettlementShell(s) ||
        !at(s,.35,.21,.65,.52,"^挑[战戰]成功$")) return {};
    const auto score=at(s,.30,.68,.70,.94,"^[确確][认認]成[绩績]$");
    if (!score) return {};
    return TowerStartupStep{TowerStartupAction::ConfirmScore,score->at};
}
// A successful in-task return can skip the old tower's floor list.
inline bool towerReturnOverview(const Screen &s){
    return classify(s).state==State::TowerOverview&&
        at(s,.16,.065,.32,.17,"^(残响之塔|殘響之塔)$")&&
        at(s,.43,.065,.57,.17,"^深境之塔$")&&
        at(s,.70,.065,.84,.17,"^回音之塔$");
}
inline bool towerLoadingProgress(const Screen &s){
    return at(s,.87,.93,.985,.985,"^(?:100|[0-9]{1,2})[%％]$").has_value();
}
class TowerListEntry {
    quint64 lastFrame_ = 0;
    int overviewFrames_ = 0;
    int attempts_ = 0;
public:
    bool canOpen(bool overview, quint64 frame) {
        if(frame<=lastFrame_||attempts_>=2)return false;
        lastFrame_=frame;
        if(!overview){overviewFrames_=0;return false;}
        if(++overviewFrames_<2)return false;
        overviewFrames_=0;
        ++attempts_;
        return true;
    }
    int attempts() const { return attempts_; }
};
struct TowerArena {
    int tower = -1, floor = -1;
    bool operator==(const TowerArena &) const = default;
};
inline QRect towerTitleCrop(int w,int h) {
    // Cover the HUD wording, but exclude the bright grille just to its right.
    return {qRound(w*.018),qRound(h*.235),qRound(w*.108),qRound(h*.044)};
}
inline std::optional<TowerArena> towerArenaTitle(const Screen &s) {
    if (classify(s).state != State::Unknown) return {};
    const auto title = at(s, 0., .219, .25, .289,
        "^(?:残响之塔|殘響之塔|深境之塔|回音之塔)[·•—-]?第[一二三四1-4][层層][1Il|]{0,6}$");
    QString name;
    if (title) {
        name = text(title->text);
    } else {
        const auto tower = at(s, .012, .219, .16, .289,
            "^(?:残响之塔|殘響之塔|深境之塔|回音之塔)[·•—-]?$");
        const auto floor = at(s, .045, .219, .25, .289,
            "^[·•—-]?第[一二三四1-4][层層][1Il|]{0,6}$");
        if (!tower || !floor || floor->x() <= tower->x() || floor->x()-tower->x() > .09 ||
            std::abs(floor->y()-tower->y()) > .013) return {};
        name = text(tower->text) + text(floor->text);
    }
    const int tower = name.startsWith("深境") ? 1 : name.startsWith("回音") ? 2 : 0;
    // Full-frame OCR can absorb several bright vertical strokes behind
    // the title (right tower captures read 第4层1 or 第4层111). The exact
    // name + floor + 层 structure above must still match.
    while (name.size() >= 3 && QStringLiteral("1Il|").contains(name.back())) name.chop(1);
    const QChar digit = name.at(name.size()-2);
    const int floor = digit.isDigit() ? digit.digitValue()-1 : int(QStringLiteral("一二三四").indexOf(digit));
    if (floor < 0 || floor > 3) return {};
    return TowerArena{tower, floor};
}
inline std::optional<TowerArena> towerArena(const Screen &s) {
    const auto expected = towerArenaTitle(s);
    if (!expected) return {};
    // Some floors have an untimed completion objective in the first row.
    // Treat that as an objective, and fix only a leading OCR glyph in the exact timer phrase.
    const QRegularExpression goal(QStringLiteral("^通[关關]剩[余餘][时時][间間]([1-9TIl][0-9]{0,2})秒$"));
    const QRegularExpression clear(QStringLiteral("^通[关關]挑[战戰]$"));
    QList<int> seen;
    QList<double> rows;
    bool timed = false;
    for (const auto &w : s) {
        if (w.x() < .03 || w.x() > .26 || w.y() < .271 || w.y() > .377) continue;
        const QString label = text(w.text);
        const auto match = goal.match(label);
        int key = -1;
        if (match.hasMatch()) {
            QString value = match.captured(1);
            if (!value[0].isDigit() && value.size() > 1) value[0] = QLatin1Char('1');
            key = value.toInt();
            if (key <= 0) continue;
        } else if (clear.match(label).hasMatch()) key = 0;
        if (key < 0 || seen.contains(key) || std::any_of(rows.cbegin(), rows.cend(),
                [&](double y) { return std::abs(y-w.y()) < .012; })) continue;
        seen << key;
        rows << w.y();
        timed |= key > 0;
    }
    return timed && rows.size() >= 2 ? expected : std::nullopt;
}
inline bool towerStartPrompt(const Screen &s, TowerArena expected) {
    return towerArenaTitle(s) == expected &&
        at(s,.54,.37,.90,.70,"^(?:F[:：]?)?[开開](?:[启啟]|始)挑[战戰]$").has_value();
}
struct TowerPause {
    QPointF back, retry;
};
inline std::optional<TowerPause> towerPause(const Screen &s) {
    if (!at(s,.20,.285,.34,.365,"^(退出确认|退出確認)$")) return {};
    const auto explanation = at(s,.32,.44,.69,.51,
        "^[【\\[]?(?:返回深塔)[】\\]]?将清空当前进度并结束挑战[,，][【\\[]?重新挑战[】\\]]?将重开本层[。.]?$|"
        "^[【\\[]?(?:返回深塔)[】\\]]?將清空當前進度並結束挑戰[,，][【\\[]?重新挑戰[】\\]]?將重開本層[。.]?$");
    const auto back = at(s,.27,.59,.41,.67,"^返回深塔$");
    const auto retry = at(s,.58,.59,.73,.67,"^(重新挑战|重新挑戰)$");
    if (!explanation || !back || !retry ||
        sea::has(s,"确认纪录") || sea::has(s,"確認紀錄") ||
        sea::has(s,"复苏道具") || sea::has(s,"復甦道具") ||
        sea::has(s,"消耗星声") || sea::has(s,"消耗星聲")) return {};
    return TowerPause{back->at,retry->at};
}
inline std::optional<QPointF> seaCombatExit(const Screen &s) {
    if (!at(s,.20,.285,.34,.365,"^(退出确认|退出確認)$")) return {};
    const auto explanation = at(s,.32,.427,.69,.498,
        "^[【\\[]?返回海墟[】\\]]?(?:将清空当前进度并结束挑战|將清空當前進度並結束挑戰)[,，]"
        "[【\\[]?(?:重新挑战|重新挑戰)[】\\]]?(?:将重新开启本轮挑|將重新開啟本輪挑)(?:[战戰][。.]?)?$");
    const auto back = at(s,.27,.59,.41,.67,"^返回海墟$");
    const auto retry = at(s,.58,.59,.73,.67,"^(重新挑战|重新挑戰)$");
    if (!explanation || !back || !retry ||
        qAbs(back->y()-retry->y())>.020 ||
        sea::has(s,"确认纪录") || sea::has(s,"確認紀錄") ||
        sea::has(s,"复苏道具") || sea::has(s,"復甦道具") ||
        sea::has(s,"消耗星声") || sea::has(s,"消耗星聲")) return {};
    if(text(explanation->text).endsWith(QChar(u'挑'))&&
       !at(s,.38,.478,.62,.535,"^[战戰][。.]?$"))return {};
    return back->at;
}
inline std::optional<QPointF> matrixCombatExit(const Screen &s) {
    if (sea::destructivePrompt(s) || sea::has(s,"确认纪录") || sea::has(s,"確認紀錄") ||
        sea::has(s,"复苏道具") || sea::has(s,"復甦道具") ||
        sea::has(s,"消耗星声") || sea::has(s,"消耗星聲")) return {};
    if (!at(s,.20,.285,.34,.365,"^提示$")) return {};
    const auto body=at(s,.32,.44,.69,.53,
        "^[【\\[]?返回[】\\]]?(?:将清空当前进度并结束挑战|將清空當前進度並結束挑戰)[,，]"
        "[【\\[]?(?:重新挑战|重新挑戰)[】\\]]?(?:将重开当前队伍的挑战|將重開當前隊伍的挑戰)[。.]?$");
    const auto back=at(s,.27,.59,.41,.67,"^返回$");
    const auto retry=at(s,.58,.59,.73,.67,"^(重新挑战|重新挑戰)$");
    if (!body||!back||!retry||qAbs(back->y()-retry->y())>.020) return {};
    return back->at;
}
inline bool matrixArenaScore(const Screen &s) {
    return at(s,0.,.21,.26,.37,"^(当前队伍积分|當前隊伍積分)$").has_value();
}
enum class DailyExit { None, TowerArena, TowerPause, TowerSettlement, KnownMenu, Stop, SeaCombatPause, MatrixCombatPause };
struct DailyExitStep {
    DailyExit action=DailyExit::None;
    std::optional<QPointF> click;
};
// Daily never inherits the challenge retry button or uses an unlabelled
// side of a confirmation window. Only the explicit Tower return is clickable here.
inline bool raidRetryPrompt(const Screen &s) {
    // Recognize either half independently. OCR may miss the title or body
    // during a fade, but the retry button alone must block generic navigation.
    return at(s,.46,.52,.82,.77,"^(?:重新挑战|重新挑戰|再次挑战|再次挑戰|Rechallenge|RetryChallenge)$")||
        at(s,.23,.39,.78,.56,"^.*(?:清空当前进度并结束挑战|清空當前進度並結束挑戰|重开当前队伍的挑战|重開當前隊伍的挑戰).*$");
}
inline bool dailySeaArenaEscapeCue(const Screen &s,bool verifiedCountdown=false) {
    // A named, positioned upper/lower-half label and the Ray Key objective
    // identify Sea before the countdown or party HUD exists. The pair permits
    // one ESC only: the actual click still requires seaCombatExit on two frames.
    if(classify(s).state!=State::Unknown||raidRetryPrompt(s)||
       at(s,.18,.24,.40,.40,"^(提示|退出确认|退出確認|确认离开|確認離開)$"))return false;
    const auto half=at(s,.005,.19,.27,.39,"^[一-龥]{2,8}[-·—－](?:上半|下半)$");
    const auto title=at(s,.015,.19,.29,.41,"^(?:冥歌海墟|無盡湍淵|无尽湍渊)$");
    return sea::lowerPortalGoal(s)||(half&&sea::rayKeyObjective(s))||
           (verifiedCountdown&&(half||title));
}
inline DailyExitStep dailyExitStep(const Screen &s,bool pendingRaid=false){
    if(const auto pause=towerPause(s))return {DailyExit::TowerPause,pause->back};
    if(const auto back=seaCombatExit(s))return {DailyExit::SeaCombatPause,back};
    if(const auto back=matrixCombatExit(s))return {DailyExit::MatrixCombatPause,back};
    // An incomplete combat-return prompt is not a generic menu or the world.
    if(raidRetryPrompt(s))return {DailyExit::Stop,{}};
    if(towerArena(s))return {DailyExit::TowerArena,{}};
    const auto state=classify(s).state;
    if(state==State::Guide)return {};
    // A previously interrupted raid can leave a pending flag even after the player
    // has returned to a real game menu. Route that verified menu through the same
    // escape-and-reobserve state machine; never clear the flag on the menu alone.
    if(isGameMenu(state)||state==State::WorldMap)return {DailyExit::KnownMenu,{}};
    if(towerStartupStep(s)||towerSettlementShell(s)||state==State::TowerRecord)
        return {DailyExit::TowerSettlement,{}};
    if(state==State::TowerFloor||state==State::TowerOverview||state==State::TowerRegions||
       state==State::MatrixScore||state==State::MatrixTeam||state==State::MatrixProgress||
       state==State::MatrixSeason||state==State::SeaRecap||state==State::SeaUnlock||
       state==State::SeaMap||state==State::SeaDetail||state==State::SeaSelector||
       (pendingRaid&&state==State::WorldConfirm))
        return {DailyExit::KnownMenu,{}};
    if(towerArenaTitle(s)||sea::rayKeyObjective(s)||sea::lowerPortalGoal(s)||
       matrixArenaScore(s)||
       (at(s,.20,.25,.45,.40,"^(退出确认|退出確認|确认离开|確認離開)$")&&
        (sea::has(s,"返回深塔")||sea::has(s,"返回海墟")||sea::has(s,"终焉矩阵")))||
       (pendingRaid&&state==State::Unsafe))
        return {DailyExit::Stop,{}};
    return {};
}
inline bool belongs(State s,const QString &task){
    switch(s){
    case State::TowerResult:case State::TowerFloor:case State::TowerOverview:case State::TowerRegions:
        return task=="TowerTask";
    case State::MatrixScore:case State::MatrixTeam:case State::MatrixProgress:case State::MatrixSeason:
        return task=="MatrixTask";
    case State::SeaRecap:case State::SeaUnlock:case State::SeaMap:case State::SeaDetail:case State::SeaSelector:
        return task=="WastesTask";
    default:return false;
    }
}
} // namespace okww::runtime::raid::exitflow

