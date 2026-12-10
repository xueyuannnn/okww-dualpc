#include "workflow_cpp_common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

void nestTarget(const WorkflowRunner &r, double tab) {
    const auto scr = r.call(Op::NestScreen);
    const double w = scr[0];
    const double h = scr[1];
    if (tab < 0. || tab >= 4. || h <= 0.) {
        r.fail(300.);
    }
    const int count = int(r.scalar(Op::NestLineCount));
    for (int index = 0; index < count; ++index) {
        r.action(Op::NestLineMatches, {double(index)});
        while (r.flag(Op::NestMatchHasNext)) {
            const auto m = r.call(Op::NextNestMatch);
            const double current = m[0];
            const double maximum = m[1];
            if (current >= maximum ||
                (maximum != 24. && maximum != 36. && maximum != 48. && maximum != 41.)) {
                continue;
            }
            const auto geom = r.call(Op::NestLineGeometry, {double(index)});
            const double rounded = r.scalar(Op::PixelRound, {geom[0] / h / 0.02});
            r.action(Op::BuildNestKey, {tab, rounded});
            if (!r.flag(Op::NestUnreachable)) {
                r.action(Op::StoreNestTarget, {w * 0.9, geom[1] - geom[2] * 0.9, tab});
                return;
            }
        }
    }
}

void nestTab(const WorkflowRunner &r, double index) {
    r.action(Op::NestCategory, {index < 2. ? 0. : 1.});
    if (index == 1.) {
        r.action(Op::ClickRelative, {0.973, 0.8806, 1.});
    }
    if (index == 3.) {
        r.action(Op::ClickRelative, {3737. / 3840., 0.54, 1.});
    }
}

bool nestTravel(const WorkflowRunner &r) {
    r.waitFor([&] { return r.flag(Op::FindNestTravel, {0.7}); }, 1.);
    if (r.flag(Op::NestTravelExists)) {
        r.action(Op::ClickNestTravel, {1.});
        if (r.flag(Op::FindNestConfirm, {0.6})) {
            r.action(Op::ClickNestConfirm, {1.});
        }
    }
    if (r.flag(Op::NestTravelExists) && !r.flag(Op::NestTravelStillVisible, {0.7}) &&
        r.flag(Op::NestWaitTeam, {120., 0.})) {
        return true;
    }
    r.action(Op::MarkNestUnreachable);
    if (r.flag(Op::HasInfo)) {
        r.action(Op::NestSkippedInfo);
    }
    r.action(Op::Key, {0., 1.});
    return false;
}

bool capturedNotice(const WorkflowRunner &r) {
    r.action(Op::CapturedNoticeArea);
    for (int index = 0; index < 2; ++index) {
        if (r.flag(Op::CapturedNoticeFeature, {double(index), 0.6})) {
            r.action(Op::SetCaptured, {1.});
        }
    }
    return r.flag(Op::Captured);
}

std::array<double, 3> nestSeekTick(const WorkflowRunner &r, double last) {
    if (r.flag(Op::CombatActive)) {
        return {1., last, 0.};
    }
    if (r.now() - last >= 0.5) {
        r.action(Op::MiddleClick, {0.01});
        last = r.now();
    }
    return {0., last, 0.};
}

bool nestWaitCombat(const WorkflowRunner &r, double timeout) {
    double last = -1.;
    return r.waitForInterval(
        [&] {
            const auto observed = nestSeekTick(r, last);
            last = observed[1];
            return observed[0] != 0.;
        },
        timeout, 0.02);
}

bool nestWalkEcho(const WorkflowRunner &r) {
    return r.flag(Op::NestWalkInteract) && r.flag(Op::NestPick, {1.});
}

void nestFight(const WorkflowRunner &r) {
    r.action(Op::ClickNestTarget, {2.});
    if (!r.waitFor([&] { return r.flag(Op::FindNestInterface); }, 10.)) {
        r.fail(301.);
    }
    r.action(Op::Sleep, {0.5});
    bool team = r.flag(Op::NestInterfaceTeam);
    if (team) {
        r.action(Op::NavStartChallenge);
        r.flag(Op::NestWaitTeam, {120., 1.});
    } else {
        if (!nestTravel(r)) {
            return;
        }
        r.action(Op::Sleep, {1.});
    }
    bool engaged = false;
    for (int i = 0; i < 6; ++i) {
        if (r.flag(Op::NestInterfaceTeam)) {
            r.action(Op::NavStartChallenge);
            r.flag(Op::NestWaitTeam, {120., 1.});
            team = true;
        } else if (r.flag(Op::CombatActive)) {
            r.action(Op::Sleep, {0.3});
            if (r.flag(Op::CombatActive)) {
                engaged = true;
                break;
            }
        } else if (r.flag(Op::NestInteractVisible)) {
            r.action(Op::Key, {6., 1.});
        } else if (!r.flag(Op::NestWalkApproach)) {
            break;
        }
        r.action(Op::Sleep, {0.2});
    }
    if (!engaged) {
        r.action(Op::MarkNestUnreachable);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::NestSkippedInfo);
        }
        return;
    }
    double wait = 10.;
    for (int wave = 0; wave < 30; ++wave) {
        bool needFind = false;
        try {
            needFind = r.flag(Op::NestCombatRound, {wait});
        } catch (const HostError &) {
            if (r.scalar(Op::ExceptionKind) != 3.) {
                throw;
            }
            r.action(Op::ClearException);
            const double deaths = r.scalar(Op::NestDeaths) + 1.;
            r.action(Op::SetNestDeaths, {deaths});
            if (deaths >= 3.) {
                r.action(Op::MarkNestUnreachable);
            }
            if (r.flag(Op::HasInfo)) {
                r.action(Op::NestRecoveryInfo, {deaths});
            }
            return;
        }
        if (!r.flag(Op::CaptureOnly) && nestWaitCombat(r, 1.)) {
            continue;
        }
        const bool early = r.flag(Op::CaptureOnly) &&
                           (r.flag(Op::Captured) || r.waitFor([&] { return capturedNotice(r); }, 3.));
        if (!early) {
            r.action(Op::Sleep, {3.});
            bool dropped = needFind && nestWalkEcho(r);
            if (needFind && !dropped) {
                dropped = r.flag(Op::NestFindEcho, {30.});
                if (!dropped && !team) {
                    if (r.flag(Op::CombatActive)) {
                        r.action(Op::Sleep, {0.3});
                        if (r.flag(Op::CombatActive)) {
                            continue;
                        }
                    }
                    const double tab = r.scalar(Op::NestTargetTab);
                    if (tab >= 0.) {
                        r.action(Op::NavPrepareBook, {30.});
                        r.action(Op::OpenBossBook);
                        nestTab(r, tab);
                        r.action(Op::Sleep, {1.});
                        r.action(Op::ClickNestTarget, {2.});
                        if (r.waitFor([&] { return r.flag(Op::FindNestTravelProbe); }, 5.) &&
                            nestTravel(r)) {
                            r.action(Op::Sleep, {2.});
                            r.action(Op::NestRunForward, {2.});
                            dropped = nestWalkEcho(r) || r.flag(Op::NestFindEcho, {30.});
                        }
                    }
                }
            }
            const bool captured =
                r.flag(Op::Captured) || (r.flag(Op::CaptureOnly) && needFind && capturedNotice(r));
            r.action(Op::SetCaptured, {(captured || dropped) ? 1. : 0.});
        }
        if (r.flag(Op::CaptureOnly) || !nestWaitCombat(r, 3.)) {
            if (team) {
                r.action(Op::LeaveNest);
            }
            if (r.flag(Op::CaptureOnly) && !r.flag(Op::Captured)) {
                r.action(Op::MarkNestUnreachable);
            }
            r.action(Op::Sleep, {1.});
            return;
        }
        wait = 1.;
    }
    r.fail(303.);
}

bool nestCombatCheck(const WorkflowRunner &) { return true; }

bool nestRun(const WorkflowRunner &r, bool capture) {
    r.action(Op::NestTaskScope);
    r.action(Op::SetCaptureOnly, {capture ? 1. : 0.});
    r.action(Op::SetCaptured, {0.});
    r.action(Op::ClearUnreachableNests);
    r.action(Op::ClearNestDeaths);
    r.action(Op::InstallNestCombatCheck);
    try {
        if (!r.flag(Op::NavInWorld) && r.flag(Op::CompletedNest)) {
            r.action(Op::LeaveNest);
        }
        r.action(Op::RecoverStartingPopup);
        r.action(Op::NavPrepareBook, {30.});
        r.action(Op::ReadNestConfig, {r.flag(Op::NestSuppliedEmpty) ? 1. : 0.});
        if (r.scalar(Op::NestChoiceCount) == 0.) {
            r.action(Op::DefaultNestChoices);
        }
        std::array<int, 4> queue{};
        int size = 0;
        if (r.flag(Op::NestChoice, {0.})) {
            queue[size] = 0;
            queue[size + 1] = 1;
            size += 2;
        }
        if (r.flag(Op::NestChoice, {1.})) {
            queue[size] = 2;
            queue[size + 1] = 3;
            size += 2;
        }
        int front = 0;
        int visited = 0;
        while (front < size) {
            const double tab = double(queue[front]);
            const bool cap = r.flag(Op::CaptureOnly);
            r.action(Op::NestProgress, {cap ? 1. : 0., tab, double(visited)});
            r.action(Op::OpenBossBook);
            nestTab(r, tab);
            if (!r.flag(Op::ReadNextNestTarget, {tab})) {
                front += 1;
                continue;
            }
            const double attempts = r.scalar(Op::NestTargetAttempts) + 1.;
            r.action(Op::SetNestTargetAttempts, {attempts});
            if (attempts > 4.) {
                r.action(Op::MarkNestUnreachable);
                continue;
            }
            nestFight(r);
            visited += 1;
            if (r.flag(Op::CaptureOnly) && r.flag(Op::Captured)) {
                break;
            }
        }
        r.action(Op::NavEnsureMain, {30.});
    } catch (const HostError &) {
        r.action(Op::ClearException);
        r.action(Op::RestoreNestCombatCheck);
        r.action(Op::RethrowHandled);
        throw HostError{kHostError};
    }
    r.action(Op::RestoreNestCombatCheck);
    return r.flag(Op::Captured);
}

std::array<double, 3> gardenTurn(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::ReadGardenTurnText));
    for (int index = 0; index < count; ++index) {
        r.action(Op::AppendGardenTurnText, {double(index)});
    }
    r.action(Op::ParseGardenStage);
    r.action(Op::ParseGardenDay);
    if (!r.flag(Op::GardenStageExists) || !r.flag(Op::GardenDayExists)) {
        return {0., 0., 0.};
    }
    const auto values = r.call(Op::GardenTurnValues);
    return {1., values[0], values[1]};
}

std::array<double, 3> blessingControls(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::ReadBlessingText));
    r.action(Op::FindBlessingButton);
    for (int index = 0; index < count; ++index) {
        r.action(Op::AppendBlessingText, {double(index)});
    }
    if (r.flag(Op::ParseBlessingUses)) {
        return {1., r.scalar(Op::BlessingUsesValue), 0.};
    }
    return {0., 0., 0.};
}

bool useBlessing(const WorkflowRunner &r, bool open) {
    r.action(Op::ReadGardenTurn);
    if (!open) {
        if (!r.flag(Op::GardenCurrentTurnExists) || r.flag(Op::GardenCheckedTurnMatches)) {
            return false;
        }
        const double attempts = r.scalar(Op::GardenTurnAttempts);
        if (attempts >= 3.) {
            return false;
        }
        r.action(Op::SetGardenTurnAttempts, {attempts + 1.});
        r.action(Op::ClickRelative, {0.18, 0.785, 0.3});
        r.action(Op::Refresh);
    }
    r.action(Op::ReadBlessingControls);
    if (r.flag(Op::BlessingButtonExists) && r.flag(Op::BlessingUsesExists) &&
        r.scalar(Op::CurrentBlessingUses) > 0.) {
        r.action(Op::ClickBlessingButton, {0.3});
        r.action(Op::Refresh);
        r.action(Op::ReadAfterBlessingControls);
        if (!r.flag(Op::AfterBlessingButtonExists) ||
            (r.flag(Op::AfterBlessingUsesExists) &&
             r.scalar(Op::AfterBlessingUses) < r.scalar(Op::CurrentBlessingUses))) {
            r.action(Op::StoreGardenCheckedTurn);
            if (r.flag(Op::HasInfo)) {
                r.action(Op::BlessingUsedInfo);
            }
        }
    } else {
        if (r.flag(Op::BlessingUsesExists) && r.scalar(Op::CurrentBlessingUses) == 0.) {
            r.action(Op::StoreGardenCheckedTurn);
            if (r.flag(Op::HasInfo)) {
                r.action(Op::BlessingEmptyInfo);
            }
        }
        r.action(Op::ClickRelative, {0.5, 0.8, 0.2});
    }
    r.action(Op::SetBlessingOpen, {0.});
    return true;
}

bool maximizeSpeed(const WorkflowRunner &r) {
    if (r.now() - r.scalar(Op::SpeedChecked) < 30.) {
        return false;
    }
    const int count = int(r.scalar(Op::ReadGardenSpeedText));
    for (int index = 0; index < count; ++index) {
        r.action(Op::SelectGardenSpeedLine, {double(index)});
        if (r.flag(Op::GardenSpeedMax)) {
            r.action(Op::SetSpeedChecked, {r.now()});
            r.action(Op::SetSpeedAttempts, {0.});
            if (r.flag(Op::HasInfo)) {
                r.action(Op::GardenMaxSpeedInfo);
            }
            return false;
        }
        if (r.flag(Op::GardenSpeedMatches)) {
            const double attempts = r.scalar(Op::SpeedAttempts);
            if (attempts >= 6.) {
                r.action(Op::SetSpeedChecked, {r.now()});
                r.action(Op::SetSpeedAttempts, {0.});
                return false;
            }
            r.action(Op::ClickGardenSpeedLine, {double(index), 0.3});
            r.action(Op::SetSpeedAttempts, {r.scalar(Op::SpeedAttempts) + 1.});
            return true;
        }
    }
    return false;
}

void gardenBestFeature(const WorkflowRunner &r) {
    if (!r.flag(Op::InitialBlessingChecked)) {
        r.action(Op::SetInitialBlessingChecked, {1.});
        if (r.flag(Op::ReadInitialBlessingButton)) {
            r.action(Op::SetBlessingOpen, {1.});
        }
    }
    if (r.flag(Op::BlessingOpen)) {
        r.action(Op::UseGardenBlessing, {1.});
        return;
    }
    if (r.flag(Op::ReadModernGardenReward)) {
        if (r.flag(Op::ModernGardenChoice)) {
            r.action(Op::Sleep, {0.3});
            r.action(Op::Refresh);
            r.action(Op::ReloadGardenRewardResult);
        } else {
            r.action(Op::StoreModernGardenReward);
        }
        return;
    }
    const int names = int(r.scalar(Op::ReadGardenTemplateNames));
    for (int index = 0; index < names; ++index) {
        if (!r.flag(Op::GardenTemplateName, {double(index)})) {
            continue;
        }
        const double kind = r.scalar(Op::GardenTemplateKind, {double(index)});
        if (kind == 0. || kind == 1.) {
            continue;
        }
        r.action(Op::AppendGardenTemplateMatches, {double(index), kind == 2. ? 0.4 : 0.002});
    }
    const int count = int(r.scalar(Op::GardenFeatureMatchCount));
    for (int priority = 0; priority < 2; ++priority) {
        for (int index = 0; index < count; ++index) {
            if (r.flag(Op::GardenFeaturePriority, {double(index), double(priority)}) &&
                (!r.flag(Op::GardenFeatureTargetExists) ||
                 r.scalar(Op::GardenFeatureConfidence, {double(index)}) >
                     r.scalar(Op::GardenTargetConfidence))) {
                r.action(Op::SelectGardenFeatureTarget, {double(index)});
            }
        }
        if (r.flag(Op::GardenFeatureTargetExists)) {
            break;
        }
    }
    if (!r.flag(Op::GardenFeatureTargetExists)) {
        for (int index = 0; index < count; ++index) {
            if (!r.flag(Op::GardenFeatureTargetExists) ||
                r.scalar(Op::GardenFeatureConfidence, {double(index)}) >
                    r.scalar(Op::GardenTargetConfidence)) {
                r.action(Op::SelectGardenFeatureTarget, {double(index)});
            }
        }
    }
    if (r.flag(Op::GardenFeatureTargetExists)) {
        const double kind = r.scalar(Op::GardenFeatureTargetKind);
        if (kind == 0. || kind == 1.) {
            r.action(Op::OpenGardenShop);
            return;
        }
        if (kind == 2. && (r.flag(Op::MaximizeGardenSpeed) || r.flag(Op::UseGardenBlessing, {0.}))) {
            return;
        }
    }
    r.action(Op::StoreGardenFeatureTarget);
}

bool gardenActive(const WorkflowRunner &r) {
    r.action(Op::Refresh);
    if (r.flag(Op::GardenActiveFeatures, {0.85})) {
        return true;
    }
    if (r.flag(Op::GardenActiveReward)) {
        return true;
    }
    if (r.flag(Op::GardenActiveBlessing)) {
        r.action(Op::SetBlessingOpen, {1.});
        return true;
    }
    const int count = int(r.scalar(Op::ReadGardenActiveText));
    for (int index = 0; index < count; ++index) {
        r.action(Op::AppendGardenActiveText, {double(index)});
    }
    return r.flag(Op::GardenActiveHeading) && r.flag(Op::GardenActiveStage);
}

bool exitFinishedGarden(const WorkflowRunner &r) {
    const auto finish = r.call(Op::ReadGardenFinishButtons);
    if (finish[0] == 0. || finish[1] == 0.) {
        return false;
    }
    r.action(Op::Sleep, {2.});
    r.action(Op::ClickGardenBack, {1.});
    if (r.waitFor([&] { return r.flag(Op::FindGardenStart); }, 5.)) {
        r.action(Op::Key, {0., 1.});
    }
    return true;
}

void gardenLoop(const WorkflowRunner &r) {
    r.action(Op::ResetGardenCheckedTurn);
    r.action(Op::ClearGardenTurnAttempts);
    r.action(Op::SetInitialBlessingChecked, {0.});
    r.action(Op::SetSpeedChecked, {-1e12});
    const double deadline = r.now() + 3600.;
    double lastAction = r.now();
    const bool remote = r.flag(Op::GardenRemoteCapture);
    for (;;) {
        if (r.now() > deadline || r.now() - lastAction > 180.) {
            r.fail(501.);
        }
        r.action(Op::Sleep, {0.1});
        if (remote && exitFinishedGarden(r)) {
            return;
        }
        r.action(Op::ReadBestGardenFeature);
        r.action(Op::Sleep, {0.2});
        if (r.flag(Op::BestGardenFeatureExists)) {
            lastAction = r.now();
            if (r.flag(Op::HasInfo)) {
                r.action(Op::BestGardenFeatureInfo);
            }
            const double kind = r.scalar(Op::BestGardenFeatureKind);
            if (kind == 0.) {
                r.action(Op::Sleep, {1.});
                if (r.flag(Op::FindGardenGold, {0.9}) || r.flag(Op::FindGardenPurple, {0.9})) {
                    r.action(Op::ClickGardenRewardTier, {1.});
                } else {
                    r.action(Op::ClickRelative, {0.5, 0.2, 1.});
                }
                r.action(Op::ClickGardenFixedFeature, {0., 1.});
                continue;
            }
            if (kind == 1.) {
                if (r.scalar(Op::ReadGardenNotInterested, {0.4}) > 0.) {
                    r.action(Op::ClickLastGardenNotInterested, {1.});
                    if (remote &&
                        r.waitForInterval([&] { return r.flag(Op::FindGardenEventConfirm); }, 6.,
                                          0.25)) {
                        r.action(Op::ClickGardenEventConfirm, {1.});
                    }
                }
                if (!remote) {
                    r.action(Op::ClickGardenFixedFeature, {1., 1.});
                }
                continue;
            }
            if (kind == 2.) {
                r.action(Op::ClickRelative, {965. / 1920., 860. / 1080., 2.});
                r.action(Op::ClickRelative, {700. / 1920., 666. / 1080., 2.});
                r.action(Op::ClickRelative, {1600. / 1920., 900. / 1080., 2.});
            }
            r.action(Op::ClickBestGardenFeature, {1.});
        } else {
            if (!remote && exitFinishedGarden(r)) {
                return;
            }
            r.action(Op::Sleep, {0.2});
        }
    }
}

void openWeekly(const WorkflowRunner &r) {
    bool opened = false;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (opened) {
            break;
        }
        r.action(Op::OpenGardenWeeklyBook);
        opened = r.waitForInterval([&] { return r.flag(Op::ReadGardenWeeklyProgress); }, 6., 0.3);
        if (!opened && r.flag(Op::HasInfo)) {
            r.action(Op::GardenWeeklyRetryInfo, {double(attempt + 1)});
        }
    }
    if (!opened) {
        r.action(Op::InvokeGardenWeeklyFailure, {0.});
        throw HostError{kHostError};
    }
    r.action(Op::ClickRelative, {0.927, 0.893, 3.});
    r.action(Op::ClickRelative, {0.927, 0.893, 2.});
}

void gardenRunLoop(const WorkflowRunner &r) {
    const int retries =
        r.flag(Op::RecoveryEnabled) ? std::clamp(int(r.scalar(Op::RecoveryLimit)), 1, 10) : 0;
    int attempt = 0;
    for (;;) {
        try {
            r.action(Op::RunGardenLoop);
            return;
        } catch (const HostError &) {
        }
        if (r.scalar(Op::ExceptionKind) != 2. || attempt >= retries) {
            throw HostError{kHostError};
        }
        r.action(Op::ClearException);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::GardenLoopRetryInfo, {double(attempt + 1), double(retries)});
        }
        r.action(Op::Sleep, {0.5});
        attempt += 1;
    }
}

void gardenRun(const WorkflowRunner &r) {
    r.action(Op::GardenTaskScope);
    if (r.flag(Op::IsGardenActive)) {
        r.action(Op::RunGardenLoopWithRetries);
    }
    r.action(Op::NavPrepareBook, {30.});
    for (int round = 0; round < 50; ++round) {
        r.action(Op::OpenGardenWeekly);
        r.waitFor([&] { return r.flag(Op::ReadGardenWeeklyProgress); }, 5.);
        if (!r.flag(Op::GardenProgressExists)) {
            r.action(Op::InvokeGardenWeeklyFailure, {1.});
            throw HostError{kHostError};
        }
        const double progress = r.scalar(Op::GardenProgressValue);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::GardenPointsInfo, {progress});
        }
        if (progress >= 6000.) {
            return;
        }
        r.action(Op::ClickRelative, {0.246, 0.486, 1.});
        r.action(Op::RunGardenLoopWithRetries);
    }
    r.fail(502.);
}

std::array<double, 3> gardenMoney(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::ReadGardenMoneyText));
    int valid = 0;
    double value = 0.;
    for (int index = 0; index < count; ++index) {
        if (r.flag(Op::GardenMoneyMatches, {double(index)})) {
            const auto mv = r.call(Op::GardenMoneyValue, {double(index)});
            if (mv[1] != 0.) {
                valid += 1;
                value = mv[0];
            }
        }
    }
    return {valid == 1 ? 1. : 0., value, 0.};
}

void gardenInventory(const WorkflowRunner &r) {
    const auto sz = r.call(Op::ImageSize);
    const double w = sz[0];
    const double h = sz[1];
    for (int row = 0; row < 2; ++row) {
        const int cols = (row == 0) ? 6 : 2;
        for (int column = 0; column < cols; ++column) {
            const double x = 0.198 + 0.080 * double(column);
            const double y = 0.302 + 0.191 * double(row);
            const int count = int(r.scalar(Op::ReadGardenItemPrices,
                                           {x + 0.006, 0.372 + 0.191 * double(row), x + 0.032,
                                            0.400 + 0.191 * double(row), 0.75}));
            int prices = 0;
            double price = 0.;
            for (int index = 0; index < count; ++index) {
                if (r.flag(Op::GardenItemPriceMatches, {double(index)})) {
                    const double n = r.scalar(Op::GardenItemPrice);
                    if (n > 0.) {
                        prices += 1;
                        price = n;
                    }
                }
            }
            const double left = r.scalar(Op::PixelRound, {(x + 0.012) * w});
            const double top = r.scalar(Op::PixelRound, {(y - 0.077) * h});
            const double right = r.scalar(Op::PixelRound, {(x + 0.045) * w});
            const double bottom = r.scalar(Op::PixelRound, {(y - 0.005) * h});
            const bool recommended =
                r.scalar(Op::GardenItemRecommendation,
                         {left, top, right - left, bottom - top, w / 1920. * 0.72}) >= 0.88;
            if (prices != 1 && !recommended) {
                continue;
            }
            const double bx = r.scalar(Op::PixelRound, {(x - 0.018) * w});
            const double by = r.scalar(Op::PixelRound, {(y - 0.03) * h});
            const double bw = r.scalar(Op::PixelRound, {0.036 * w});
            const double bh = r.scalar(Op::PixelRound, {0.06 * h});
            r.action(Op::AppendGardenItem,
                     {double(row * 6 + column), prices == 1 ? 1. : 0., price,
                      recommended ? 1. : 0., bx, by, bw, bh});
        }
    }
}

bool gardenWaitPurchase(const WorkflowRunner &r, double before, double price) {
    for (int i = 0; i < 12; ++i) {
        r.action(Op::Refresh);
        const auto current = r.call(Op::ReadGardenBalance);
        if (current[0] != 0. && current[1] < before) {
            return current[1] == before - price;
        }
        if (r.flag(Op::ReadGardenReceipt) && r.flag(Op::GardenReceiptConfirm)) {
            r.action(Op::ClickGardenReceipt, {0.3});
        } else {
            r.action(Op::Sleep, {0.2});
        }
    }
    return false;
}

double gardenShop(const WorkflowRunner &r) {
    int purchased = 0;
    double confirmedBalance = -1.;
    bool hasConfirmedBalance = false;
    const double reserve = (std::max)(0., r.scalar(Op::GardenShopReserve));
    r.action(Op::Sleep, {0.4});
    for (int attempt = 0; attempt < 30; ++attempt) {
        r.action(Op::Refresh);
        auto balance = r.call(Op::ReadGardenBalance);
        if (hasConfirmedBalance && balance[0] != 0. && balance[1] != confirmedBalance) {
            r.action(Op::Sleep, {0.15});
            r.action(Op::Refresh);
            balance = r.call(Op::ReadGardenBalance);
            if (balance[0] == 0. || balance[1] != confirmedBalance) {
                break;
            }
        }
        if (balance[0] == 0. || balance[1] <= reserve) {
            break;
        }
        const int count = int(r.scalar(Op::ReadGardenInventory));
        for (int index = 0; index < count; ++index) {
            if (!r.flag(Op::GardenItemSkipped, {double(index)})) {
                r.action(Op::AppendAvailableGardenItem, {double(index)});
            }
        }
        if (r.scalar(Op::AffordableGardenInventory, {balance[1] - reserve}) == 0.) {
            break;
        }
        r.action(Op::SelectGardenShopItem);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::GardenShopItemInfo, {balance[1], reserve});
        }
        r.action(Op::ClickGardenShopItem, {0.5});
        for (int read = 0; read < 3; ++read) {
            r.action(Op::Refresh);
            r.action(Op::ReadGardenPurchaseDetail);
            if (r.flag(Op::GardenDetailSold) ||
                (r.flag(Op::GardenDetailBuy) && r.flag(Op::GardenDetailPrice) &&
                 (!r.flag(Op::GardenSelectedItemPrice) || r.flag(Op::GardenDetailPriceMatches)))) {
                break;
            }
            r.action(Op::ClearGardenDetailBuy);
            r.action(Op::ClearGardenDetailPrice);
            r.action(Op::Sleep, {0.2});
        }
        if (r.flag(Op::GardenDetailSold) ||
            (r.flag(Op::GardenDetailPrice) &&
             r.scalar(Op::GardenDetailPriceValue) > balance[1] - reserve)) {
            r.action(Op::SkipSelectedGardenItem);
            continue;
        }
        if (!r.flag(Op::GardenDetailBuy) || !r.flag(Op::GardenDetailPrice)) {
            if (r.flag(Op::GardenSelectedItemRecommended)) {
                break;
            }
            r.action(Op::SkipSelectedGardenItem);
            continue;
        }
        const auto detailBalance = r.call(Op::ReadGardenBalance);
        if (detailBalance[0] == 0. || detailBalance[1] != balance[1]) {
            break;
        }
        const double price = r.scalar(Op::GardenDetailPriceValue);
        r.action(Op::ClickGardenDetailBuy, {0.4});
        if (!r.flag(Op::WaitGardenPurchase, {balance[1], price})) {
            hasConfirmedBalance = false;
            if (r.flag(Op::HasInfo)) {
                r.action(Op::UnverifiedGardenPurchaseInfo);
            }
            break;
        }
        purchased += 1;
        hasConfirmedBalance = true;
        confirmedBalance = balance[1] - price;
        r.action(Op::SkipSelectedGardenItem);
    }
    r.action(Op::FinalGardenBalance, {hasConfirmedBalance ? confirmedBalance : -1.});
    if (r.flag(Op::FindGardenShopClose, {0.82})) {
        r.action(Op::ClickGardenShopClose, {0.3});
    }
    if (r.flag(Op::HasInfo)) {
        r.action(Op::GardenShopSummary, {double(purchased), reserve});
    }
    return double(purchased);
}

void rewardChoice(const WorkflowRunner &r) {
    r.action(Op::ReadGardenRewardButtons);
    if (!r.flag(Op::FindGardenRewardConfirm) || !r.flag(Op::HasGardenRewardSkip)) {
        return;
    }
    const int count = int(r.scalar(Op::ReadGardenRewardLabels));
    std::vector<int> ys;
    ys.reserve(size_t(count));
    for (int index = 0; index < count; ++index) {
        if (r.flag(Op::GardenLabelIsEcho, {double(index)})) {
            ys.push_back(int(r.scalar(Op::GardenLabelY, {double(index)})));
        }
    }
    if (ys.size() < 2) {
        return;
    }
    r.action(Op::PrepareGardenGreenRegion);
    const double selected = r.scalar(Op::GardenSelectedGreenPixels);
    const double area = r.scalar(Op::GardenGreenRegionArea);
    if (selected / area > 0.003) {
        r.action(Op::StoreGardenRewardConfirm);
        return;
    }
    std::sort(ys.begin(), ys.end());
    const int y = (ys.size() % 2 == 1) ? ys[ys.size() / 2]
                                       : ((ys[ys.size() / 2 - 1] + ys[ys.size() / 2]) / 2);
    const auto sz = r.call(Op::ImageSize);
    const double w = sz[0];
    const double h = sz[1];
    r.action(Op::ReadPreferredGardenStyle);
    for (int index = 0; index < 3; ++index) {
        const double i = double(index);
        const double x = r.scalar(Op::PixelRound, {w * (0.335 + 0.235 * i)});
        const double bw = r.scalar(Op::PixelRound, {w * 0.035});
        const double bh = r.scalar(Op::PixelRound, {h * 0.028});
        r.action(Op::GardenCardBox, {x, double(y), bw, bh});
        const int left = int(x - 0.06 * w);
        const int right = int(x + 0.06 * w);
        const int top = int(double(y) - 0.13 * h);
        const int bottom = int(double(y) + 0.01 * h);
        const bool recommended =
            r.scalar(Op::GardenCardRecommendation,
                     {double(left), double(top), double(right - left), double(bottom - top),
                      w / 1920.}) >= 0.88;
        r.action(Op::ClearGardenCardText);
        for (int label = 0; label < count; ++label) {
            const auto geom = r.call(Op::GardenLabelGeometry, {double(label)});
            if (geom[0] <= 0.23 * w && geom[1] >= (0.15 + 0.235 * i) * w &&
                geom[1] <= (0.39 + 0.235 * i) * w) {
                r.action(Op::AppendGardenCardText, {double(label)});
            }
        }
        const double rarity = r.scalar(Op::GardenCardRarity);
        const bool preferred = !r.flag(Op::GardenStyleEmpty) && r.flag(Op::GardenCardMatchesStyle);
        r.action(Op::AppendGardenCard,
                 {i, rarity, recommended ? 1. : 0., preferred ? 1. : 0.});
    }
    const double index = r.scalar(Op::SelectGardenCard);
    r.action(Op::CopyChosenGardenCard, {index});
    bool preferred = false;
    for (int i = 0; i < 3; ++i) {
        if (r.flag(Op::GardenCardPreferred, {double(i)})) {
            preferred = true;
            break;
        }
    }
    r.action(Op::NameChosenGardenCard, {preferred ? 1. : 0.});
    if (r.flag(Op::HasInfo)) {
        for (int i = 0; i < 3; ++i) {
            r.action(Op::AppendGardenCardRank, {double(i)});
        }
        r.action(Op::PublishGardenCardRank, {index});
    }
    r.action(Op::StoreChosenGardenCard);
}

bool gardenPointsComplete(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::GardenLineCount));
    for (int index = 0; index < count; ++index) {
        r.action(Op::AppendGardenLine, {double(index)});
    }
    if (r.flag(Op::GardenCompleteBanner)) {
        return true;
    }
    r.action(Op::StartGardenPointMatches);
    while (r.flag(Op::GardenPointHasNext)) {
        const auto m = r.call(Op::NextGardenPointMatch);
        if (m[0] == 6000. && m[1] == 6000.) {
            return true;
        }
    }
    return false;
}

double gardenRarity(const WorkflowRunner &r, const double *a) {
    const int x = (std::max)(0, int(a[0] - 0.07 * a[2]));
    const int right = (std::max)(0, int(a[0] - 0.015 * a[2]));
    const int y = (std::max)(0, int(a[1] - 0.015 * a[3]));
    const int bottom = (std::min)(int(a[3]), int(a[1] + 0.04 * a[3]));
    r.action(Op::RarityArea, {double(x), double(y), double(right - x), double(bottom - y)});
    if (r.flag(Op::GardenAreaEmpty)) {
        return 0.;
    }
    r.action(Op::RarityHsv);
    return r.scalar(Op::RarityPixels);
}

double recommendation(const WorkflowRunner &r, double scale) {
    r.action(Op::ClipRecommendationArea);
    if (r.flag(Op::BadgeEmpty) || r.flag(Op::GardenAreaEmpty)) {
        return 0.;
    }
    r.action(Op::RecommendationGray);
    double best = 0.;
    for (double adjustment : {0.85, 1., 1.1}) {
        const auto sz = r.call(Op::BadgeSize);
        const double w = (std::max)(1., r.scalar(Op::PixelRound, {sz[0] * scale * adjustment}));
        const double h = (std::max)(1., r.scalar(Op::PixelRound, {sz[1] * scale * adjustment}));
        r.action(Op::ResizeRecommendation, {w, h});
        const auto gsz = r.call(Op::RecommendationGraySize);
        if (gsz[1] < h || gsz[0] < w) {
            continue;
        }
        const double maximum = r.scalar(Op::RecommendationMaximum);
        if (std::isfinite(maximum)) {
            best = (std::max)(best, maximum);
        }
    }
    return best;
}

void purchaseControls(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::GardenLineCount));
    int prices = 0;
    double last = 0.;
    for (int index = 0; index < count; ++index) {
        r.action(Op::SelectPurchaseLine, {double(index)});
        if (r.flag(Op::SoldPurchaseLine)) {
            r.action(Op::SetPurchaseSold);
        }
        if (r.flag(Op::MergedPurchaseLine)) {
            r.action(Op::StorePurchaseButton, {double(index)});
            last = r.scalar(Op::MergedPurchasePrice);
            prices += 1;
        } else if (r.flag(Op::IsPurchaseButton)) {
            r.action(Op::StorePurchaseButton, {double(index)});
        } else if (r.flag(Op::IsPurchaseNumber)) {
            last = r.scalar(Op::PurchaseNumber);
            prices += 1;
        }
    }
    if (prices == 1 && last > 0.) {
        r.action(Op::StorePurchasePrice, {last});
    }
}

std::array<double, 3> weeklyPoints(const WorkflowRunner &r) {
    r.action(Op::PrepareWeeklyAreas);
    const int count = int(r.scalar(Op::GardenLineCount));
    for (int index = 0; index < count; ++index) {
        if (r.flag(Op::WeeklyOverviewContains, {double(index)})) {
            r.action(Op::AppendWeeklyLocal, {double(index)});
        }
    }
    if (r.flag(Op::WeeklyLocalComplete)) {
        return {1., 6000., 0.};
    }
    const int localCount = int(r.scalar(Op::WeeklyLocalCount));
    for (int index = 0; index < localCount; ++index) {
        if (!r.flag(Op::WeeklyCounterContains, {double(index)})) {
            continue;
        }
        if (r.flag(Op::WeeklyIntegerMatches, {double(index)})) {
            const auto iv = r.call(Op::WeeklyIntegerValue);
            if (iv[1] != 0. && iv[0] <= 6000.) {
                return {1., iv[0], 0.};
            }
        }
    }
    for (int index = 0; index < localCount; ++index) {
        r.action(Op::AppendWeeklyLocalText, {double(index)});
    }
    r.action(Op::StartGardenPointMatches);
    while (r.flag(Op::GardenPointHasNext)) {
        const auto m = r.call(Op::NextGardenPointMatch);
        if (m[1] == 6000. && m[0] >= 0. && m[0] <= 6000.) {
            return {1., m[0], 0.};
        }
    }
    return {0., 0., 0.};
}

std::array<double, 3> weeklyProgress(const WorkflowRunner &r) {
    r.action(Op::ReadWeeklyHeading);
    const bool weekly = r.flag(Op::IsWeeklyHeading);
    r.action(Op::ReadWeeklyStrip);
    r.action(Op::PrepareWeeklyOverview);
    const int count = int(r.scalar(Op::GardenLineCount));
    for (int index = 0; index < count; ++index) {
        if (r.flag(Op::WeeklyOverviewContains, {double(index)})) {
            r.action(Op::AppendWeeklyLocal, {double(index)});
        }
    }
    const bool label = r.flag(Op::HasWeeklyCounterLabel) || r.flag(Op::WeeklyLocalComplete);
    const int headingCount = int(r.scalar(Op::WeeklyHeadingCount));
    for (int index = 0; index < headingCount; ++index) {
        r.action(Op::AppendWeeklyHeadingJson, {double(index)});
    }
    const int stripCount = int(r.scalar(Op::GardenLineCount));
    for (int index = 0; index < stripCount; ++index) {
        r.action(Op::AppendWeeklyStripJson, {double(index)});
    }
    r.action(Op::StoreWeeklyObservation, {weekly ? 1. : 0., label ? 1. : 0.});
    if (!weekly || !label) {
        return {0., 0., 0.};
    }
    const auto result = r.call(Op::ReadWeeklyPoints);
    if (result[0] != 0.) {
        r.action(Op::StoreWeeklyProgress, {result[1]});
    }
    return result;
}

} // namespace

bool runNightmare(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                  std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::NextNestTarget:
        nestTarget(r, a[0]);
        return true;
    case WorkflowMethod::NestTab:
        nestTab(r, a[0]);
        return true;
    case WorkflowMethod::NestTravel:
        out[0] = nestTravel(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::NestCapturedNotice:
        out[0] = capturedNotice(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::NestSeekTick:
        out = nestSeekTick(r, a[0]);
        return true;
    case WorkflowMethod::NestWaitCombat:
        out[0] = nestWaitCombat(r, a[0]) ? 1. : 0.;
        return true;
    case WorkflowMethod::NestWalkEcho:
        out[0] = nestWalkEcho(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::NestFight:
        nestFight(r);
        return true;
    case WorkflowMethod::NestRun:
        out[0] = nestRun(r, a[0] != 0.) ? 1. : 0.;
        return true;
    case WorkflowMethod::NestCombatCheck:
        out[0] = nestCombatCheck(r) ? 1. : 0.;
        return true;
    default:
        return false;
    }
}

bool runGarden(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
               std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::GardenTurn:
        out = gardenTurn(r);
        return true;
    case WorkflowMethod::GardenBlessingControls:
        out = blessingControls(r);
        return true;
    case WorkflowMethod::GardenUseBlessing:
        out[0] = useBlessing(r, a[0] != 0.) ? 1. : 0.;
        return true;
    case WorkflowMethod::GardenMaxSpeed:
        out[0] = maximizeSpeed(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::GardenBestFeature:
        gardenBestFeature(r);
        return true;
    case WorkflowMethod::GardenActive:
        out[0] = gardenActive(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::GardenLoop:
        gardenLoop(r);
        return true;
    case WorkflowMethod::GardenOpenWeekly:
        openWeekly(r);
        return true;
    case WorkflowMethod::GardenWeeklyFailure:
        if (r.flag(Op::HasGardenDiagnostic)) {
            r.action(Op::EmitGardenWeeklyDiagnostic);
        }
        r.fail(503.);
    case WorkflowMethod::GardenRunLoop:
        gardenRunLoop(r);
        return true;
    case WorkflowMethod::GardenRun:
        gardenRun(r);
        return true;
    case WorkflowMethod::GardenMoney:
        out = gardenMoney(r);
        return true;
    case WorkflowMethod::GardenInventory:
        gardenInventory(r);
        return true;
    case WorkflowMethod::GardenWaitPurchase:
        out[0] = gardenWaitPurchase(r, a[0], a[1]) ? 1. : 0.;
        return true;
    case WorkflowMethod::GardenShop:
        out[0] = gardenShop(r);
        return true;
    case WorkflowMethod::GardenRewardChoice:
        rewardChoice(r);
        return true;
    case WorkflowMethod::PreferredGardenStyle:
        if (r.flag(Op::PreferredStyleCustom)) {
            r.action(Op::CustomGardenStyle);
        } else {
            r.action(Op::MappedGardenStyle);
        }
        return true;
    case WorkflowMethod::GardenPointsComplete:
        out[0] = gardenPointsComplete(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::GardenRarity:
        out[0] = gardenRarity(r, a);
        return true;
    case WorkflowMethod::RecommendationScore:
        out[0] = recommendation(r, a[0]);
        return true;
    case WorkflowMethod::GardenPurchaseControls:
        purchaseControls(r);
        return true;
    case WorkflowMethod::GardenWeeklyPoints:
        out = weeklyPoints(r);
        return true;
    case WorkflowMethod::GardenInitialize: {
        r.action(Op::ReadGardenBadge);
        const auto sz = r.call(Op::GardenBadgeImageSize);
        if (sz[0] < 41. || sz[1] < 42.) {
            r.fail(500.);
        }
        r.action(Op::ExtractGardenBadge);
        return true;
    }
    case WorkflowMethod::GardenWeeklyProgress:
        out = weeklyProgress(r);
        return true;
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
