#pragma once
#include "combat_session.hpp"
#include "task.hpp"

namespace okww::runtime {

/// Run Tower of Adversity (逆境深塔), Whimpering Wastes (冥歌海墟), or Singularity Matrix (终焉矩阵).
void runEndgameTask(TaskContext &context, CombatSession &combat, const QString &taskId);
void leaveHighDifficultyBeforeDaily(TaskContext &context, CombatSession &combat);
void prepareGameTaskStartup(TaskContext &context, CombatSession &combat);

} // namespace okww::runtime
