#pragma once
#include <QString>

namespace okww::runtime::raid {
inline const QString manualRevivalReason = QStringLiteral("high_difficulty_manual_revival");
inline const QString towerEntryUnconfirmed = QStringLiteral("tower_challenge_prompt_unconfirmed");
inline const QString towerStartupSettlementUnconfirmed = QStringLiteral("tower_startup_settlement_unconfirmed");
inline const QString dailyRaidExitUnconfirmed = QStringLiteral("daily_raid_exit_unconfirmed");
inline const QString matrixRecoveryUnconfirmed = QStringLiteral("matrix_recovery_unconfirmed");
inline const QString seaRecordReviewRequired = QStringLiteral("sea_record_review_required");
inline bool needsManualRaidAction(const QString &detail) {
    return detail == manualRevivalReason || detail == towerEntryUnconfirmed ||
           detail == towerStartupSettlementUnconfirmed || detail == dailyRaidExitUnconfirmed ||
           detail == matrixRecoveryUnconfirmed || detail == seaRecordReviewRequired;
}
inline bool allowsAutomaticRevival(const QString &task) {
    return task != QStringLiteral("TowerTask") && task != QStringLiteral("WastesTask") &&
           task != QStringLiteral("MatrixTask");
}

// Keep the gate in front of every action that can navigate or revive.
// Release held inputs and clear the combat state even when a result has already appeared.
template<class ExistingRecovery, class Reset, class Settled, class Manual>
void dispatchRevival(const QString &task, ExistingRecovery recover, Reset reset, Settled settled, Manual manual) {
    if (allowsAutomaticRevival(task)) {
        recover();
        return;
    }
    reset();
    if (!settled()) manual();
}
}
