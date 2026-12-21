#pragma once
#include <QString>
#include <utility>

namespace okww::runtime::raid::sea {
inline bool recoverableCombatBreak(const QString &message) {
    static const QString prefix = QStringLiteral("本轮连招中断次数达到上限，未记录为完成：");
    return message.trimmed()==QStringLiteral("连招中断后未恢复队伍界面，未记录为完成") ||
           message.contains(prefix + QStringLiteral("解放动画超时或战斗已经结束")) ||
           message.contains(prefix + QStringLiteral("队伍界面尚未恢复，保留任务并尝试重新识别")) ||
           message.contains(prefix + QStringLiteral("切换角色时队伍界面消失"));
}
enum class CombatReturn { Unconfirmed, SameHalf, Result };
enum class CombatRead { Unknown, SameHalf, Result, Unsafe };
template<class Read, class Wait>
CombatReturn observeCombatReturn(int polls, Read &&read, Wait &&wait) {
    int consecutive = 0;
    for (int n = 0; n < polls; ++n) {
        switch (read()) {
        case CombatRead::Result: return CombatReturn::Result;
        case CombatRead::Unsafe: return CombatReturn::Unconfirmed;
        case CombatRead::SameHalf:
            if (++consecutive == 2) return CombatReturn::SameHalf;
            break;
        case CombatRead::Unknown: consecutive = 0; break;
        }
        if (n + 1 < polls) wait();
    }
    return CombatReturn::Unconfirmed;
}
// The game may remove the roster as it opens its result panel. A verified
// result wins even when the exception is unfamiliar or relaunch is exhausted.
// An exhausted relaunch budget still allows passive reading, never input.
template<class Read,class Wait>
CombatReturn afterCombatInterruption(const QString &message,bool allowResume,int polls,Read &&read,Wait &&wait){
    const auto first=read();
    if(first==CombatRead::Result)return CombatReturn::Result;
    if(first==CombatRead::Unsafe||!recoverableCombatBreak(message)||polls<2)return CombatReturn::Unconfirmed;
    bool useFirst=true;
    return observeCombatReturn(polls,[&]{
        const auto state=std::exchange(useFirst,false)?first:read();
        return !allowResume&&state==CombatRead::SameHalf?CombatRead::Unknown:state;
    },wait);
}
} // namespace okww::runtime::raid::sea
