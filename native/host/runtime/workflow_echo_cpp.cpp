#include "workflow_cpp_common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

void restoreEchoCallbacks(const WorkflowRunner &r) {
    r.action(Op::RestoreEchoCombatCheck);
    r.action(Op::RestoreEchoCombatEnd);
    r.action(Op::RestoreEchoTargetTimeout);
}

void runEchoRoundCombat(const WorkflowRunner &r) {
    if (r.flag(Op::RunEchoCombatOnce)) {
        r.action(Op::RestartEchoDomain);
        if (r.flag(Op::RunEchoCombatOnce)) {
            r.action(Op::EchoCombatFailure, {3.});
        }
    }
}

void verifyEchoDomainRound(const WorkflowRunner &r) {
    constexpr int maxRecoveries = 6;
    int restarts = 0;
    for (int retry = 0; retry <= maxRecoveries; ++retry) {
        double outcome = r.scalar(Op::EchoDomainRoundOutcome);
        if (outcome == 0.) {
            r.waitForInterval(
                [&] {
                    outcome = r.scalar(Op::EchoDomainRoundOutcome);
                    return outcome != 0.;
                },
                3., 0.35);
        }
        if (outcome == 1. || outcome == 0.) {
            return;
        }
        const bool failed = outcome == -1.;
        if (retry == maxRecoveries || (failed && restarts == 2)) {
            r.action(Op::EchoCombatFailure, {2.});
            return;
        }
        if (failed) {
            restarts += 1;
        }
        if (r.flag(Op::HasInfo)) {
            r.action(Op::EchoDomainRoundRecoveryInfo,
                     {outcome, double(retry + 1), double(maxRecoveries)});
        }
        if (failed) {
            r.action(Op::RestartEchoDomain);
        }
        runEchoRoundCombat(r);
    }
    throw HostError{kHostError};
}

void prepareEchoRound(const WorkflowRunner &r) {
    r.action(Op::RunEchoInteractions);
    if (r.flag(Op::EchoJustEntered)) {
        r.action(Op::StoreEchoJustEntered, {0.});
        return;
    }
    if (r.flag(Op::EchoCombat)) {
        return;
    }
    if (r.flag(Op::EchoRealm) && !r.flag(Op::EchoInWorld)) {
        r.action(Op::RestartEchoDomain);
        r.action(Op::Sleep, {0.1});
        return;
    }
    if (r.flag(Op::EchoTreasure)) {
        r.waitFor(
            [&] {
                return r.flag(Op::EchoTreasureFound) || r.flag(Op::EchoCombat) ||
                       r.flag(Op::EchoHasInteract);
            },
            5.);
    }
    if (r.flag(Op::EchoCombat)) {
        return;
    }
    if (r.flag(Op::EchoTreasureRestart)) {
        r.action(Op::StoreEchoTreasure, {1.});
        if (r.flag(Op::EchoTeleportEnabled) && r.flag(Op::EchoRealm)) {
            r.action(Op::EnterEchoFromF);
            return;
        }
    }
    r.action(Op::ScrollEchoInteractions);
}

int echoSingle(const WorkflowRunner &r) {
    const bool material = r.flag(Op::EchoEnhanced) && r.flag(Op::EchoMaterialMode);
    int total = int(r.scalar(Op::EchoRepeatCount));
    if (material) {
        if (!r.flag(Op::EchoWeeklyCategory)) {
            return 0;
        }
        total = int(r.scalar(Op::ReadEchoWeeklyMaterialCount));
    }
    if (total <= 0) {
        return 0;
    }
    if (total > 10000000) {
        r.action(Op::EchoCombatFailure, {0.});
    }
    r.action(Op::ReadEchoRealm);
    r.action(Op::ApplyEchoParameters);
    const double now = r.now();
    r.action(Op::StoreEchoStartedAt, {now});
    r.action(Op::StoreEchoTreasure, {0.});
    r.action(Op::StoreEchoEntryAtHeal, {0.});
    if (r.flag(Op::EchoTeleportEnabled)) {
        r.action(Op::TeleportEcho);
    }
    int count = 0;
    int recoveries = 0;
    int travelRetries = 0;
    bool restartRequired = false;
    while (count < total) {
        try {
            r.action(Op::CheckEchoRealm, {60.});
            if (restartRequired) {
                r.action(Op::RestartEchoDomain);
                restartRequired = false;
            } else {
                prepareEchoRound(r);
                if (!r.flag(Op::EchoRealm) && !r.flag(Op::EchoTreasure) && !r.flag(Op::EchoCombat)) {
                    if (!r.flag(Op::FollowEchoBossDefault)) {
                        r.action(Op::FindEchoNearestBoss);
                        r.action(Op::Sleep, {0.5});
                        r.action(Op::SeekEchoCombat, {12., 1., 1.});
                    }
                    r.action(Op::HuntEchoTreasure);
                }
            }
            const double wait = r.scalar(Op::EchoCombatWait);
            r.action(Op::Sleep, {wait});
            r.action(Op::RecognizeEchoBoss);
            r.action(Op::CreateEchoCombatOptions);
            const bool remoteEcho = r.flag(Op::RemoteEchoRun);
            r.action(Op::SetEchoCombatWait, {remoteEcho ? 20. : 5.});
            r.action(Op::SetEchoCombatRequired, {remoteEcho ? 1. : 0.});
            const bool liberation = r.flag(Op::EchoUseLiberation);
            r.action(Op::SetEchoCombatLiberation, {liberation ? 1. : 0.});
            r.action(Op::SetEchoCombatRecovery);
            const bool expectDomainResult = r.flag(Op::ExpectEchoDomainOutcome);
            runEchoRoundCombat(r);
            const bool domainRound = expectDomainResult || r.flag(Op::ExpectEchoDomainOutcome);
            if (domainRound) {
                verifyEchoDomainRound(r);
            }
            bool dropped = r.flag(Op::EchoPickEchoOnly);
            if (!dropped) {
                const double checkCombat = (!domainRound) ? 1. : 0.;
                switch (int(r.scalar(Op::EchoPickupMethod))) {
                case 0: {
                    const bool turn = r.flag(Op::EchoRealm);
                    const double timeout = r.flag(Op::EchoRealm) ? 12. : 4.;
                    const double threshold = r.flag(Op::EchoRealm) ? 0.25 : 0.65;
                    dropped = r.flag(Op::FindEchoDrop,
                                     {turn ? 1. : 0., timeout, threshold, checkCombat});
                    break;
                }
                case 1:
                    dropped = r.flag(Op::CircleEchoDrop, {2.});
                    break;
                default:
                    dropped = r.flag(Op::WalkEchoDrop, {checkCombat}) && r.flag(Op::EchoPickEchoOnly);
                    break;
                }
            }
            if (dropped) {
                r.action(Op::IncrementEchoDrops);
            }
            if (r.flag(Op::HasInfo)) {
                r.action(Op::EchoRoundPickupResult, {dropped ? 1. : 0.});
            }
            if (material) {
                bool confirmed = false;
                for (int i = 0; i < 2; ++i) {
                    if (confirmed) {
                        break;
                    }
                    r.action(Op::WalkEchoMaterialTreasure);
                    r.action(Op::PickEchoMaterialTreasure);
                    r.action(Op::Sleep, {1.});
                    if (r.waitFor([&] { return r.flag(Op::ReadEchoMaterialClaim); }, 3.)) {
                        r.action(Op::Sleep, {0.5});
                        const auto pt = r.call(Op::EchoMaterialClaimPoint);
                        r.action(Op::ClickEchoMaterialPoint, {pt[0] - pt[1], pt[2]});
                        confirmed = true;
                    }
                }
                if (!confirmed) {
                    r.action(Op::EchoCombatFailure, {1.});
                }
                r.action(Op::WaitEchoMaterialReward);
                r.action(Op::Sleep, {4.});
                const double x = r.flag(Op::EchoRealm) ? (count + 1 < total ? 0.63 : 0.37) : 0.5;
                if (count + 1 < total && x == 0.63 && r.flag(Op::RemoteEchoRun)) {
                    count += 1;
                    r.action(Op::IncrementEchoTotalCompleted);
                    r.action(Op::RestartEchoDomain);
                    r.action(Op::StoreEchoJustEntered, {1.});
                    travelRetries = 0;
                    recoveries = 0;
                    if (r.flag(Op::HasInfo)) {
                        r.action(Op::EchoSingleCountsInfo, {double(count), double(total)});
                    }
                    continue;
                } else {
                    r.action(Op::ClickRelative, {x, 0.85, 1.});
                    r.action(Op::EchoWaitTeam, {120.});
                }
                if (r.flag(Op::EchoRealm) && count + 1 < total) {
                    r.action(Op::StoreEchoJustEntered, {1.});
                }
            }
            count += 1;
            r.action(Op::IncrementEchoTotalCompleted);
            restartRequired = domainRound && !material && count < total;
            if (r.flag(Op::EchoEnhanced)) {
                recoveries = 0;
            }
            travelRetries = 0;
            if (r.flag(Op::HasInfo)) {
                r.action(Op::EchoSingleCountsInfo, {double(count), double(total)});
            }
            if ((!domainRound || (material && count < total)) && !r.flag(Op::EchoBypassWait)) {
                const double timeout = (dropped && !r.flag(Op::EchoTreasure)) ? 5. : 1.;
                r.waitFor([&] { return r.flag(Op::EchoCombat); }, timeout);
            }
            continue;
        } catch (const HostError &) {
            switch (int(r.scalar(Op::ExceptionKind))) {
            case 3: {
                r.action(Op::ClearException);
                if (!r.flag(Op::EchoTeleportEnabled)) {
                    r.action(Op::RethrowHandled);
                    throw HostError{kHostError};
                }
                recoveries += 1;
                const int limit = r.flag(Op::EchoEnhanced) ? 3 : 2;
                if (recoveries > limit) {
                    r.action(Op::RethrowHandled);
                    throw HostError{kHostError};
                }
                r.action(Op::StoreEchoEntryAtHeal, {1.});
                r.action(Op::TeleportEcho);
                restartRequired = false;
                break;
            }
            case 9:
                r.action(Op::ClearException);
                if (travelRetries >= 2 || !r.flag(Op::RemoteEchoRun) ||
                    !r.flag(Op::EchoTeleportEnabled)) {
                    r.action(Op::RethrowHandled);
                    throw HostError{kHostError};
                }
                travelRetries += 1;
                r.action(Op::TeleportEcho);
                restartRequired = false;
                break;
            case 2:
                r.action(Op::ClearException);
                if (!r.flag(Op::EchoTeleportEnabled) || !r.flag(Op::EchoWalkResultCombat)) {
                    r.action(Op::RethrowHandled);
                    throw HostError{kHostError};
                }
                travelRetries += 1;
                if (travelRetries > 3) {
                    r.action(Op::RethrowHandled);
                    throw HostError{kHostError};
                }
                r.action(Op::TeleportEcho);
                restartRequired = false;
                break;
            default:
                throw HostError{kHostError};
            }
        }
    }
    if (material) {
        r.action(Op::NavEnsureMain, {120.});
    }
    return count;
}

void echoInteractions(const WorkflowRunner &r) {
    if (r.flag(Op::DesktopCapture) && r.flag(Op::EchoJustEntered)) {
        return;
    }
    if (r.flag(Op::EchoCombat)) {
        return;
    }
    const int boss = int(r.scalar(Op::EchoInteractionBoss));
    if (boss == 4 && r.now() - r.scalar(Op::EchoLastNight) > 660.) {
        r.action(Op::ChangeEchoNight);
    }
    switch (boss) {
    case 0:
        if (!r.flag(Op::EchoHasInteract)) {
            r.action(Op::FindEchoNearestBoss);
            r.action(Op::EchoTapKey, {3., 0.5, 0.25});
            r.action(Op::EchoTapKey, {0., 0.5, 0.02});
        }
        if (r.flag(Op::WalkEchoFallacyInteract)) {
            r.action(Op::ScrollEchoInteractions);
        }
        r.action(Op::SeekEchoCombat, {300., 0., 0.});
        break;
    case 1: {
        int index = 0;
        while (r.flag(Op::EchoHasInteract) && index < 20) {
            r.action(Op::Sleep, {1.});
            if (r.flag(Op::EchoPickEchoOnly)) {
                r.action(Op::IncrementEchoDrops);
            }
            index += 1;
        }
        try {
            r.action(Op::FindEchoNearestBoss);
            r.action(Op::Sleep, {2.});
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 2.) {
                throw HostError{kHostError};
            }
            r.action(Op::ClearException);
            r.action(Op::EnsureEchoMainDefault);
        }
        r.action(Op::SeekEchoCombat, {5., 1., 0.});
        r.action(Op::HuntEchoTreasure);
        r.action(Op::SeekEchoCombat, {300., 0., 0.});
        break;
    }
    case 2:
        r.action(Op::StoreEchoRealm, {1.});
        if (!r.flag(Op::EchoInWorld)) {
            r.action(Op::ExitEchoRealm, {120.});
            r.action(Op::Sleep, {2.});
        }
        if (r.flag(Op::EchoInWorld)) {
            r.action(Op::EchoPickDefault);
            r.action(Op::Sleep, {2.});
            r.action(Op::EchoWaitTeam, {120.});
            r.action(Op::Sleep, {2.});
            r.action(Op::SeekEchoCombat, {10., 0., 0.});
        }
        break;
    case 3:
        if (r.flag(Op::EchoTreasureFound) || r.flag(Op::EchoHasInteract)) {
            if (r.flag(Op::EchoTreasureRestart)) {
                r.action(Op::StoreEchoTreasure, {1.});
            }
            r.action(Op::ScrollEchoInteractions);
        }
        r.action(Op::Sleep, {1.});
        if (!r.flag(Op::EchoCombat)) {
            if (!r.flag(Op::EchoTreasure)) {
                r.action(Op::FindEchoNearestBoss);
                r.action(Op::SeekEchoCombat, {12., 1., 1.});
            } else if (!r.flag(Op::SeekEchoCombat, {8., 1., 1.})) {
                r.action(Op::FollowEchoBossMinimap, {10.});
            }
            r.action(Op::HuntEchoTreasure);
        }
        r.action(Op::SeekEchoCombat, {10., 0., 0.});
        break;
    default:
        break;
    }
}

int echoRun(const WorkflowRunner &r, bool enhanced) {
    r.action(Op::StoreEchoEnhanced, {enhanced ? 1. : 0.});
    if (r.flag(Op::EchoSuppliedConfigEmpty)) {
        r.action(Op::LoadEchoProfileConfig, {enhanced ? 1. : 0.});
    } else {
        r.action(Op::CopyEchoSuppliedConfig);
    }
    r.action(Op::CreateEchoTaskScope, {enhanced ? 1. : 0.});
    r.action(Op::ResetEchoRunCounters);
    const bool rotation = r.flag(Op::EchoRotationMode);
    const auto rc = r.call(Op::ReadEchoRunCount);
    const int total = int(rc[0]);
    if (rc[1] == 0. || rc[2] != double(total) || total < 0 || total > 100000) {
        r.action(Op::EchoRunFailure, {0.});
    }
    if (total == 0 && !(r.flag(Op::EchoEnhanced) && r.flag(Op::EchoMaterialMode))) {
        return 0;
    }
    int per = 1;
    if (rotation) {
        if (r.flag(Op::EchoMaterialMode)) {
            r.action(Op::EchoRunFailure, {1.});
        }
        const auto rr = r.call(Op::ReadEchoRotationRounds);
        per = int(rr[0]);
        if (total < 0 || per < 1 || per > 100000 || (rr[1] != 0. && rr[2] != double(per))) {
            r.action(Op::EchoRunFailure, {2.});
        }
        r.action(Op::ReadEchoRotationTargets);
    }
    r.action(Op::CaptureEchoCallbacks);
    r.action(Op::InstallEchoCombatCheck);
    r.action(Op::InstallEchoCombatEnd);
    try {
        r.action(Op::RecoverEchoStartingPopup);
        r.action(Op::Sleep, {0.5});
        if (!rotation) {
            r.action(Op::RunEchoSingle);
        } else {
            int position = 0;
            while (r.scalar(Op::EchoTotalCompleted) < double(total)) {
                const int count = int(r.scalar(Op::EchoRotationTargetCount));
                r.action(Op::SelectEchoRotationTarget, {double(position % count)});
                const int rounds = (std::min)(per, total - int(r.scalar(Op::EchoTotalCompleted)));
                r.action(Op::ApplyEchoRotationTarget, {double(rounds)});
                if (r.flag(Op::HasInfo)) {
                    r.action(Op::EchoRotationInfo, {double(rounds)});
                }
                if (r.scalar(Op::RunEchoSingle) != double(rounds)) {
                    r.action(Op::EchoRunFailure, {3.});
                }
                position += 1;
            }
        }
    } catch (const HostError &) {
        r.action(Op::ClearException);
        restoreEchoCallbacks(r);
        r.action(Op::RethrowHandled);
        throw HostError{kHostError};
    }
    restoreEchoCallbacks(r);
    const int completed = int(r.scalar(Op::EchoTotalCompleted));
    if (completed > 0 && r.flag(Op::EchoRealm)) {
        r.action(Op::SettleEchoExitDialog);
    }
    return completed;
}

void echoRotationTargets(const WorkflowRunner &r, int bosses, int weekly) {
    const int scope = int(r.scalar(Op::EchoRotationScope));
    if (scope < 0 || scope > 2) {
        r.action(Op::EchoFarmFailure, {0.});
    }
    const int start = scope == 0 ? int(r.scalar(Op::EchoRotationStartCategory)) : scope - 1;
    const double number = r.flag(Op::EchoRotationIndexAbsent) ? 1. : r.scalar(Op::EchoRotationStartIndex);
    if (start < 0 || start > 1 || !std::isfinite(number) || std::floor(number) != number ||
        number < 1. || number > double(start == 0 ? bosses : weekly)) {
        r.action(Op::EchoFarmFailure, {1.});
    }
    int offset = 0;
    int size = 0;
    for (int category = 0; category < 2; ++category) {
        if (scope != 0 && scope != category + 1) {
            continue;
        }
        const int limit = category == 0 ? bosses : weekly;
        for (int index = 1; index <= limit; ++index) {
            if (category == start && index == int(number)) {
                offset = size;
            }
            r.action(Op::AppendEchoRotationTarget, {double(category), double(index)});
            size += 1;
        }
    }
    r.action(Op::RotateEchoTargets, {double(offset)});
}

bool weeklyMaterialReward(const WorkflowRunner &r) {
    if (r.flag(Op::EchoRewardResourceDialog)) {
        return false;
    }
    if (r.flag(Op::EchoRewardText)) {
        return true;
    }
    const bool heading = r.flag(Op::EchoRewardHeading);
    const bool controls = r.flag(Op::EchoRewardControls);
    return heading && controls;
}

void echoParameters(const WorkflowRunner &r) {
    const int boss = int(r.scalar(Op::EchoConfiguredBoss));
    r.action(Op::ReadEchoCombatWait);
    if (r.scalar(Op::EchoCombatWait) == 0.) {
        if (boss == 0 || boss == 1 || boss == 2) {
            r.action(Op::StoreEchoCombatWait, {5.});
        } else if (boss == 3) {
            r.action(Op::StoreEchoCombatWait, {7.});
        }
    }
    if (boss == 4) {
        r.action(Op::StoreEchoRealm, {1.});
    }
    const bool bypass = boss == 5 || boss == 2 || boss == 4 || boss == 6;
    r.action(Op::StoreEchoBypassWait, {bypass ? 1. : 0.});
    r.action(Op::StoreEchoWorldMode, {boss == 7 ? 1. : 0.});
    const double timeout = r.flag(Op::EchoRealm) ? 1.5 : 1.2;
    r.action(Op::StoreEchoTargetTimeout, {timeout});
}

void echoCheckRealm(const WorkflowRunner &r, double seconds) {
    if (!r.flag(Op::EchoRealm) && !r.flag(Op::EchoWorldMode) &&
        r.now() - r.scalar(Op::EchoStartedAt) < seconds) {
        r.action(Op::ReadEchoRealm);
        const double timeout = r.flag(Op::EchoRealm) ? 1.5 : 1.2;
        r.action(Op::StoreEchoTargetTimeout, {timeout});
    }
}

void echoBossLevel(const WorkflowRunner &r) {
    r.action(Op::ReadEchoBossLevel);
    if (!r.flag(Op::EchoBossLevelValid)) {
        r.action(Op::EchoFarmFailure, {2.});
    }
    r.action(Op::Sleep, {0.5});
    std::array<double, 3> observation{};
    if (!r.waitForInterval(
            [&] {
                observation = r.call(Op::FindEchoBossLevel);
                return observation[0] != 0.;
            },
            10., 0.2)) {
        r.action(Op::EchoFarmFailure, {3.});
    }
    const double recommended = observation[1];
    const double selected = observation[2];
    if (recommended != 0. && selected != 0.) {
        return;
    }
    for (int i = 0; i < 2; ++i) {
        r.action(Op::ClickEchoBossLevel);
        r.action(Op::Sleep, {0.65});
        if (recommended == 0.) {
            return;
        }
        if (r.waitForInterval(
                [&] {
                    observation = r.call(Op::FindEchoBossLevel);
                    return observation[0] != 0. && observation[1] != 0. && observation[2] != 0.;
                },
                3., 0.2)) {
            return;
        }
        if (observation[0] == 0. || observation[1] == 0.) {
            break;
        }
    }
    r.action(Op::EchoFarmFailure, {5.});
}

void echoEnterF(const WorkflowRunner &r) {
    if (!r.waitFor([&] { return r.flag(Op::EchoHasInteract); }, 2.)) {
        r.action(Op::EchoFarmFailure, {4.});
    }
    r.action(Op::EchoKeyF, {3.});
    r.action(Op::SelectEchoBossLevel);
    r.action(Op::ConfirmEchoSoloDomain);
    r.action(Op::StartEchoChallenge);
    r.action(Op::EchoWaitTeam, {120.});
    r.action(Op::StoreEchoRealm, {1.});
    r.action(Op::StoreEchoWorldMode, {0.});
    r.action(Op::StoreEchoTreasure, {0.});
    r.action(Op::StoreEchoJustEntered, {1.});
    r.action(Op::StoreEchoTargetTimeout, {1.5});
}

bool echoSeekCondition(const WorkflowRunner &r, bool moving) {
    if (r.flag(Op::EchoCombat)) {
        return true;
    }
    if (moving && r.flag(Op::EchoTreasureFound)) {
        return true;
    }
    if (r.now() - r.scalar(Op::EchoLastCameraAt) >= 0.5) {
        r.action(Op::EchoMiddleClick, {0.01});
        r.action(Op::StoreEchoLastCameraAt, {r.now()});
    }
    return false;
}

void echoScrollInteract(const WorkflowRunner &r) {
    r.action(Op::Sleep, {0.2});
    const double end = r.now() + 5.;
    if (r.flag(Op::EchoTreasure) && !r.flag(Op::EchoHasInteract)) {
        r.action(Op::ScrollEchoInteract);
        r.action(Op::Sleep, {0.2});
    }
    while (r.flag(Op::EchoHasInteract) && !r.flag(Op::EchoCombat) && r.now() < end) {
        r.action(Op::ScrollEchoInteract);
        r.action(Op::Sleep, {0.2});
        r.action(Op::EchoKeyFDefault);
        if (r.flag(Op::EchoDismissClaim)) {
            r.action(Op::StoreEchoTreasure, {1.});
        }
    }
}

void echoTreasureHunt(const WorkflowRunner &r) {
    if (!r.flag(Op::EchoCombat) && r.flag(Op::EchoTreasureRestart)) {
        r.action(Op::StoreEchoTreasure, {1.});
        if (r.flag(Op::EchoTeleportEnabled) && r.flag(Op::EchoRealm)) {
            r.action(Op::EnterEchoFromF);
        } else {
            r.action(Op::ScrollEchoInteractions);
        }
    }
}

bool echoTeleportFound(const WorkflowRunner &r) {
    return r.flag(Op::EchoCombat) || r.flag(Op::EchoHasInteract);
}

void echoTeleport(const WorkflowRunner &r) {
    r.action(Op::ClearEchoWalkResult);
    r.action(Op::NavPrepareBook, {180.});
    const int category = int(r.scalar(Op::EchoTeleportCategory));
    double feature = 0.;
    double serial = 0.;
    double total = 0.;
    bool special = false;
    switch (category) {
    case 0:
        feature = 0.;
        serial = r.scalar(Op::EchoWeeklySerial);
        total = (std::max)(serial, 11.);
        special = false;
        break;
    case 1:
        feature = 1.;
        serial = r.scalar(Op::EchoBossSerial);
        total = (std::max)(serial, 23.);
        special = false;
        break;
    case 2:
        feature = 2.;
        serial = r.scalar(Op::EchoSpecialSerial) + 5.;
        total = (std::max)(serial, 15.);
        special = true;
        break;
    default:
        r.action(Op::EchoTravelFailure, {0.});
        throw HostError{kHostError};
    }
    r.action(Op::OpenEchoBossBook);
    r.action(Op::SelectEchoBookCategory, {feature});
    const bool team =
        r.flag(Op::SelectEchoBookEntry, {serial, total, special ? 1. : 0., feature});
    if (team) {
        if (category == 0) {
            r.action(Op::SelectEchoBossLevel);
            r.action(Op::ConfirmEchoSoloDomain);
        }
        r.action(Op::StartEchoChallenge);
        r.action(Op::StoreEchoJustEntered, {1.});
    } else {
        r.action(Op::StoreEchoEntryAtHeal, {0.});
        r.action(Op::WaitEchoTravel);
    }
    r.action(Op::EchoWaitTeam, {120.});
    r.action(Op::Sleep, {2.});
    if (team) {
        r.action(Op::StoreEchoWalkResult, {0.});
    } else {
        if (!r.waitFor([&] { return echoTeleportFound(r); }, 1.5)) {
            r.action(Op::EchoMiddleClick, {0.01});
            r.action(Op::Sleep, {0.2});
            r.action(Op::StoreEchoLastCameraAt, {-1.});
            if (!r.flag(Op::WalkEchoTeleportEntry)) {
                r.action(Op::EchoTravelFailure, {1.});
            }
        }
        if (r.flag(Op::EchoCombat)) {
            r.action(Op::StoreEchoWalkResult, {1.});
        } else {
            r.action(Op::EnterEchoFromF);
            r.action(Op::StoreEchoWalkResult, {0.});
        }
    }
    const bool realm = r.flag(Op::EchoWalkResultRealm);
    r.action(Op::StoreEchoRealm, {realm ? 1. : 0.});
    r.action(Op::StoreEchoWorldMode, {!r.flag(Op::EchoRealm) ? 1. : 0.});
    r.action(Op::StoreEchoTreasure, {0.});
    const double timeout = r.flag(Op::EchoRealm) ? 1.5 : 1.2;
    r.action(Op::StoreEchoTargetTimeout, {timeout});
}

void echoNearest(const WorkflowRunner &r) {
    if (!r.flag(Op::EchoAimBossEmpty)) {
        r.action(Op::NavPrepareBook, {180.});
        r.action(Op::OpenEchoDefaultBook);
        r.action(Op::SelectEchoAimMonster);
        r.action(Op::ClickRelative, {0.89, 0.92, 1.});
        r.action(Op::ClickRelative, {0.89, 0.92, 0.});
        r.action(Op::EchoWaitTeam, {30.});
        return;
    }
    r.action(Op::OpenEchoMap);
    if (r.flag(Op::EchoNamelessBoss)) {
        r.action(Op::ClickRelative, {0.06, 0.50, 0.5});
    }
    r.action(Op::ReadEchoMapArea);
    r.action(Op::FindEchoCheckedMarker);
    if (!r.flag(Op::HasEchoMapMarker)) {
        for (double angle : {0., 90., 180.}) {
            r.action(Op::FindEchoUncheckedMarker, {angle});
            if (r.flag(Op::HasEchoNextMarker) &&
                (!r.flag(Op::HasEchoMapMarker) ||
                 r.scalar(Op::EchoNextMarkerConfidence) > r.scalar(Op::EchoMarkerConfidence))) {
                r.action(Op::StoreEchoMapMarker);
            }
        }
    }
    if (!r.flag(Op::HasEchoMapMarker)) {
        r.action(Op::EchoTravelFailure, {2.});
    }
    r.action(Op::ClickEchoMapMarker);
    r.action(Op::WaitEchoTravel);
    r.action(Op::EchoWaitTeam, {30.});
}

void echoRecognizeBoss(const WorkflowRunner &r) {
    if (!r.flag(Op::EchoChineseGame)) {
        return;
    }
    r.action(Op::ReadEchoBossNames);
    for (int entry = 0; entry < 4; ++entry) {
        if (r.flag(Op::EchoBossNameMatches, {double(entry)})) {
            r.action(Op::StoreEchoAimBoss, {double(entry)});
            break;
        }
    }
}

void echoHeal(const WorkflowRunner &r) {
    if (r.flag(Op::EchoRealm)) {
        if (!r.flag(Op::EchoTeleportEnabled)) {
            r.action(Op::EchoTravelFailure, {3.});
        }
        r.action(Op::ExitEchoRealm, {120.});
        if (!r.flag(Op::EchoEntryAtHeal)) {
            r.action(Op::HealEchoBeacon);
        }
    } else {
        r.action(Op::HealEchoBeacon);
        r.action(Op::WalkEchoBackFromBeacon);
        r.action(Op::FindEchoNearestBoss);
        r.action(Op::Sleep, {0.5});
        r.action(Op::SeekEchoCombat, {12., 1., 1.});
        r.action(Op::HuntEchoTreasure);
    }
}

double echoWeeklyCount(const WorkflowRunner &r) {
    r.action(Op::EnsureEchoMainDefault);
    r.action(Op::OpenEchoBossBook);
    r.action(Op::SelectEchoBookCategory, {0.});
    r.action(Op::ReadEchoWeeklyCountLines);
    int remaining = 0;
    const int lines = int(r.scalar(Op::EchoWeeklyCountLines));
    for (int index = 0; index < lines; ++index) {
        if (r.flag(Op::EchoWeeklyCountMatch, {double(index)})) {
            remaining = int(r.scalar(Op::EchoWeeklyCountValue));
            break;
        }
    }
    const int current = int(r.scalar(Op::ReadEchoCurrentStamina));
    if (current < 0) {
        r.action(Op::EchoTravelFailure, {4.});
    }
    r.action(Op::EnsureEchoMainDefault);
    return double((std::min)(remaining, current / 60));
}

void echoNormalizeStat(const WorkflowRunner &r) {
    r.action(Op::SimplifyEchoProperty);
    for (const auto &[word, kind] : std::array<std::pair<double, double>, 2>{{{0., 0.}, {1., 1.}}}) {
        if (r.flag(Op::EchoPropertyContains, {word})) {
            r.action(Op::StoreCanonicalEchoProperty, {kind});
            return;
        }
    }
    for (int word = 2; word < 5; ++word) {
        if (r.flag(Op::EchoPropertyContains, {double(word)})) {
            const bool percent = r.flag(Op::EchoValueHasPercent);
            r.action(Op::StoreBaseEchoProperty, {double(word - 2), percent ? 1. : 0.});
            return;
        }
    }
    for (int word = 5; word < 10; ++word) {
        if (r.flag(Op::EchoPropertyContains, {double(word)})) {
            r.action(Op::StoreCanonicalEchoProperty, {double(word - 3)});
            return;
        }
    }
}

void echoPairStats(const WorkflowRunner &r) {
    const int lineCount = int(r.scalar(Op::EchoStatLineCount));
    for (int index = 0; index < lineCount; ++index) {
        r.action(Op::ReadEchoStatLine, {double(index)});
        r.action(Op::SimplifyEchoStatLine);
        if (r.flag(Op::EchoStatPropertyMatches) && !r.flag(Op::EchoStatAuxiliary)) {
            r.action(Op::TruncateEchoStatProperty);
            r.action(Op::AppendEchoStatProperty);
        }
        if (r.flag(Op::EchoStatNumeric)) {
            r.action(Op::AppendEchoStatValue);
        }
    }
    const int propCount = int(r.scalar(Op::EchoPropertyLineCount));
    for (int property = 0; property < propCount; ++property) {
        r.action(Op::DefaultEchoStatValue);
        const int valueCount = int(r.scalar(Op::EchoValueLineCount));
        if (valueCount > 0) {
            int closest = 0;
            for (int candidate = 1; candidate < valueCount; ++candidate) {
                const double a = r.scalar(Op::EchoStatYDistance, {double(candidate), double(property)});
                const double b = r.scalar(Op::EchoStatYDistance, {double(closest), double(property)});
                if (a < b) {
                    closest = candidate;
                }
            }
            r.action(Op::SelectEchoStatValue, {double(closest)});
            r.action(Op::RemoveEchoStatValue, {double(closest)});
        }
        r.action(Op::AppendPairedEchoStat, {double(property)});
    }
}

void evaluateEchoStats(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::EchoStatsCount));
    r.action(Op::StoreEchoDecisionCount, {double(count)});
    r.action(Op::ReadValidEchoStats);
    bool rate = false;
    bool damage = false;
    bool first = false;
    bool encountered = false;
    double rateValue = 0.;
    double damageValue = 0.;
    int invalid = 0;
    for (int index = 0; index < count; ++index) {
        r.action(Op::NormalizeCurrentEchoStat, {double(index)});
        const double value = r.scalar(Op::ReadCurrentEchoStatNumber, {double(index)});
        const int kind = int(r.scalar(Op::CurrentEchoCritKind));
        const bool crit = kind == 0 || kind == 1;
        if (r.flag(Op::EchoRuleAllBeforeCrit) && r.flag(Op::ValidEchoContains, {0.}) &&
            r.flag(Op::ValidEchoContains, {1.}) && !encountered) {
            if (!crit && !r.flag(Op::ValidEchoContains, {2.})) {
                r.action(Op::RejectEchoDecision, {0.});
                return;
            }
            if (crit) {
                encountered = true;
            }
        }
        if (kind == 0) {
            rate = true;
            rateValue += value;
        }
        if (kind == 1) {
            damage = true;
            damageValue += value;
        }
        if (crit && r.flag(Op::ValidEchoContains, {2.}) && !first) {
            first = true;
            const double equivalent = kind == 0 ? value : value / 2.;
            if (equivalent < r.scalar(Op::EchoFirstCritThreshold)) {
                r.action(Op::RejectEchoDecision, {1., double(kind), value});
                return;
            }
        }
        if (!r.flag(Op::ValidEchoContains, {2.})) {
            invalid += 1;
            r.action(Op::StoreEchoInvalidCount, {double(invalid)});
        }
    }
    const int remaining = 5 - count;
    const int missing = (!rate ? 1 : 0) + (!damage ? 1 : 0);
    if (r.flag(Op::EchoRuleRequiresBothCrit) && remaining < missing) {
        r.action(Op::RejectEchoDecision, {2., double(missing)});
        return;
    }
    if (rate && damage &&
        rateValue + damageValue / 2. < r.scalar(Op::EchoTotalCritThreshold)) {
        r.action(Op::RejectEchoDecision, {3., rateValue + damageValue / 2.});
        return;
    }
    if (count == 1 && r.flag(Op::EchoRuleFirstValid) && invalid == 1) {
        r.action(Op::RejectEchoDecision, {4.});
        return;
    }
    if (5 - invalid < int(r.scalar(Op::EchoValidThreshold))) {
        r.action(Op::RejectEchoDecision, {5., double(5 - invalid)});
        return;
    }
}

void transformEchoLines(const WorkflowRunner &r, bool fixed) {
    const int count = int(r.scalar(Op::EchoOperationLineCount));
    for (int index = 0; index < count; ++index) {
        r.action(fixed ? Op::FixEchoOperationLine : Op::SimplifyEchoOperationLine, {double(index)});
    }
}

void echoWaitText(const WorkflowRunner &r, double timeout) {
    r.waitForInterval(
        [&] {
            r.action(Op::ReadEchoWaitText);
            transformEchoLines(r, true);
            return r.flag(Op::MatchEchoWaitText);
        },
        timeout, 0.1);
}

void echoCultivate(const WorkflowRunner &r) {
    r.action(Op::ReadEchoOperationText, {0.82, 0.86, 0.97, 0.96});
    transformEchoLines(r, false);
    r.action(Op::MatchEchoCultivate);
}

bool echoZeroLevel(const WorkflowRunner &r, bool change) {
    if (change) {
        r.action(Op::ReadEchoOperationText, {0.66, 0.48, 0.77, 0.56});
    } else {
        r.action(Op::ReadEchoOperationText, {0.65, 0.35, 1., 0.57});
    }
    transformEchoLines(r, false);
    return r.flag(Op::MatchEchoZeroLevel);
}

void echoEnterCultivate(const WorkflowRunner &r) {
    if (!r.flag(Op::ReadEchoCultivate)) {
        r.action(Op::EchoOperationFailure, {0.});
    }
    const double end = r.now() + 5.;
    for (;;) {
        if (!r.flag(Op::ReadEchoCultivate)) {
            return;
        }
        r.action(Op::ClickEchoOperationText, {0.5});
        if (!(r.now() < end)) {
            break;
        }
    }
    r.action(Op::EchoOperationFailure, {1.});
}

void echoBackToBag(const WorkflowRunner &r) {
    if (!r.waitFor(
            [&] {
                if (r.flag(Op::ReadEchoCultivate)) {
                    return true;
                }
                r.action(Op::EchoOperationEscape, {1.});
                return false;
            },
            10.)) {
        r.action(Op::EchoOperationFailure, {2.});
    }
}

void echoMark(const WorkflowRunner &r, bool lock) {
    r.action(Op::PrepareEchoMarkBox, {lock ? 1. : 0.});
    if (!r.waitFor(
            [&] {
                r.action(Op::ReadEchoMarkYes);
                r.action(Op::ReadEchoMarkNo);
                if (!r.flag(Op::HasEchoMarkYes) && !r.flag(Op::HasEchoMarkNo)) {
                    r.action(Op::EchoOperationFailure, {lock ? 3. : 4.});
                }
                if (r.flag(Op::HasEchoMarkYes) &&
                    (!r.flag(Op::HasEchoMarkNo) ||
                     r.scalar(Op::EchoMarkYesConfidence) >= r.scalar(Op::EchoMarkNoConfidence))) {
                    return true;
                }
                r.action(Op::PressEchoMarkKey, {lock ? 1. : 0.});
                return false;
            },
            5.)) {
        r.action(Op::EchoOperationFailure, {lock ? 5. : 6.});
    }
}

void echoScreenshot(const WorkflowRunner &r) {
    r.action(Op::SanitizeEchoScreenshotReason);
    r.action(Op::PrepareEchoScreenshotDirectory);
    if (!r.flag(Op::CreateEchoScreenshotDirectory)) {
        r.action(Op::EchoOperationFailure, {7.});
    }
    r.action(Op::PrepareEchoScreenshotCrop);
    if (!r.flag(Op::EncodeEchoScreenshot)) {
        r.action(Op::EchoOperationFailure, {8.});
    }
    r.action(Op::CreateEchoScreenshotFile);
    if (!r.flag(Op::OpenEchoScreenshotFile)) {
        r.action(Op::EchoOperationFailure, {9.});
    }
    const double written = r.scalar(Op::WriteEchoScreenshot);
    if (written != r.scalar(Op::EchoScreenshotSize)) {
        r.action(Op::EchoOperationFailure, {9.});
    }
    if (!r.flag(Op::CommitEchoScreenshot)) {
        r.action(Op::EchoOperationFailure, {9.});
    }
}

void echoUpgrade(const WorkflowRunner &r) {
    bool saw = false;
    const double until = r.now() + 5.;
    while (r.now() < until) {
        if (r.flag(Op::ReadEchoStageAdd)) {
            saw = true;
            r.action(Op::ClickEchoOperationText, {0.3});
        } else if (saw) {
            break;
        }
    }
    if (!saw) {
        r.action(Op::EchoOperationFailure, {10.});
    }
    r.action(Op::ReadEchoEnhanceButton);
    if (!r.flag(Op::HasEchoOperationText)) {
        r.action(Op::EchoOperationFailure, {11.});
    }
    r.action(Op::Sleep, {0.1});
    r.action(Op::ClickEchoOperationText, {1.5});
    for (int i = 0; i < 12; ++i) {
        r.action(Op::ReadEchoUpgradeResult);
        if (!r.flag(Op::HasEchoOperationText)) {
            return;
        }
        if (r.flag(Op::EchoUpgradeDoNotAsk)) {
            if (!r.flag(Op::EchoOperationSkipConfirm)) {
                r.action(Op::EchoOperationFailure, {12.});
            }
        } else {
            r.action(Op::ClickEchoOperationText, {1.});
        }
    }
    r.action(Op::EchoOperationFailure, {13.});
}

int echoEnhance(const WorkflowRunner &r) {
    r.action(Op::CreateEchoOperationScope, {0.});
    const int language = int(r.scalar(Op::EchoOperationLanguage));
    if (language != 0 && language != 1) {
        r.action(Op::EchoOperationFailure, {14.});
    }
    r.action(Op::LoadEchoOperationConfig);
    int success = 0;
    int failed = 0;
    for (int iter = 0; iter < 3000; ++iter) {
        r.action(Op::Refresh);
        if (!r.flag(Op::ReadEchoCultivate)) {
            r.action(Op::EchoOperationFailure, {0.});
        }
        r.action(Op::ClickRelative, {0.13, 0.21, 0.5});
        if (!r.flag(Op::ReadEchoZeroLevel, {0.})) {
            r.action(Op::ClickRelative, {0.35, 0.917, 0.5});
            r.action(Op::ClickRelative, {0.35, 0.917, 0.5});
            r.action(Op::ClickRelative, {0.13, 0.21, 0.5});
            if (!r.flag(Op::ReadEchoZeroLevel, {0.})) {
                return success;
            }
        }
        r.action(Op::EnterEchoCultivate);
        for (int count = 1; count <= 5; ++count) {
            r.action(Op::UpgradeEchoItem);
            const bool verified = r.waitForInterval(
                [&] {
                    r.action(Op::ReadEnhancedEchoStats);
                    const int length = int(r.scalar(Op::EnhancedEchoStatCount));
                    if (length != count) {
                        return false;
                    }
                    for (int index = 0; index < length; ++index) {
                        if (!(r.scalar(Op::EnhancedEchoStatNumber, {double(index)}) > 0.)) {
                            return false;
                        }
                    }
                    return true;
                },
                4., 0.2);
            if (!verified) {
                r.action(Op::EchoOperationFailure, {15.});
            }
            r.action(Op::EvaluateEnhancedEcho);
            if (!r.flag(Op::EnhancedEchoKeep)) {
                r.action(Op::MarkEchoItem, {0.});
                failed += 1;
                r.action(Op::ScreenshotRejectedEcho, {double(failed)});
                if (r.flag(Op::HasInfo)) {
                    r.action(Op::EchoFailedInfo, {double(failed)});
                }
                r.action(Op::BackEchoToBag);
                break;
            }
            if (count == 5) {
                r.action(Op::MarkEchoItem, {1.});
                success += 1;
                r.action(Op::ScreenshotAcceptedEcho, {double(success)});
                if (r.flag(Op::HasInfo)) {
                    r.action(Op::EchoSuccessInfo, {double(success)});
                }
                if (r.flag(Op::EchoPauseAfterSuccess)) {
                    if (r.flag(Op::HasNotify)) {
                        r.action(Op::NotifyEchoSuccess);
                    }
                    return success;
                }
                r.action(Op::BackEchoToBag);
            }
        }
    }
    r.action(Op::EchoOperationFailure, {16.});
    throw HostError{kHostError};
}

int echoChange(const WorkflowRunner &r) {
    r.action(Op::CreateEchoOperationScope, {1.});
    if (r.scalar(Op::EchoOperationLanguage) != 0.) {
        r.action(Op::EchoOperationFailure, {17.});
    }
    r.action(Op::ReadEchoTargetAttribute);
    if (r.scalar(Op::EchoTargetAttributeKind) < 0.) {
        r.action(Op::EchoOperationFailure, {18.});
    }
    int success = 0;
    for (int iter = 0; iter < 3000; ++iter) {
        r.action(Op::Refresh);
        if (!r.flag(Op::ReadEchoCultivate)) {
            r.action(Op::EchoOperationFailure, {0.});
        }
        if (!r.flag(Op::ReadEchoZeroLevel, {1.})) {
            return success;
        }
        r.action(Op::EnterEchoCultivate);
        r.action(Op::PrepareEchoOperationScreen);
        if (!r.flag(Op::ReadEchoEnhanceHeading)) {
            r.action(Op::EchoOperationFailure, {19.});
        }
        r.action(Op::Sleep, {0.5});
        r.action(Op::ReadEchoCurrentMain);
        const int count = int(r.scalar(Op::EchoOperationLineCount));
        if (count == 0) {
            r.action(Op::EchoOperationFailure, {20.});
        }
        for (int index = 0; index < count; ++index) {
            if (r.flag(Op::EchoCurrentMainIsTarget, {double(index)})) {
                r.action(Op::EchoOperationFailure, {21.});
            }
        }
        r.action(Op::ClickRelative, {0.04, 0.41, 0.});
        if (!r.flag(Op::ReadEchoMainAttributeHeading)) {
            r.action(Op::EchoOperationFailure, {22.});
        }
        r.action(Op::Sleep, {0.8});
        r.action(Op::ClickRelative, {0.52, 0.71, 0.});
        if (!r.flag(Op::ReadEchoTargetOption)) {
            r.action(Op::EchoOperationFailure, {23.});
        }
        r.action(Op::Sleep, {0.1});
        r.action(Op::ClickEchoOperationText, {0.5});
        if (!r.flag(Op::ReadEchoAttributeConfirm)) {
            r.action(Op::EchoOperationFailure, {24.});
        }
        r.action(Op::ClickEchoOperationText, {2.});
        if (!r.flag(Op::ReadEchoReconstruct)) {
            r.action(Op::EchoOperationFailure, {25.});
        }
        r.action(Op::ClickEchoOperationText, {0.5});
        if (!r.flag(Op::ReadEchoReconstructResult)) {
            r.action(Op::EchoOperationFailure, {26.});
        }
        r.action(Op::BackEchoToBag);
        success += 1;
        if (r.flag(Op::HasInfo)) {
            r.action(Op::EchoSuccessInfo, {double(success)});
        }
    }
    r.action(Op::EchoOperationFailure, {27.});
    throw HostError{kHostError};
}

int echoMerge(const WorkflowRunner &r) {
    r.action(Op::CreateEchoOperationScope, {2.});
    r.action(Op::EnsureEchoOperationMain);
    r.action(Op::OpenEchoBag);
    if (!r.waitFor([&] { return !r.flag(Op::InTeam); }, 5.)) {
        r.action(Op::EchoOperationFailure, {28.});
    }
    r.action(Op::Sleep, {3.});
    if (!r.flag(Op::EchoMergePrompt)) {
        if (r.flag(Op::HasInfo)) {
            r.action(Op::EchoMergeNotEnoughInfo);
        }
        r.action(Op::EnsureEchoOperationMain);
        return 0;
    }
    r.action(Op::ConfirmEchoMergeDialog);
    r.action(Op::Sleep, {2.});
    r.action(Op::ClickRelative, {0.034, 0.293, 1.});
    r.action(Op::ClickRelative, {0.580, 0.911, 4.});
    r.action(Op::ClickEchoCentered, {0.602, 0.124, 0.5});
    r.action(Op::ClickEchoCentered, {0.520, 0.904, 2.});
    r.action(Op::ClickRelative, {0.041, 0.918, 1.});
    r.action(Op::ClickRelative, {0.826, 0.840, 0.5});
    r.action(Op::ClickRelative, {0.717, 0.204, 0.5});
    r.action(Op::ClickRelative, {0.041, 0.918, 0.5});
    int batches = 0;
    while (batches < 100) {
        r.action(Op::ClickRelative, {0.310, 0.915, 0.5});
        if (!r.waitFor([&] { return r.flag(Op::ReadEchoSelectAll); }, 5.)) {
            r.action(Op::EchoOperationFailure, {29.});
        }
        r.action(Op::ClickEchoSelectAll, {1.});
        if (!r.flag(Op::EchoMergeFullSelection)) {
            break;
        }
        r.action(Op::ClickRelative, {0.782, 0.910, 0.});
        r.action(Op::WaitEchoMergeResult);
        r.action(Op::Sleep, {3.});
        r.action(Op::ClickEchoCentered, {0.496, 0.972, 1.});
        batches += 1;
    }
    r.action(Op::EnsureEchoOperationMain);
    return batches;
}

} // namespace

bool runEcho(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
             std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::EchoRun:
        out[0] = double(echoRun(r, a[0] != 0.));
        return true;
    case WorkflowMethod::EchoCombatCheck:
        if (!r.flag(Op::EchoRealm) && r.flag(Op::EchoPickEchoOnly)) {
            r.action(Op::IncrementEchoDrops);
        }
        r.action(Op::CheckEchoRealm, {20.});
        out[0] = 1.;
        return true;
    case WorkflowMethod::EchoCombatEnd:
        out[0] = (!r.flag(Op::EchoHasHealthBar) && r.flag(Op::EchoDetectedDrops)) ? 1. : 0.;
        return true;
    case WorkflowMethod::EchoInteractions:
        echoInteractions(r);
        return true;
    case WorkflowMethod::EchoSingle:
        out[0] = double(echoSingle(r));
        return true;
    case WorkflowMethod::EchoRotationTargets:
        echoRotationTargets(r, int(a[0]), int(a[1]));
        return true;
    case WorkflowMethod::WeeklyMaterialReward:
        out[0] = weeklyMaterialReward(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::AwaitWeeklyMaterialReward:
        r.waitForInterval([&] { return r.flag(Op::ReadEchoWeeklyReward); }, 12., 0.2);
        return true;
    case WorkflowMethod::EchoTeleportEnabled:
        out[0] = r.flag(Op::EchoConfiguredTeleport) ? 1. : 0.;
        return true;
    case WorkflowMethod::EchoParameters:
        echoParameters(r);
        return true;
    case WorkflowMethod::EchoCheckRealm:
        echoCheckRealm(r, a[0]);
        return true;
    case WorkflowMethod::EchoBossLevel:
        echoBossLevel(r);
        return true;
    case WorkflowMethod::EchoEnterF:
        echoEnterF(r);
        return true;
    case WorkflowMethod::EchoSeekCondition:
        out[0] = echoSeekCondition(r, a[0] != 0.) ? 1. : 0.;
        return true;
    case WorkflowMethod::EchoSeekCombat:
        out[0] = a[1] != 0.
                     ? r.scalar(Op::WalkEchoSeekCombat, {a[0], a[2]})
                     : (r.waitForInterval([&] { return echoSeekCondition(r, false); }, a[0], 0.02)
                            ? 1.
                            : 0.);
        return true;
    case WorkflowMethod::EchoScrollInteract:
        echoScrollInteract(r);
        return true;
    case WorkflowMethod::EchoTreasureRestart:
        if (!r.flag(Op::EchoTreasureFound)) {
            return true;
        }
        out[0] = r.scalar(Op::WalkEchoTreasureRestart);
        return true;
    case WorkflowMethod::EchoTreasureHunt:
        echoTreasureHunt(r);
        return true;
    case WorkflowMethod::EchoChangeNight:
        r.action(Op::EchoEscape, {1.});
        r.action(Op::ClickRelative, {0.71, 0.96, 2.});
        r.action(Op::ClickRelative, {0.19, 0.14, 1.});
        for (int i = 0; i < 3; ++i) {
            r.action(Op::ClickRelative, {0.82, 0.53, 1.});
        }
        r.action(Op::ClickRelative, {0.52, 0.90, 6.});
        r.action(Op::EchoEscape, {1.});
        r.action(Op::EchoEscape, {1.});
        r.action(Op::StoreEchoLastNight, {r.now()});
        return true;
    case WorkflowMethod::EchoTeleport:
        echoTeleport(r);
        return true;
    case WorkflowMethod::EchoTeleportFound:
        out[0] = echoTeleportFound(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::EchoTeleportSeek:
        if (echoTeleportFound(r)) {
            out[0] = 1.;
            return true;
        }
        if (r.now() - r.scalar(Op::EchoLastCameraAt) >= 0.5) {
            r.action(Op::EchoMiddleClick, {0.01});
            r.action(Op::StoreEchoLastCameraAt, {r.now()});
        }
        return true;
    case WorkflowMethod::EchoNearestBoss:
        echoNearest(r);
        return true;
    case WorkflowMethod::EchoRecognizeBoss:
        echoRecognizeBoss(r);
        return true;
    case WorkflowMethod::EchoHeal:
        echoHeal(r);
        return true;
    case WorkflowMethod::EchoWeeklyCount:
        out[0] = echoWeeklyCount(r);
        return true;
    case WorkflowMethod::EchoStatNumber: {
        r.action(Op::NormalizeEchoNumberPercent);
        const auto parsed = r.call(Op::ParseEchoStatNumber);
        out[0] = (parsed[1] != 0. && std::isfinite(parsed[0])) ? parsed[0] : 0.;
        return true;
    }
    case WorkflowMethod::EchoFixedMain:
        r.action(Op::SimplifyEchoMain);
        for (int index = 0; index < 4; ++index) {
            r.action(Op::ReplaceEchoMainTerm, {double(index)});
        }
        return true;
    case WorkflowMethod::EchoNormalizeStat:
        echoNormalizeStat(r);
        return true;
    case WorkflowMethod::EchoPairStats:
        echoPairStats(r);
        return true;
    case WorkflowMethod::EchoEvaluateStats:
        evaluateEchoStats(r);
        return true;
    case WorkflowMethod::EchoMergeResult:
        out = r.call(Op::EchoMergeTextConfirmed);
        return true;
    case WorkflowMethod::EchoAwaitMerge: {
        bool confirmed = false;
        if (!r.waitForInterval(
                [&] {
                    if (r.flag(Op::ReadEchoMergeResult)) {
                        return true;
                    }
                    if (!confirmed) {
                        confirmed = r.flag(Op::EchoMergeSkipConfirm);
                    }
                    return false;
                },
                12., 0.2)) {
            r.action(Op::EchoStatsFailure);
        }
        return true;
    }
    case WorkflowMethod::EchoWaitText:
        echoWaitText(r, a[0]);
        return true;
    case WorkflowMethod::EchoCultivate:
        echoCultivate(r);
        return true;
    case WorkflowMethod::EchoZeroLevel:
        out[0] = echoZeroLevel(r, a[0] != 0.) ? 1. : 0.;
        return true;
    case WorkflowMethod::EchoEnterCultivate:
        echoEnterCultivate(r);
        return true;
    case WorkflowMethod::EchoBackToBag:
        echoBackToBag(r);
        return true;
    case WorkflowMethod::EchoMark:
        echoMark(r, a[0] != 0.);
        return true;
    case WorkflowMethod::EchoScreenshot:
        echoScreenshot(r);
        return true;
    case WorkflowMethod::EchoUpgrade:
        echoUpgrade(r);
        return true;
    case WorkflowMethod::EchoEnhance:
        out[0] = double(echoEnhance(r));
        return true;
    case WorkflowMethod::EchoChange:
        out[0] = double(echoChange(r));
        return true;
    case WorkflowMethod::EchoMerge:
        out[0] = double(echoMerge(r));
        return true;
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
