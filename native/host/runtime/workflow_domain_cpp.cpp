#include "workflow_cpp_common.hpp"
#include "rust_core.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

namespace okww::rust::cpp_wf {
namespace {

int32_t restartStep(Restart &s, int32_t kind, bool hud, bool realm) {
    if (kind < 0 || kind > 3) return 5;
    if (kind != 0) {
        if (s.requested != 0 && kind == 2 && s.pending < 4) {
            s.pending += 1;
            return 1;
        }
        s.actions[kind - 1] += 1;
        if (s.actions[kind - 1] > 3) return 5;
        if (kind == 1) {
            s.requested = 0;
            s.loading = 0;
        } else {
            s.requested = 1;
            s.pending = 0;
        }
        return 3;
    }
    if (s.requested != 0) {
        if (!hud) {
            s.loading = 1;
        } else if (s.loading != 0 && realm) {
            return 4;
        }
    } else if (hud) {
        s.actions[3] += 1;
        if (s.actions[3] > 3) return 5;
        return 2;
    }
    return 0;
}

int32_t domainCost(double kind) { return kind == 0. ? 60 : 40; }

int32_t domainLimit(const WorkflowRunner &r, int32_t requested, int32_t total, int32_t cost) {
    if (requested < 0 || requested > 100000 || cost <= 0) r.fail(100.);
    if (total < 0) r.fail(101.);
    return std::min(requested, total / cost);
}

void domainEnter(const WorkflowRunner &r, double kind) {
    if (kind == 0.) {
        r.action(WorkflowOp::NavCategory, {0.});
        const double serial = r.scalar(WorkflowOp::FarmEntrySerial, {0.});
        r.action(WorkflowOp::NavFarmEntry, {0., serial});
    } else if (kind == 1.) {
        r.action(WorkflowOp::NavCategory, {1.});
        const double serial = r.scalar(WorkflowOp::FarmEntrySerial, {1.});
        r.action(WorkflowOp::NavFarmEntry, {1., serial});
    } else {
        r.action(WorkflowOp::NavCategory, {2.});
        const double index = r.scalar(WorkflowOp::MaterialKind);
        r.action(WorkflowOp::NavFarmEntry, {2., 3. - index});
    }
    r.action(WorkflowOp::NavStartChallenge, {kind});
    r.action(WorkflowOp::NavWaitTeam, {kind == 0. ? 120. : 100.});
    r.action(WorkflowOp::Sleep, {1.});
}

void domainNext(const WorkflowRunner &r, double kind) {
    if (kind == 0.) {
        if (r.flag(WorkflowOp::FarmRechallengeButton)) {
            r.action(WorkflowOp::ClickFarmRechallenge, {0.2});
        } else {
            r.action(WorkflowOp::ClickDomainAnchor, {0., 0.2});
        }
        r.waitFor([&] { return r.flag(WorkflowOp::SkipConfirm); }, 3.);
    } else {
        r.action(WorkflowOp::ClickRelative, {0.68, 0.84, 1.});
        if (r.waitFor([&] { return r.flag(WorkflowOp::FindFarmConfirm, {0.6}); }, 2.)) {
            r.action(WorkflowOp::ClickRelative, {0.49, 0.55, 0.5});
            r.action(WorkflowOp::ClickFarmConfirm, {0., 0.5});
            if (r.waitFor([&] { return r.flag(WorkflowOp::FindFarmConfirm, {0.6}); }, 1.)) {
                r.action(WorkflowOp::ClickFarmConfirm, {1., 0.5});
            }
        }
    }
    r.action(WorkflowOp::NavWaitTeam, {120.});
    r.action(WorkflowOp::Sleep, {1.});
}

void domainLeave(const WorkflowRunner &r, double kind) {
    if (kind == 0.) {
        r.action(WorkflowOp::ClickDomainAnchor, {1., 0.8});
    } else {
        r.action(WorkflowOp::ClickRelative, {0.42, 0.84, 0.8});
    }
    r.action(WorkflowOp::NavEnsureMain, {120.});
}

void domainRun(const WorkflowRunner &r, double kind, bool counted) {
    r.action(WorkflowOp::DomainTaskScope, {kind, double(counted ? 1 : 0), 0.});
    r.action(WorkflowOp::RecoverStartingPopup);
    r.action(WorkflowOp::NavPrepareBook, {180.});
    r.action(WorkflowOp::Sleep, {0.5});
    r.action(WorkflowOp::ReadFarmConfig);
    int32_t mustUse = 0;
    if (counted) {
        const int32_t requested = int32_t(r.scalar(WorkflowOp::FarmRequested, {kind}));
        if (requested <= 0) return;
        r.action(WorkflowOp::OpenBossBook, {1.});
        const auto stamina = r.call(WorkflowOp::ReadStamina);
        const int32_t cost = domainCost(kind);
        mustUse = domainLimit(r, requested, int32_t(stamina[2]), cost) * cost;
        if (mustUse == 0) {
            r.action(WorkflowOp::NavEnsureMain, {30.});
            r.action(WorkflowOp::StoreFarmResult, {0., 0., 0., 1.});
            return;
        }
    }
    r.action(WorkflowOp::CallFarm, {kind, double(mustUse), double(counted ? 1 : 0)});
}

bool tacetRoundStillRunning(const WorkflowRunner &r, bool afterApproachFailure) {
    const double useCombatProbe = afterApproachFailure ? 1. : 0.;
    const auto read = [&] { return r.call(WorkflowOp::FarmStillInCombat, {useCombatProbe}); };
    auto first = read();
    if (!afterApproachFailure && (first[0] == 0. || first[1] == 0.)) return false;
    return r.waitForInterval([&] {
        const auto next = read();
        if (next[0] != 0. && next[1] != 0. && first[0] != 0. && next[1] != first[1])
            return true;
        first = next;
        return false;
    }, afterApproachFailure ? 5. : 0.8, 0.2);
}

void approachFarmReward(const WorkflowRunner &r, double kind, bool entryAtHeal) {
    const bool tacet = kind == 0.;
    bool resume = false;
    int resumes = 0;
    for (;;) {
        if (resume && ++resumes > 2) r.fail(106.);
        const bool ended = r.flag(WorkflowOp::CombatFarmRound,
            {double(tacet), double(entryAtHeal), double(resume)});
        if (tacet && tacetRoundStillRunning(r, false)) {
            resume = true;
            continue;
        }
        if (resume && !ended) r.fail(106.);
        if (!tacet) r.action(WorkflowOp::Sleep, {1.2});
        try {
            r.action(WorkflowOp::WalkToTreasure);
            return;
        } catch (const HostError &) {
            if (!tacet || r.scalar(WorkflowOp::ExceptionKind) != 2.) throw;
            r.action(WorkflowOp::ClearException);
            if (!tacetRoundStillRunning(r, true)) r.fail(107.);
            resume = true;
        }
    }
}

void domainFarm(const WorkflowRunner &r, double kind, int32_t mustUse, bool exact) {
    r.action(WorkflowOp::DomainTaskScope, {kind, double(exact ? 1 : 0), 1.});
    if (mustUse < 0 || mustUse > 24000000) r.fail(102.);
    int32_t used = 0, completed = 0, recoveries = 0;
    const int32_t target = mustUse;
    r.action(WorkflowOp::FarmProgress, {kind, 0., double(target), -1.});
    if (exact && mustUse == 0) return;
    const int32_t once = domainCost(kind);
    bool entryAtHeal = false;
    for (;;) {
        r.action(WorkflowOp::Checkpoint);
        r.action(WorkflowOp::OpenBossBook, {1.});
        auto stamina = r.call(WorkflowOp::ReadStamina);
        if (stamina[0] < 0. && kind == 0.) {
            r.action(WorkflowOp::ClickRelative, {0.04, 0.4, 1.});
            stamina = r.call(WorkflowOp::ReadStamina);
        }
        if (stamina[0] < 0.) r.fail(103.);
        if (stamina[2] < double(once) ||
            (kind != 0. && (stamina[2] < double(mustUse) ||
                            (mustUse == 0 && stamina[0] < double(once))))) {
            r.action(WorkflowOp::NavEnsureMain, {30.});
            r.action(WorkflowOp::StoreFarmResult,
                     {double(used), double(completed), double(recoveries), 1.});
            return;
        }
        domainEnter(r, kind);
        try {
            int32_t wrongRewards = 0;
            for (;;) {
                if (kind != 0.) {
                    r.action(WorkflowOp::WalkToFarmInteract);
                    r.action(WorkflowOp::FarmPick, {1.});
                }
                approachFarmReward(r, kind, entryAtHeal);
                r.action(WorkflowOp::FarmPick, {0.});
                if (kind == 0.) {
                    r.waitFor([&] { return r.flag(WorkflowOp::ClaimSign); }, 2.);
                    if (!r.flag(WorkflowOp::ClaimSign)) {
                        r.action(WorkflowOp::Key, {0., 1.});
                        r.action(WorkflowOp::NavConfirm, {0.});
                        r.action(WorkflowOp::NavWaitTeam, {120.});
                        wrongRewards += 1;
                        if (wrongRewards >= 3) r.fail(104.);
                        continue;
                    }
                }
                const auto spend = r.call(WorkflowOp::ClaimFarmStamina,
                                          {double(once), double(mustUse), double(exact ? 1 : 0)});
                const int32_t spent = int32_t(spend[0]);
                used += spent;
                mustUse = std::max(0, mustUse - spent);
                if (spent > 0 && r.flag(WorkflowOp::HasStaminaCallback)) {
                    r.action(WorkflowOp::StaminaCallback, {double(spent)});
                }
                if (spent > 0) completed += 1;
                if (r.flag(WorkflowOp::HasInfo)) r.action(WorkflowOp::FarmSpentInfo, {double(used)});
                r.action(WorkflowOp::FarmProgress,
                         {kind, double(used), double(target), double(completed)});
                r.action(WorkflowOp::Sleep, {1.5});
                if (spend[1] == 0.) {
                    domainLeave(r, kind);
                    r.action(WorkflowOp::StoreFarmResult,
                             {double(used), double(completed), double(recoveries),
                              double(spent == 0 ? 1 : 0)});
                    return;
                }
                domainNext(r, kind);
            }
        } catch (const HostError &) {
            if (r.scalar(WorkflowOp::ExceptionKind) != 3.) throw;
            r.action(WorkflowOp::ClearException);
            recoveries += 1;
            if (recoveries >= 3) {
                r.action(WorkflowOp::NavEnsureMain, {120.});
                r.fail(105.);
            }
            entryAtHeal = true;
            if (r.flag(WorkflowOp::HasInfo)) {
                r.action(WorkflowOp::FarmRecoveryInfo, {double(recoveries)});
            }
            r.action(WorkflowOp::Sleep, {1.});
        }
    }
}

double restartDialog(const WorkflowRunner &r) {
    r.action(WorkflowOp::JoinDialog);
    r.action(WorkflowOp::FindCancelLine);
    if (r.flag(WorkflowOp::DialogResource) &&
        (r.flag(WorkflowOp::DialogConfirm) || r.flag(WorkflowOp::CancelLineExists))) {
        r.action(WorkflowOp::AdoptCancelLine);
        return 1.;
    }
    if (r.flag(WorkflowOp::FindRestartLine)) return 2.;
    if (r.flag(WorkflowOp::DialogRestart) && r.flag(WorkflowOp::DialogConfirm) &&
        r.flag(WorkflowOp::FindConfirmLine)) {
        return 3.;
    }
    return 0.;
}

bool exitContext(const WorkflowRunner &r) {
    r.action(WorkflowOp::JoinDialog);
    return r.flag(WorkflowOp::DialogExit) && r.flag(WorkflowOp::DialogExitConfirm) &&
           !r.flag(WorkflowOp::DialogForbidden);
}

void exitConfirmation(const WorkflowRunner &r, double width) {
    if (!r.flag(WorkflowOp::ExitContext)) return;
    const size_t count = size_t(r.scalar(WorkflowOp::DialogLineCount));
    for (size_t i = 0; i < count; ++i) {
        if (r.flag(WorkflowOp::IsExitConfirmLine, {double(i)}) &&
            r.scalar(WorkflowOp::DialogCenterX, {double(i)}) > width * 0.5 &&
            (!r.flag(WorkflowOp::SelectedLineExists) ||
             r.scalar(WorkflowOp::DialogLineX, {double(i)}) >
                 r.scalar(WorkflowOp::SelectedLineX))) {
            r.action(WorkflowOp::StoreSelectedLine, {double(i)});
        }
    }
}

void restartBoss(const WorkflowRunner &r, bool verifyFastRestart) {
    Restart tracker{};
    double requestFrame = -1., requestedAt = 0., lastFrame = -1., oldTimer = -1.;
    int32_t clickedKind = 0;
    bool healthWasAbsent = false;
    std::pair<bool, double> previousEvidence{false, -1.};

    for (int iter = 0; iter < 120; ++iter) {
        r.action(WorkflowOp::Refresh);
        if (r.flag(WorkflowOp::CombatIntroVisible)) {
            r.action(WorkflowOp::CloseCombatIntro);
            continue;
        }
        const int32_t kind = int32_t(r.scalar(WorkflowOp::ReadRestartDialog));
        const bool hud = r.flag(WorkflowOp::InTeam);
        const bool realm = hud && r.flag(WorkflowOp::NavInRealm);
        double frame = -1.;
        bool fastPoll = false;
        if (verifyFastRestart) {
            frame = r.scalar(WorkflowOp::RestartFrame);
            const bool waiting = tracker.requested != 0;
            const double elapsed = waiting ? (r.scalar(WorkflowOp::Now) - requestedAt) : 0.;
            fastPoll = waiting && elapsed < 3.;
            if ((waiting && (frame == requestFrame || (kind == clickedKind && elapsed < 0.7))) ||
                (kind == 0 && r.flag(WorkflowOp::RestartPendingModal))) {
                previousEvidence = {false, -1.};
                r.action(WorkflowOp::Sleep, {fastPoll ? 0.12 : 0.5});
                continue;
            }
            if (waiting && kind == 0 && hud && r.flag(WorkflowOp::RestartRewardObjective)) {
                previousEvidence = {false, -1.};
                if (elapsed >= 2.) {
                    tracker.requested = 0;
                    tracker.loading = 0;
                }
                r.action(WorkflowOp::Sleep, {0.35});
                continue;
            }
            if (kind == 0 && hud && frame != lastFrame) {
                lastFrame = frame;
                if (!waiting && !r.flag(WorkflowOp::RestartWorldMarker)) {
                    const double timer = r.scalar(WorkflowOp::RestartTimer);
                    if (timer >= 0.) oldTimer = timer;
                    healthWasAbsent = !r.flag(WorkflowOp::EchoHasHealthBar);
                } else if (waiting && elapsed >= 0.2 && !r.flag(WorkflowOp::RestartWorldMarker)) {
                    const bool health = r.flag(WorkflowOp::EchoHasHealthBar);
                    healthWasAbsent |= !health;
                    const bool newHealth = health && healthWasAbsent;
                    const double timer = r.scalar(WorkflowOp::RestartTimer);
                    const bool resetTimer = oldTimer >= 0. && timer >= oldTimer + 3.;
                    const auto [prevHealth, prevTimer] = previousEvidence;
                    const bool confirmedTimer = resetTimer && prevTimer >= 0. &&
                                                timer <= prevTimer + 0.25 &&
                                                timer >= prevTimer - 3.;
                    if ((newHealth && prevHealth) || confirmedTimer) {
                        if (r.flag(WorkflowOp::HasInfo)) {
                            r.action(WorkflowOp::RestartCompleteInfo,
                                     {confirmedTimer ? 2. : 1.});
                        }
                        return;
                    }
                    previousEvidence = {newHealth, resetTimer ? timer : -1.};
                } else {
                    previousEvidence = {false, -1.};
                }
            } else if (kind != 0 || !hud) {
                previousEvidence = {false, -1.};
            }
        }
        const int32_t act = restartStep(tracker, kind, hud, realm);
        if (act == 4) {
            if (r.flag(WorkflowOp::HasInfo)) r.action(WorkflowOp::RestartCompleteInfo, {0.});
            return;
        }
        if (act == 5) break;
        if (act == 3) {
            if (r.flag(WorkflowOp::RestartButtonExists)) {
                r.action(WorkflowOp::ClickRestartButton, {kind == 1 ? 0.3 : 0.});
                if (verifyFastRestart && kind != 1) {
                    requestFrame = frame;
                    requestedAt = r.scalar(WorkflowOp::Now);
                    clickedKind = kind;
                    tracker.loading = 0;
                }
            } else {
                r.action(WorkflowOp::Key, {0., 0.3});
            }
            if (verifyFastRestart && kind == 1) {
                oldTimer = -1.;
                healthWasAbsent = false;
            }
            if (kind != 1) continue;
        } else if (act == 2) {
            r.action(WorkflowOp::Key, {0., 0.5});
        }
        r.action(WorkflowOp::Sleep, {fastPoll ? 0.12 : 0.5});
    }
    r.action(WorkflowOp::Throw,
             {200., double(tracker.requested), double(tracker.loading), oldTimer});
    throw HostError{kHostError};
}

bool completedNest(const WorkflowRunner &r) {
    const size_t count = size_t(r.scalar(WorkflowOp::ReadCompleteText));
    for (size_t i = 0; i < count; ++i) {
        if (r.flag(WorkflowOp::LineIsComplete, {double(i)})) return true;
    }
    return false;
}

bool outsideNest(const WorkflowRunner &r) {
    return r.flag(WorkflowOp::NavInWorld) && !completedNest(r);
}

void leaveNest(const WorkflowRunner &r, bool sendEscape) {
    if (outsideNest(r)) return;
    bool escape = !sendEscape;
    for (int i = 0; i < 4; ++i) {
        r.action(WorkflowOp::Refresh);
        if (outsideNest(r)) return;
        r.action(WorkflowOp::ReadNestExitDialog);
        r.action(WorkflowOp::ReadExitConfirmation);
        if (!r.flag(WorkflowOp::ExitButtonExists) && r.flag(WorkflowOp::ReadExitContext) &&
            r.flag(WorkflowOp::FindNestConfirmFeature, {0.6})) {
            r.action(WorkflowOp::FeatureAsExitButton);
        }
        if (r.flag(WorkflowOp::ExitButtonExists)) {
            r.action(WorkflowOp::ClickExitButton, {1.});
        } else {
            bool prompt = false;
            if (r.flag(WorkflowOp::FindExitPrompt, {0.7})) {
                const size_t count = size_t(r.scalar(WorkflowOp::ReadExitPromptText));
                for (size_t k = 0; k < count; ++k) {
                    prompt |= r.flag(WorkflowOp::LineIsExit, {double(k)});
                }
            }
            if (prompt) {
                r.action(WorkflowOp::Key, {6., 1.});
            } else {
                const size_t count = size_t(r.scalar(WorkflowOp::ReadNestExitLines));
                bool found = false;
                for (size_t k = 0; k < count; ++k) {
                    if (r.flag(WorkflowOp::LineIsExit, {double(k)})) {
                        r.action(WorkflowOp::SelectNestExitLine, {double(k)});
                        found = true;
                        break;
                    }
                }
                if (found) {
                    r.action(WorkflowOp::ClickExitButton, {1.});
                } else {
                    if (r.flag(WorkflowOp::InTeam) && !escape) {
                        r.action(WorkflowOp::Key, {0., 1.});
                        escape = true;
                    } else {
                        r.action(WorkflowOp::Sleep, {1.});
                    }
                    continue;
                }
            }
        }
        if (r.waitFor([&] { return outsideNest(r); }, 4.)) return;
    }
    if (!r.waitFor([&] { return outsideNest(r); }, 45.)) r.fail(201.);
}

} // namespace

bool runDomain(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
               std::array<double, 3> &out) {
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::DomainCost:
        out[0] = double(domainCost(a[0]));
        return true;
    case WorkflowMethod::DomainCountLimit:
        out[0] = double(domainLimit(r, int32_t(a[0]), int32_t(a[1]), int32_t(a[2])));
        return true;
    case WorkflowMethod::DomainEnter:
        domainEnter(r, a[0]);
        return true;
    case WorkflowMethod::DomainNext:
        domainNext(r, a[0]);
        return true;
    case WorkflowMethod::DomainLeave:
        domainLeave(r, a[0]);
        return true;
    case WorkflowMethod::DomainRun:
        domainRun(r, a[0], a[1] != 0.);
        return true;
    case WorkflowMethod::DomainFarm:
        domainFarm(r, a[0], int32_t(a[1]), a[2] != 0.);
        (void)count;
        return true;
    default:
        return false;
    }
}

bool runInstance(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t,
                 std::array<double, 3> &out) {
    double value = 0.;
    switch (method) {
    case WorkflowMethod::CombineDialog: {
        const size_t count = size_t(r.scalar(WorkflowOp::DialogLineCount));
        for (size_t i = 0; i < count; ++i) r.action(WorkflowOp::AppendCleanLine, {double(i)});
        break;
    }
    case WorkflowMethod::ExactDialog: {
        const size_t count = size_t(r.scalar(WorkflowOp::DialogLineCount));
        for (size_t i = 0; i < count; ++i) {
            if (r.flag(WorkflowOp::ExactLineMatch, {double(i)})) {
                r.action(WorkflowOp::StoreSelectedLine, {double(i)});
                break;
            }
        }
        break;
    }
    case WorkflowMethod::RestartDialog:
        value = restartDialog(r);
        break;
    case WorkflowMethod::NestExitText:
        value = double(r.flag(WorkflowOp::MatchExitText) ? 1 : 0);
        break;
    case WorkflowMethod::NestCompleteText:
        value = double(r.flag(WorkflowOp::MatchCompleteText) ? 1 : 0);
        break;
    case WorkflowMethod::NestExitContext:
        value = double(exitContext(r) ? 1 : 0);
        break;
    case WorkflowMethod::NestExitConfirmation:
        exitConfirmation(r, a[0]);
        break;
    case WorkflowMethod::RestartBoss:
        restartBoss(r, a[0] != 0.);
        break;
    case WorkflowMethod::CompletedNest:
        value = double(completedNest(r) ? 1 : 0);
        break;
    case WorkflowMethod::LeaveNest:
        leaveNest(r, a[0] != 0.);
        break;
    default:
        return false;
    }
    out = {value, 0., 0.};
    return true;
}

} // namespace okww::rust::cpp_wf
