#pragma once
#include <QString>
#include <QStringList>

namespace okww::daily_routes {
inline const QStringList ids{
    "DailyTask2","TacetTask2","FarmEchoTask2","ForgeryTask2","MergeEchoTask",
    "SimulationTask2","NightmareNestTask","EnhanceEchoTask","ChangeEchoTask",
    "GardenTask","MultiAccountDailyTask","GalGameTask","RahaiBlocksTask","CultivationTask"
};
inline const QStringList names{
    "每日委托与活跃","无音区刷取","4C 声骸讨伐","凝素领域","声骸自动合成",
    "模拟领域","噩梦巢穴任务","批量强化声骸","批量修改声骸主属性",
    "自动周常乐园","多账号日常","第二索拉：未名之梦","拉海洛方块·逆转","养成目标刷取"
};
inline QString taskSymbol(const QString &id) {
    if(id=="DailyTask2")return "📅";
    if(id=="FarmEchoTask2")return "🌀";
    if(id=="TacetTask2")return "🌊";
    if(id=="ForgeryTask2")return "⚒️";
    if(id=="SimulationTask2")return "🧪";
    return {};
}
inline QString warning(const QString &id) {
    if(id=="MergeEchoTask")return "合成不可撤销，预筛列表不会同步到游戏。请核对游戏内弃置列表和锁定项。";
    if(id=="EnhanceEchoTask")return "批量强化会消耗游戏内材料，并可能按规则弃置不合格声骸。请核对选取范围、保护项和强化等级。";
    if(id=="ChangeEchoTask")return "批量修改会消耗游戏内材料并改变主属性。请核对选取范围和目标属性。";
    if(id=="MultiAccountDailyTask")return "此任务会按现有配置切换游戏账号并执行日常。请核对账号设置。";
    return {};
}
inline bool requiresConfirmation(const QString &id) {
    return id=="MergeEchoTask"||id=="EnhanceEchoTask"||id=="ChangeEchoTask"||id=="MultiAccountDailyTask";
}
inline bool contains(const QString &id) { return ids.contains(id); }
}
