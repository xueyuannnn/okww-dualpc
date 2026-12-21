#include "workflow_cpp_common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

struct Progress {
    int points = -1;
    std::optional<int> stamina;
    std::optional<bool> echo;

    bool ready() const { return points >= 100; }
};

Progress dailyLoad(const WorkflowRunner &r) {
    const auto v = r.call(Op::LoadDailyProgress);
    Progress p;
    p.points = int(v[0]);
    if (v[1] != -1.) {
        p.stamina = int(v[1]);
    }
    if (v[2] != -1.) {
        p.echo = (v[2] != 0.);
    }
    return p;
}

void dailyStore(const WorkflowRunner &r, const Progress &p) {
    r.action(Op::StoreDailyProgress,
             {double(p.points), p.stamina.has_value() ? double(*p.stamina) : -1.,
              p.echo.has_value() ? (*p.echo ? 1. : 0.) : -1.});
}

void dailyProgress(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::DailyObjectiveCount));
    for (int index = 0; index < count; ++index) {
        if (!r.flag(Op::DailyEchoObjective, {double(index)})) {
            continue;
        }
        bool needed = true;
        bool rowStatusFound = false;
        std::optional<std::pair<double, bool>> subtitleCounter;
        for (int candidate = 0; candidate < count; ++candidate) {
            if (candidate != index) {
                const auto geom =
                    r.call(Op::DailyObjectiveGeometry, {double(candidate), double(index)});
                const double gap = geom[0];
                const double height = geom[1];
                const double subtitleAligned = geom[2];
                if (std::abs(gap) > height * 1.1) {
                    if (subtitleAligned != 0. && gap <= height * 1.75 &&
                        r.flag(Op::DailyObjectiveCounter, {double(candidate), 1.})) {
                        const auto vals = r.call(Op::DailyObjectiveCounterValues);
                        if (vals[1] > 0. && vals[1] <= 20. && vals[0] <= vals[1] &&
                            (!subtitleCounter.has_value() || gap < subtitleCounter->first)) {
                            subtitleCounter = std::make_pair(gap, vals[0] < vals[1]);
                        }
                    }
                    continue;
                }
            }
            if (r.flag(Op::DailyObjectiveCompleted, {double(candidate)})) {
                needed = false;
                rowStatusFound = true;
            }
            if (r.flag(Op::DailyObjectiveCounter, {double(candidate), 0.})) {
                const auto vals = r.call(Op::DailyObjectiveCounterValues);
                if (vals[1] > 0. && vals[1] <= 20.) {
                    needed = vals[0] < vals[1];
                    rowStatusFound = true;
                }
            }
        }
        if (!rowStatusFound && subtitleCounter.has_value()) {
            needed = subtitleCounter->second;
        }
        r.action(Op::StoreDailyEchoNeeded, {needed ? 1. : 0.});
        break;
    }
    for (int index = 0; index < count; ++index) {
        if (!r.flag(Op::DailyStaminaObjective, {double(index)})) {
            continue;
        }
        const auto vals = r.call(Op::DailyStaminaObjectiveValue);
        if (vals[1] != 0. && vals[0] <= 180.) {
            r.action(Op::StoreDailyStaminaProgress, {vals[0]});
            break;
        }
    }
    const int ptsCount = int(r.scalar(Op::DailyPointsLineCount));
    for (int index = 0; index < ptsCount; ++index) {
        if (r.flag(Op::DailyPointMatches, {double(index)})) {
            r.action(Op::InsertDailyPoint);
        }
    }
    if (r.scalar(Op::DailyUniquePointsCount) == 1.) {
        r.action(Op::StoreDailyUniquePoint);
    }
}

void observeDaily(const WorkflowRunner &r) {
    r.action(Op::ReadDailyHeading);
    r.action(Op::ReadDailyObjectives);
    r.action(Op::ReadDailyStrip);
    r.action(Op::PrepareDailyCounterAreas);
    const int headings = int(r.scalar(Op::DailyHeadingCount));
    for (int index = 0; index < headings; ++index) {
        r.action(Op::AppendDailyHeadingJson, {double(index)});
    }
    const int objectives = int(r.scalar(Op::DailyObjectiveCount));
    for (int index = 0; index < objectives; ++index) {
        r.action(Op::AppendDailyObjectiveJson, {double(index)});
    }
    const int count = int(r.scalar(Op::DailyStripCount));
    for (int index = 0; index < count; ++index) {
        r.action(Op::AppendDailyStripJson, {double(index)});
        if (r.flag(Op::DailyCounterContains, {double(index)})) {
            r.action(Op::AppendDailyCounterLine, {double(index)});
        }
        if (r.flag(Op::DailyLabelContains, {double(index)})) {
            r.action(Op::AppendDailyLabelLine, {double(index)});
        }
    }
    const bool confirmed =
        r.flag(Op::DailyHeadingMatches) && r.flag(Op::DailyCounterLabelMatches);
    r.action(Op::ReadDailyProgress, {confirmed ? 1. : 0.});
    if (r.flag(Op::HasDailyObservation)) {
        r.action(Op::StoreDailyObservation, {confirmed ? 1. : 0.});
    }
}

bool dailyStage(const WorkflowRunner &r, bool retryNavigation) {
    r.action(Op::DailyWorkflowRunning);
    r.action(Op::DailyStageStatus);
    int attempt = 0;
    while (attempt < int(r.scalar(Op::DailyRetries))) {
        try {
            r.action(Op::DailyStageOperation);
            r.action(Op::DailyWorkflowCompleted);
            return true;
        } catch (const HostError &) {
        }
        const int kind = int(r.scalar(Op::ExceptionKind));
        if (kind == 1) {
            throw HostError{kHostError};
        }
        if (kind == 8) {
            r.action(Op::ClearException);
            r.action(Op::DailyExecutionFailed);
            r.action(Op::RethrowHandled);
            throw HostError{kHostError};
        }
        if (kind < 2 || kind > 6) {
            throw HostError{kHostError};
        }
        r.action(Op::ClearException);
        r.action(Op::DailyExceptionMessage);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::DailyStageErrorInfo);
        }
        if (kind != 2 || !retryNavigation || attempt + 1 >= int(r.scalar(Op::DailyRetries))) {
            r.action(Op::DailyWorkflowFailed);
            r.action(Op::AppendDailyFailedStage);
            if (r.flag(Op::HasNotify)) {
                r.action(Op::NotifyDailyFailedStage);
            }
            r.action(Op::NavEnsureMain, {180.});
            return false;
        }
        r.action(Op::NavEnsureMain, {180.});
        attempt += 1;
    }
    return false;
}

struct DailyPage {
    const WorkflowRunner &r;
    int navigationAttempts = 0;
    bool collectFlag = false;

    void openPage() {
        navigationAttempts += 1;
        if (r.flag(Op::HasInfo)) {
            r.action(Op::DailyPageInfo, {double(navigationAttempts)});
        }
        r.action(Op::DailyOpenQuestBook);
        r.action(Op::ClickRelative, {0.17, 0.12, 0.7});
    }

    Progress read() {
        for (;;) {
            for (int sample = 0; sample < 3; ++sample) {
                r.action(Op::ReadDailyPage);
                r.action(Op::AppendDailyPageObservation);
                if (r.scalar(Op::DailyObservationCount) > 6.) {
                    r.action(Op::RemoveFirstDailyObservation);
                }
                const Progress value = dailyLoad(r);
                if (value.points >= 0) {
                    return value;
                }
                if (sample < 2) {
                    r.action(Op::Sleep, {0.4});
                }
            }
            if (!r.flag(Op::DailyPageConfirmed) && navigationAttempts < 2) {
                openPage();
                continue;
            }
            const bool confirmed = r.flag(Op::DailyPageConfirmed);
            r.action(Op::StoreDailyFailedObservations, {double(navigationAttempts)});
            r.action(Op::DailyActionFailure, {confirmed ? 0. : 1.});
            throw HostError{kHostError};
        }
    }

    Progress collect(Progress value) {
        if (!collectFlag) {
            return value;
        }
        for (int iter = 0; iter < 12; ++iter) {
            r.action(Op::ReadDailyObjectiveValues);
            const int count = int(r.scalar(Op::DailyObjectiveValueCount));
            bool target = false;
            for (int index = 0; index < count; ++index) {
                if (!r.flag(Op::DailyValidObjectiveBox, {double(index)}) ||
                    !r.flag(Op::DailyObjectiveClaimText)) {
                    continue;
                }
                r.action(Op::ReadDailyObjectiveRect);
                if (r.flag(Op::DailyObjectiveClaimInside)) {
                    r.action(Op::StoreDailyObjectiveTarget);
                    target = true;
                    break;
                }
            }
            if (!target) {
                return value;
            }
            r.action(Op::StorePreviousDailyObjectives);
            r.action(Op::ClickDailyObjective, {0.7});
            Progress next = read();
            if (r.flag(Op::DailyObjectivesUnchanged)) {
                if (!r.waitForInterval(
                        [&] {
                            r.action(Op::ReadDailyPage);
                            r.action(Op::AppendDailyPageObservation);
                            if (r.scalar(Op::DailyObservationCount) > 6.) {
                                r.action(Op::RemoveFirstDailyObservation);
                            }
                            const Progress observed = dailyLoad(r);
                            return observed.points >= 0 && !r.flag(Op::DailyObjectivesUnchanged);
                        },
                        3., 0.25)) {
                    r.action(Op::DailyActionFailure, {2.});
                }
                next = dailyLoad(r);
            }
            if (!next.stamina.has_value()) {
                next.stamina = value.stamina;
            }
            if (!next.echo.has_value()) {
                next.echo = value.echo;
            }
            value = next;
        }
        r.action(Op::DailyActionFailure, {3.});
        throw HostError{kHostError};
    }

    Progress readCollect() {
        const Progress value = read();
        return collect(value);
    }

    void collectPage(Progress &value) {
        const Progress next = readCollect();
        r.action(Op::AppendDailyObjectivePage);
        if (next.stamina.has_value()) {
            value.stamina = next.stamina;
        }
        if (next.echo.has_value()) {
            value.echo = next.echo;
        }
        value.points = next.points;
    }

    void scanEarnedObjectives(Progress &value) {
        if (r.scalar(Op::DailyListCheckedAtPoints) == double(value.points)) {
            return;
        }
        const auto thumb = r.call(Op::DailyListThumb);
        const double start = thumb[0];
        const double size = thumb[1];
        if (start < 0. || size <= 0. || size >= 0.99) {
            return;
        }
        double position = start;
        double height = size;
        bool moved = false;
        bool reachedBottom = false;
        for (int stop = 0; stop < 24; ++stop) {
            const double target =
                (stop == 0 && position > 0.008) ? 0. : (std::min)(position + height * 0.70, 1. - height);
            if (std::abs(target - position) <= 0.008) {
                reachedBottom = position + height >= 0.985;
                break;
            }
            if (r.scalar(Op::MoveDailyListThumb, {target}) < 0.) {
                break;
            }
            moved = true;
            r.action(Op::Sleep, {0.5});
            collectPage(value);
            const auto nextThumb = r.call(Op::DailyListThumb);
            if (nextThumb[0] < 0. || nextThumb[1] <= 0. || std::abs(nextThumb[0] - target) > 0.055) {
                break;
            }
            position = nextThumb[0];
            height = nextThumb[1];
            if (position + height >= 0.985) {
                reachedBottom = true;
                break;
            }
        }
        if (moved) {
            const double last = r.call(Op::DailyListThumb)[0];
            if (last >= 0. && std::abs(last - start) > 0.008) {
                r.scalar(Op::MoveDailyListThumb, {start});
                r.action(Op::Sleep, {0.5});
                const Progress restored = read();
                value.points = restored.points;
                const double actual = r.call(Op::DailyListThumb)[0];
                reachedBottom = reachedBottom && actual >= 0. && std::abs(actual - start) <= 0.008;
            }
        }
        if (reachedBottom) {
            r.action(Op::StoreDailyListCheckedAtPoints, {double(value.points)});
        }
    }

    void scan(double steps, Progress &value) {
        r.action(Op::ScrollDailyPage, {steps});
        r.action(Op::Sleep, {0.25});
        collectPage(value);
    }
};

void dailyOpen(const WorkflowRunner &r, bool collect) {
    DailyPage page{r, 0, collect};
    r.action(Op::Refresh);
    if (r.flag(Op::InTeam)) {
        page.openPage();
    }
    Progress value = page.readCollect();
    r.action(Op::BeginDailyObjectivePages);
    if (!value.ready() && !value.stamina.has_value()) {
        page.scan(24., value);
    }
    const bool needEcho = r.flag(Op::DailyEchoEnabled);
    if (!value.ready() && needEcho && !value.echo.has_value()) {
        page.scan(-24., value);
    }
    dailyStore(r, value);
    r.action(Op::StoreDailyObjectivePages);
    if (r.flag(Op::HasInfo)) {
        r.action(Op::DailyProgressInfo);
    }
    r.action(Op::ReportDailyProgress);
}

void dailyClaim(const WorkflowRunner &r) {
    r.action(Op::OpenDailyProgress, {1.});
    const Progress before = dailyLoad(r);
    const int tier = std::clamp(before.points / 20, 0, 5);
    if (tier == 0 || tier * 20 <= int(r.scalar(Op::DailyClaimedPoints))) {
        return;
    }
    if (r.flag(Op::HasInfo)) {
        r.action(Op::DailyClaimInfo);
    }
    r.action(Op::ClickRelative, {0.5, 0.175, 0.3});
    r.action(Op::ClickRelative, {0.392 + double(tier - 1) * 0.1335, 0.889, 0.7});
    if (r.flag(Op::DailyRewardText)) {
        r.action(Op::ClickRelative, {0.5, 0.89, 0.5});
    }
    r.action(Op::ClickRelative, {0.5, 0.175, 0.35});
    if (!r.waitForInterval(
            [&] {
                r.action(Op::ReadDailyPage);
                return dailyLoad(r).points >= 0;
            },
            3., 0.2)) {
        r.action(Op::DailyActionFailure, {4.});
    }
    r.action(Op::OpenDailyProgress, {0.});
    r.action(Op::StoreDailyClaimedPoints, {double(before.points)});
}

void dailyBattlePass(const WorkflowRunner &r) {
    r.action(Op::DailyAltDown);
    try {
        r.action(Op::Sleep, {0.05});
        r.action(Op::ClickRelative, {0.86, 0.05, 0.});
    } catch (const HostError &) {
        r.action(Op::ClearException);
        r.action(Op::DailyAltUp);
        r.action(Op::RethrowHandled);
        throw HostError{kHostError};
    }
    r.action(Op::DailyAltUp);
    r.action(Op::Sleep, {1.});
    if (r.waitFor([&] { return r.flag(Op::DailyBattlePassText); }, 5.)) {
        r.action(Op::ClickRelative, {0.04, 0.3, 1.});
        r.action(Op::DailyBattlePassCollect);
        r.action(Op::ClickRelative, {0.04, 0.17, 2.});
        r.action(Op::DailyBattlePassCollect);
        r.waitFor(
            [&] {
                if (r.flag(Op::DailyBattlePassText)) {
                    return true;
                }
                r.action(Op::DailyBattlePassCollect);
                return false;
            },
            5.);
    } else if (r.flag(Op::HasInfo)) {
        r.action(Op::DailyBattlePassUnavailable);
    }
    r.action(Op::DailyEnsureMainDefault);
}

void dailyValidate(const WorkflowRunner &r) {
    r.action(Op::ReadDailySelectedExtras);
    for (double kind : {0., 1.}) {
        if (r.flag(Op::DailyHasEchoExtra, {kind}) &&
            r.flag(Op::DailyEchoExtraNeedsTarget, {kind})) {
            r.action(Op::DailyActionFailure, {5.});
        }
    }
    if (r.flag(Op::DailyHasNestExtra) && r.flag(Op::DailyNestTargetsEmpty)) {
        r.action(Op::DailyActionFailure, {6.});
    }
}

Progress dailyStaminaObservation(const WorkflowRunner &r, std::optional<int> previous, bool claim) {
    Progress value;
    auto confirmed = [&](const Progress &progress) {
        return progress.ready() ||
               (progress.points >= 0 && progress.stamina.has_value() &&
                (!previous.has_value() || *progress.stamina > *previous));
    };
    for (int sample = 0; sample < 4; ++sample) {
        if (sample > 0) {
            r.action(Op::Sleep, {0.7});
        }
        r.action(Op::OpenDailyProgress, {0.});
        value = dailyLoad(r);
        if (claim && value.points > 0 && value.points > int(r.scalar(Op::DailyClaimedPoints))) {
            r.action(Op::ClaimDailyProgress);
            value = dailyLoad(r);
        }
        if (confirmed(value)) {
            return value;
        }
    }
    if (claim && value.points >= 0) {
        r.action(Op::ClaimDailyProgress);
        value = dailyLoad(r);
    }
    return value;
}

int dailyStaminaBatch(const WorkflowRunner &r, int progress, int cost, int available, bool prefer) {
    if (progress < 0 || progress > 180 || cost <= 0 || available < 0) {
        r.action(Op::DailyActionFailure, {10.});
        throw HostError{kHostError};
    }
    return cost * (std::min)({prefer ? 2 : 1, (180 - progress + cost - 1) / cost, available / cost});
}

void dailyCompleteStamina(const WorkflowRunner &r) {
    if (r.flag(Op::DailyNoProgress)) {
        return;
    }
    try {
        if (r.flag(Op::DailyUseCubes)) {
            r.action(Op::CreateDailyCubeBudget);
        }
    } catch (const HostError &) {
        if (int(r.scalar(Op::ExceptionKind)) != 6) {
            throw HostError{kHostError};
        }
        r.action(Op::ClearException);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::DailyCubeErrorInfo);
        }
        if (r.flag(Op::HasNotify)) {
            r.action(Op::DailyCubeErrorNotify);
        }
    }
    if (r.flag(Op::HasInfo) && r.flag(Op::HasDailyCubeBudget)) {
        r.action(Op::DailyCubeUsageInfo);
    }
    const double kind = r.scalar(Op::ReadDailyDomainKind);
    const int cost = int(r.scalar(Op::ReadDailyDomainCost));
    Progress before = dailyStaminaObservation(r, std::nullopt, false);
    for (int iter = 0; iter < 6; ++iter) {
        if (before.ready()) {
            return;
        }
        if (before.points < 0 || !before.stamina.has_value()) {
            r.action(Op::DailyActionFailure, {7.});
        }
        if (!before.stamina.has_value()) {
            throw HostError{kHostError};
        }
        const int progress = *before.stamina;
        if (progress >= 180) {
            return;
        }
        r.action(Op::ReadDailyDomainQuota, {kind});
        std::optional<int> remaining;
        if (r.flag(Op::DailyDomainQuotaNumber)) {
            const double quota = r.scalar(Op::DailyDomainQuota);
            if (quota != std::floor(quota) || quota < 0. || quota > 100000.) {
                r.action(Op::DailyActionFailure, {11.});
                throw HostError{kHostError};
            }
            const int spent = int(r.scalar(Op::DailyDomainSpent, {kind}));
            if (quota > 0.) {
                remaining = (std::max)(0, int(quota) - spent / cost);
            }
        }
        if (remaining == 0) {
            return;
        }
        std::array<double, 3> values{-1., -1., -1.};
        for (int attempt = 0; attempt < 3; ++attempt) {
            r.action(Op::DailyOpenBossBook, {attempt == 0 ? 1. : 0.});
            values = r.call(Op::ReadDailyStamina);
            if (values[0] >= 0. && values[1] >= 0. && values[2] >= 0.) {
                break;
            }
            if (attempt < 2) {
                r.action(Op::DailyStaminaRetryInfo, {double(attempt + 1)});
            }
        }
        if (values[0] < 0. || values[1] < 0. || values[2] < 0.) {
            r.action(Op::DailyEnsureMainDefault);
            return;
        }
        double total = values[2];
        while (total < double(cost)) {
            if (!r.flag(Op::HasDailyCubeBudget) || !r.flag(Op::DailyCubeRemaining)) {
                r.action(Op::DailyEnsureMainDefault);
                return;
            }
            if (!r.flag(Op::UseDailyCubeBudget)) {
                r.action(Op::Sleep, {0.35});
                r.action(Op::DailyOpenBossBook, {0.});
                if (!r.flag(Op::UseDailyCubeBudget)) {
                    r.action(Op::DailyEnsureMainDefault);
                    return;
                }
            }
            total = r.call(Op::ReadDailyStamina)[2];
            if (total < 0.) {
                r.action(Op::DailyEnsureMainDefault);
                return;
            }
        }
        r.action(Op::CreateDailyStaminaFarm);
        const bool prefer = r.flag(Op::DailyPreferDouble);
        const int batch = remaining.has_value()
                              ? cost * (std::min)({prefer ? 2 : 1, *remaining, int(total) / cost})
                              : dailyStaminaBatch(r, progress, cost, int(total), prefer);
        r.action(Op::FarmDailyStamina, {double(batch)});
        const Progress after = dailyStaminaObservation(r, progress, true);
        if (after.ready()) {
            return;
        }
        if (after.points < 0 || !after.stamina.has_value() || *after.stamina <= progress) {
            r.action(Op::SetDailyNoProgress);
            if (r.flag(Op::HasInfo)) {
                r.action(Op::DailyStaminaNoProgressInfo);
            }
            if (r.flag(Op::HasNotify)) {
                r.action(Op::DailyStaminaNoProgressNotify);
            }
            return;
        }
        before = after;
    }
}

void dailyFarmCount(const WorkflowRunner &r, double kind) {
    r.action(Op::ReadDailyDomainQuota, {kind});
    if (!r.flag(Op::DailyDomainQuotaNumber)) {
        r.action(Op::DailyActionFailure, {11.});
    }
    const double quota = r.scalar(Op::DailyDomainQuota);
    if (quota != std::floor(quota) || quota < 0. || quota > 100000.) {
        r.action(Op::DailyActionFailure, {11.});
    }
    const int spent = int(r.scalar(Op::DailyDomainSpent, {kind}));
    const int cost = int(r.scalar(Op::DailyKindCost, {kind}));
    const int requested = (std::max)(0, int(quota) - spent / cost);
    if (requested == 0) {
        return;
    }
    r.action(Op::DailyOpenBossBook, {1.});
    const double total = r.call(Op::ReadDailyStamina)[2];
    const double limit = r.scalar(Op::DailyDomainCountLimit, {double(requested), total, double(cost)});
    r.action(Op::StoreDailyRemainingQuota, {limit * double(cost)});
    r.action(Op::CreateDailyQuotaFarm);
    r.action(Op::RunDailyQuotaStage, {kind});
}

void dailyEchoObjective(const WorkflowRunner &r) {
    if (r.scalar(Op::DailyRunPoints) < 0. || !r.flag(Op::DailyRunEchoEnabled)) {
        return;
    }
    while (r.scalar(Op::DailyEchoAttempts) < 3. && !r.flag(Op::DailyRunReady) &&
           r.flag(Op::DailyRunNeedsEcho)) {
        r.action(Op::IncrementDailyEchoAttempts);
        r.action(Op::ResetDailyEchoCaptured);
        if (!r.flag(Op::StageDailyEchoCapture)) {
            break;
        }
        r.action(Op::StageDailyRunReward);
        if (!r.flag(Op::DailyEchoCaptured)) {
            break;
        }
    }
}

void dailyRun(const WorkflowRunner &r, bool enhanced) {
    r.action(Op::CreateDailyTaskScope, {enhanced ? 1. : 0.});
    r.action(Op::InitializeDailyRun);
    const int retries = enhanced ? std::clamp(int(r.scalar(Op::DailyRunConfiguredRetries)), 1, 10) : 1;
    r.action(Op::StoreDailyRunRetries, {double(retries)});
    r.action(Op::ReadDailySelectedExtras);
    std::vector<int> extras;
    if (r.flag(Op::DailyRunExtraSelected, {0.})) {
        extras.push_back(0);
    }
    if (enhanced) {
        const std::array<int, 3> kinds =
            r.flag(Op::DailyRunForgeryFirst) ? std::array<int, 3>{2, 1, 3} : std::array<int, 3>{1, 2, 3};
        for (int kind : kinds) {
            if (r.scalar(Op::DailyRunQuota, {double(kind - 1)}) > 0.) {
                extras.push_back(kind);
            }
        }
    }
    if (r.flag(Op::DailyRunExtraSelected, {4.})) {
        extras.push_back(4);
    }
    extras.push_back(5);
    extras.push_back(6);
    for (int kind : {7, 8, 9}) {
        if (r.flag(Op::DailyRunExtraSelected, {double(kind)})) {
            extras.push_back(kind);
        }
    }
    for (int kind : extras) {
        r.action(Op::AppendDailyRunExtra, {double(kind)});
    }
    for (const auto &[step, est] :
         std::array<std::pair<double, double>, 4>{{{0., 30.}, {1., 20.}, {2., 420.}, {3., 15.}}}) {
        r.action(Op::AppendDailyRunStep, {step, est});
    }
    for (size_t index = 0; index < extras.size(); ++index) {
        const int kind = extras[index];
        double estimate = 0.;
        if (kind == 5) {
            estimate = 15.;
        } else if (kind == 6) {
            estimate = 25.;
        } else if (kind == 7) {
            estimate = 1200.;
        } else if (kind == 4) {
            estimate = (std::max)(1., r.scalar(Op::DailyRunNestTargetCount)) * 180.;
        } else if (kind >= 1 && kind <= 3) {
            estimate = 300.;
        }
        r.action(Op::AppendDailyExtraStep, {double(index), estimate});
    }
    r.action(Op::BeginDailyRunWorkflow);
    r.action(Op::DailyEnterGameRunning);
    r.action(Op::ResetDailyLoggedIn);
    r.action(Op::NavPrepareBook, {180.});
    r.action(Op::DailyEnterGameCompleted);
    if (!r.flag(Op::StageDailyRunInitialClaim)) {
        r.action(Op::DailyRunFailure, {0.});
    }
    r.action(Op::ResetDailyEchoAttempts);
    const bool alreadyDone = r.flag(Op::DailyRunReady);
    r.action(Op::DailyGoalStart, {alreadyDone ? 1. : 0.});
    if (r.scalar(Op::DailyRunPoints) >= 80.) {
        dailyEchoObjective(r);
    }
    if (!r.flag(Op::DailyRunReady)) {
        r.action(Op::StageDailyRunStamina);
    }
    r.action(Op::StageDailyRunCheck);
    dailyEchoObjective(r);
    r.action(Op::DailyRewardRunning);
    const bool claimed = r.flag(Op::StageDailyRunReward);
    const bool complete = claimed && r.flag(Op::DailyRunReady);
    r.action(Op::DailyRewardFinished, {complete ? 1. : 0.});
    if (!r.flag(Op::DailyRunReady)) {
        r.action(Op::DailyGoalFailed);
        const bool echoEnabled = r.flag(Op::DailyRunEchoEnabled);
        const auto st = r.call(Op::DailyRunStamina);
        if (st[1] == 0.) {
            r.action(Op::DailyMissingStaminaDetail);
        } else if (st[0] < 180.) {
            r.action(Op::DailyStaminaDetail);
        }
        if (r.flag(Op::DailyRunNeedsEcho)) {
            r.action(Op::DailyEchoDetail, {echoEnabled ? 1. : 0.});
        }
        if (r.flag(Op::HasDailyDiagnostic)) {
            r.action(Op::EmitDailyRunDiagnostic, {echoEnabled ? 1. : 0.});
        }
    }
    if (!alreadyDone) {
        r.action(Op::DailyGoalCompleted);
    }
    r.action(Op::ValidateDailyRun);
    r.action(Op::StoreDailyExtrasTotal, {double(extras.size())});
    for (size_t index = 0; index < extras.size(); ++index) {
        const int kind = extras[index];
        r.action(Op::StoreDailyExtrasDone, {double(index)});
        r.action(Op::ReportDailyExtra, {double(index), double(index)});
        const bool retryNav = (kind != 0 && kind != 8 && kind != 9);
        r.action(Op::StageDailyExtra, {double(index), retryNav ? 1. : 0.});
        r.action(Op::ReportDailyExtra, {double(index + 1), double(index)});
    }
    r.action(Op::StoreDailyExtrasDone, {double(extras.size())});
    if (r.flag(Op::DailyRunHasFailures)) {
        r.action(Op::DailyRunFailure, {2.});
    }
    r.action(Op::DailyRunCompleteStatus);
}

std::array<double, 3> claimStamina(const WorkflowRunner &r, double once, double remaining,
                                   bool exact) {
    r.action(Op::Sleep, {0.35});
    const auto before = r.call(Op::ReadBeforeStamina, {0.});
    const bool twice = !r.flag(Op::SingleRewardMode);
    const auto plan = r.call(Op::PlanStaminaClaim,
                             {once, remaining, exact ? 1. : 0., twice ? 1. : 0.});
    if (plan[0] == 0.) {
        return plan;
    }
    const auto rewardReady = [&] {
        return r.flag(Op::FindRewardButton, {plan[0] == once ? 1. : 0.}) && r.flag(Op::ClaimSign);
    };
    if (!rewardReady()) {
        r.fail(415.);
    }
    if (r.flag(Op::HasInfo)) {
        r.action(Op::RewardClaimInfo, {plan[0] / once, plan[0]});
    }
    r.action(Op::ClickRewardButton, {2.});
    const bool refill = r.observe([&] { return r.flag(Op::GemStaminaDialog); }, 2., 0.5);
    if (refill) {
        double firstDialog = 0.;
        if (!r.waitForInterval(
                [&] {
                    firstDialog = r.scalar(Op::PrepareReservePoint, {0.});
                    return firstDialog != 0.;
                },
                4., 0.25)) {
            r.fail(410.);
        }
        r.action(Op::ClickReservePoint, {1.});
        bool exchangeClicked = (firstDialog == 1.);
        bool receiptDismissed = false;
        if (!r.waitForInterval(
                [&] {
                    const double dialog = r.scalar(Op::PrepareReservePoint, {1.});
                    if (dialog == 3.) {
                        if (!receiptDismissed) {
                            r.action(Op::ClickReservePoint, {0.3});
                            receiptDismissed = true;
                        }
                        return false;
                    }
                    if (!exchangeClicked && dialog == 1.) {
                        r.action(Op::ClickReservePoint, {1.});
                        exchangeClicked = true;
                        return false;
                    }
                    if (!rewardReady() && !r.flag(Op::GemStaminaDialog)) {
                        return false;
                    }
                    const auto after = r.call(Op::ReadBeforeStamina, {1.});
                    if (after[0] >= plan[0] &&
                        (before[1] < 0. || after[1] < 0. || after[1] < before[1])) {
                        return true;
                    }
                    return false;
                },
                8., 0.25)) {
            r.fail(410.);
        }
        if (!rewardReady() && r.flag(Op::GemStaminaDialog)) {
            r.action(Op::Key, {0., 1.});
        }
        if (!r.waitForInterval(rewardReady, 4., 0.25)) {
            r.fail(410.);
        }
        r.action(Op::ClickRewardButton, {1.});
    }
    int confirmedFrames = 0;
    if (!r.waitForInterval(
            [&] {
                if (r.flag(Op::ClaimSign) || r.flag(Op::GemStaminaDialog)) {
                    confirmedFrames = 0;
                    return false;
                }
                const auto ev = r.call(Op::ReadRewardSpendEvidence);
                if (ev[2] == 0.) {
                    return false;
                }
                const bool observed = ev[0] != 0. ||
                    (ev[1] >= 0. && std::abs(before[2] - ev[1] - plan[0]) <= 2.);
                confirmedFrames = observed ? confirmedFrames + 1 : 0;
                return confirmedFrames >= 2;
            },
            8., 0.25)) {
        r.fail(411.);
    }
    r.action(Op::RewardSpendConfirmed);
    return plan;
}

bool openCube(const WorkflowRunner &r) {
    if (r.flag(Op::CubeDialog)) {
        return true;
    }
    const int count = int(r.scalar(Op::ReadCubeOpenCounters));
    if (count == 0) {
        return false;
    }
    int selected = 0;
    for (int index = 1; index < count; ++index) {
        if (r.scalar(Op::CounterMaximum, {double(selected)}) <
            r.scalar(Op::CounterMaximum, {double(index)})) {
            selected = index;
        }
    }
    const auto box = r.call(Op::CubeOpenCounterBox, {double(selected)});
    const auto sz = r.call(Op::ImageSize);
    const double x = r.scalar(Op::PixelRound, {box[0] + box[1] + 0.027 * sz[0]});
    const double y = r.scalar(Op::PixelRound, {0.06 * sz[1]});
    r.action(Op::ClickCubeCounterPoint, {x, y, 0.4});
    r.action(Op::Refresh);
    return r.flag(Op::CubeDialog);
}

std::optional<int> cubeStock(const WorkflowRunner &r) {
    r.action(Op::ClickRelative, {0.497, 0.444, 0.7});
    std::optional<int> value;
    r.waitFor(
        [&] {
            r.action(Op::Refresh);
            const int descCount = int(r.scalar(Op::ReadCubeStockDescription));
            for (int index = 0; index < descCount; ++index) {
                r.action(Op::AppendCubeStockDescription, {double(index)});
            }
            if (!r.flag(Op::CubeStockDescriptionValid)) {
                return false;
            }
            const int cnt = int(r.scalar(Op::ReadCubeStockCounts));
            int valid = 0;
            int selected = 0;
            for (int index = 0; index < cnt; ++index) {
                if (!r.flag(Op::CubeStockCountMatches, {double(index)})) {
                    continue;
                }
                const auto cv = r.call(Op::CubeStockCountValue, {double(index)});
                if (cv[1] != 0.) {
                    valid += 1;
                    selected = int(cv[0]);
                }
            }
            if (valid != 1) {
                return false;
            }
            value = selected;
            return true;
        },
        3.);
    return value;
}

void cancelCube(const WorkflowRunner &r) {
    if (r.flag(Op::FindCubeCancel)) {
        r.action(Op::ClickCubeCancel, {0.2});
    }
}

bool useDailyCube(const WorkflowRunner &r, bool consume) {
    if (r.scalar(Op::BudgetRemaining) == 0.) {
        return false;
    }
    const auto before = r.call(Op::ReadBeforeStamina);
    if (before[0] < 0.) {
        return false;
    }
    if (!openCube(r)) {
        return false;
    }
    const std::optional<int> stock = cubeStock(r);
    if (!stock.has_value() || *stock <= 0) {
        cancelCube(r);
        return false;
    }
    const int owned = *stock;
    if (!r.flag(Op::FindCubeConfirm)) {
        cancelCube(r);
        return false;
    }
    if (!consume) {
        if (r.flag(Op::HasInfo)) {
            r.action(Op::CubeCheckInfo, {double(owned)});
        }
        r.action(Op::Sleep, {0.8});
        cancelCube(r);
        return true;
    }
    r.action(Op::ReserveCubeBudget);
    r.action(Op::ClickCubeConfirm, {0.5});
    const bool replenished = r.waitFor(
        [&] {
            r.action(Op::Refresh);
            const auto after = r.call(Op::ReadAfterStamina);
            if (after[0] < 0.) {
                return false;
            }
            const double mainGain = after[0] - before[0];
            const double reserveGain =
                (after[1] >= 0. && before[1] >= 0.) ? (after[1] - before[1]) : 0.;
            const double totalGain =
                (after[2] >= 0. && before[2] >= 0.) ? (after[2] - before[2]) : mainGain;
            return mainGain >= 59. || reserveGain >= 59. || totalGain >= 59.;
        },
        5.);
    if (!openCube(r)) {
        if (replenished) {
            r.action(Op::VerifyCubeBudget);
            if (r.flag(Op::HasInfo)) {
                r.action(Op::CubeUsedInfo);
            }
            return true;
        }
        r.action(Op::ReleaseCubeBudget);
        return false;
    }
    const std::optional<int> remaining = cubeStock(r);
    cancelCube(r);
    if ((remaining.has_value() && *remaining == owned - 1) || replenished) {
        r.action(Op::VerifyCubeBudget);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::CubeUsedInfo);
        }
        return true;
    }
    r.action(Op::ReleaseCubeBudget);
    if (r.flag(Op::HasInfo)) {
        r.action(Op::CubeNoConsumptionInfo);
    }
    return false;
}

void staminaCounters(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::StaminaLineCount));
    for (int index = 0; index < count; ++index) {
        if (!r.flag(Op::ParseStaminaCounter, {double(index)})) {
            continue;
        }
        const auto p = r.call(Op::ParsedStaminaCounter);
        if (p[2] != 0. && p[1] >= 20. && p[1] <= 9999.) {
            r.action(Op::AppendStaminaCounter, {double(index)});
        }
    }
}

double journalInteger(const WorkflowRunner &r, double high) {
    const double n = r.scalar(Op::JournalNumber);
    if (!r.flag(Op::JournalIsNumber) || !std::isfinite(n) || std::floor(n) != n || n < 0. ||
        n > high) {
        r.fail(400.);
    }
    return n;
}

std::array<double, 3> staminaValues(const WorkflowRunner &r) {
    const int count = int(r.scalar(Op::ReadStaminaCounters));
    if (count == 0) {
        return {-1., -1., -1.};
    }
    int selected = 0;
    for (int index = 1; index < count; ++index) {
        if (r.scalar(Op::CounterMaximum, {double(selected)}) <
            r.scalar(Op::CounterMaximum, {double(index)})) {
            selected = index;
        }
    }
    r.action(Op::SelectMainCounter, {double(selected)});
    int backup = 0;
    double rightmost = double((std::numeric_limits<int32_t>::min)());
    const int lineCount = int(r.scalar(Op::StaminaLineCount));
    for (int index = 0; index < lineCount; ++index) {
        if (!r.flag(Op::ParseReserveCounter, {double(index)})) {
            continue;
        }
        const auto rb = r.call(Op::ReserveLineBounds, {double(index)});
        const auto mb = r.call(Op::MainCounterBounds);
        if (rb[0] + rb[1] <= mb[0] &&
            std::abs(r.scalar(Op::ReserveCenterY, {double(index)}) - mb[1]) <=
                1.5 * (std::max)(rb[2], mb[2]) &&
            rb[0] > rightmost) {
            backup = int(r.scalar(Op::ReserveNumber));
            rightmost = rb[0];
        }
    }
    const int current = int(r.scalar(Op::MainCounterCurrent));
    return {double(current), double(backup), double(current + backup)};
}

std::array<double, 3> readStamina(const WorkflowRunner &r, bool waitForCounters) {
    std::array<double, 3> observed{-1., -1., -1.};
    const auto sample = [&] {
        r.action(Op::ReadStaminaText);
        auto values = r.call(Op::StaminaTextValues);
        if (values[0] < 0.) {
            r.action(Op::ReadStaminaScaledText);
            values = r.call(Op::StaminaTextValues);
        }
        observed = values;
        return values[0] >= 0. && values[1] >= 0. && values[2] == values[0] + values[1];
    };
    if (!waitForCounters) {
        sample();
        return observed;
    }
    r.waitForInterval(sample, 10., 0.2);
    if (observed[0] < 0.) {
        r.action(Op::StaminaReadDiagnostic);
    }
    if (observed[0] >= 0. && r.flag(Op::HasInfo)) {
        r.action(Op::CurrentStaminaInfo, {observed[0]});
        r.action(Op::ReserveStaminaInfo, {observed[1]});
    }
    return observed;
}

void cubeRead(const WorkflowRunner &r, bool allowPending) {
    r.action(Op::FreshCubeJournal);
    if (!r.flag(Op::CubeFileExists)) {
        r.action(Op::UseFreshCubeJournal);
        return;
    }
    r.action(Op::ReadCubeJournal);
    r.scalar(Op::ValidateReserved, {4.});
    if (!r.flag(Op::JournalPendingIsBool)) {
        r.fail(401.);
    }
    const bool pending = r.flag(Op::JournalPending);
    const auto days = r.call(Op::JournalDayMatches);
    if (days[2] != 0.) {
        r.fail(408.);
    }
    if (pending && !allowPending && days[1] == 0.) {
        r.fail(402.);
    }
    if (days[0] == 0. && !pending) {
        r.action(Op::UseFreshCubeJournal);
        return;
    }
    const double verified = r.scalar(Op::ValidateVerified, {4.});
    if (verified > r.scalar(Op::JournalReserved)) {
        r.fail(403.);
    }
    if (days[1] != 0. && !allowPending) {
        r.action(Op::UseFreshCubeJournal);
    }
}

void cubeReserve(const WorkflowRunner &r) {
    r.action(Op::CreateJournalDirectory);
    if (!r.flag(Op::LockCubeJournal)) {
        r.fail(404.);
    }
    r.action(Op::ReloadCubeState, {0.});
    if (r.flag(Op::CubePending) || r.scalar(Op::CubeRemaining) == 0. || r.flag(Op::CubeOwned)) {
        r.fail(405.);
    }
    const double used = r.scalar(Op::CubeUsed);
    r.action(Op::SetCubeReserved, {used + 1.});
    r.action(Op::SetCubePending, {1.});
    r.action(Op::WriteCubeJournal);
    r.action(Op::SetCubeOwned, {1.});
}

void cubeVerify(const WorkflowRunner &r) {
    if (!r.flag(Op::CubeOwned)) {
        r.fail(406.);
    }
    if (!r.flag(Op::LockCubeJournal)) {
        r.fail(407.);
    }
    r.action(Op::ReadCurrentCubeJournal, {1.});
    if (!r.flag(Op::CurrentCubeStateMatches) || !r.flag(Op::CubePending)) {
        r.fail(408.);
    }
    r.action(Op::SetCubePending, {0.});
    const double verified = r.scalar(Op::CubeVerified);
    r.action(Op::SetCubeVerified, {verified + 1.});
    r.action(Op::WriteCubeJournal);
    r.action(Op::SetCubeOwned, {0.});
}

void readAccounts(const WorkflowRunner &r) {
    r.action(Op::ReadAccountText);
    const int count = int(r.scalar(Op::AccountTextCount));
    for (int index = 0; index < count; ++index) {
        if (r.flag(Op::AccountTextMatches, {double(index)})) {
            r.action(Op::AppendAccountText, {double(index)});
        }
    }
    r.action(Op::SortAccountText);
}

void currentAccount(const WorkflowRunner &r) {
    if (!r.waitForInterval(
            [&] {
                r.action(Op::ReadAccounts);
                return r.scalar(Op::AccountLineCount) == 1.;
            },
            60., 0.4)) {
        r.action(Op::AccountFailure, {1.});
    }
    r.action(Op::SelectFirstAccountLine);
}

void logoutAccount(const WorkflowRunner &r) {
    r.action(Op::NavEnsureMain, {100.});
    r.action(Op::AccountEscape, {1.5});
    if (!r.waitFor([&] { return r.flag(Op::AccountSettingsFound); }, 10.)) {
        r.action(Op::AccountFailure, {2.});
    }
    r.action(Op::ClickRelative, {0.04, 0.96, 1.});
    r.action(Op::ConfirmAccountLogout);
    r.action(Op::ResetAccountLoggedIn);
    r.action(Op::ReadCurrentAccount);
}

void chooseAccount(const WorkflowRunner &r, bool applySelection) {
    r.action(Op::ReadCurrentAccount);
    r.action(Op::ClickAccountLine, {0.8});
    const int pages = std::clamp(int(r.scalar(Op::AccountPageLimit)), 1, 40);
    for (int page = 0; page < pages; ++page) {
        r.action(Op::ReadAccounts);
        if (r.scalar(Op::AccountLineCount) == 0.) {
            r.action(Op::AccountFailure, {3.});
        }
        r.action(Op::ReadNextAccount);
        if (!applySelection || r.flag(Op::HasSelectedAccount)) {
            break;
        }
        r.action(Op::ClearAccountNames);
        const int count = int(r.scalar(Op::AccountLineCount));
        for (int index = 0; index < count; ++index) {
            r.action(Op::AppendNormalizedAccountName, {double(index)});
        }
        r.action(Op::JoinAccountNames);
        if (r.flag(Op::AccountFingerprintUnchanged)) {
            r.action(Op::AccountEscape, {0.3});
            r.action(Op::ClearSelectedAccount);
            return;
        }
        r.action(Op::StoreAccountFingerprint);
        r.action(Op::ScrollAccountList);
        r.action(Op::Sleep, {0.5});
    }
    if (!applySelection) {
        if (r.flag(Op::HasSelectedAccount)) {
            r.action(Op::ClickAccountLine, {0.5});
        } else {
            r.action(Op::AccountEscape, {0.3});
        }
        if (!r.waitForInterval(
                [&] {
                    r.action(Op::ReadAccounts);
                    if (r.scalar(Op::AccountLineCount) != 1. ||
                        !r.flag(Op::AccountSelectionMatches)) {
                        return false;
                    }
                    r.action(Op::ReadAccountLogin, {1.});
                    return r.flag(Op::HasAccountLogin);
                },
                4., 0.2)) {
            r.action(Op::AccountFailure, {9.});
        }
        return;
    }
    if (!r.flag(Op::HasSelectedAccount)) {
        r.action(Op::AccountFailure, {4.});
    }
    r.action(Op::ClickSelectedAccount, {0.8});
    r.action(Op::ReadExpectedAccount);
    if (!r.waitForInterval(
            [&] {
                r.action(Op::ReadAccounts);
                return r.scalar(Op::AccountLineCount) == 1. && r.flag(Op::AccountSelectionMatches);
            },
            8., 0.3)) {
        r.action(Op::AccountFailure, {5.});
    }
}

void finishCurrentAccount(const WorkflowRunner &r) {
    bool escaped = false;
    std::optional<std::pair<double, double>> worldSince;
    const bool confirmed = r.waitForInterval(
        [&] {
            const auto rs = r.call(Op::AccountReturnScene);
            if (rs[0] == 2.) {
                const double now = r.now();
                if (!worldSince.has_value()) {
                    worldSince = std::make_pair(now, rs[1]);
                    return false;
                }
                return rs[1] != worldSince->second && now - worldSince->first >= 0.5;
            }
            worldSince.reset();
            if (rs[0] == 1. && !escaped) {
                escaped = true;
                r.action(Op::AccountEscape, {0.});
            }
            return false;
        },
        12., 0.25);
    if (!confirmed) {
        r.action(Op::AccountFailure, {10.});
    }
}

void runAccountsFlow(const WorkflowRunner &r) {
    r.action(Op::CreateAccountCycle);
    const int maximum = std::clamp(int(r.scalar(Op::MaximumAccountCount)), 1, 100);
    if (r.flag(Op::IndependentAccountConfig)) {
        r.action(Op::LogoutAccount);
        r.action(Op::ReadAccountLogin, {0.});
        if (!r.flag(Op::HasAccountLogin)) {
            r.action(Op::AccountFailure, {7.});
        }
        r.action(Op::ClickAccountLogin);
        r.action(Op::ResetAccountLoggedIn);
        r.action(Op::NavEnsureMain, {180.});
    }
    r.action(Op::RunAccountDaily);
    if (maximum == 1) {
        finishCurrentAccount(r);
        if (r.flag(Op::HasInfo)) {
            r.action(Op::AccountCountInfo, {1.});
        }
        return;
    }
    r.action(Op::LogoutAccount);
    r.action(Op::CompleteCurrentAccount);
    for (;;) {
        if (r.flag(Op::HasInfo)) {
            const double completed = r.scalar(Op::AccountCycleCount);
            r.action(Op::AccountCountInfo, {completed});
        }
        const bool atLimit = r.scalar(Op::AccountCycleCount) >= double(maximum);
        r.action(Op::ChooseAccount, {!atLimit ? 1. : 0.});
        if (atLimit || !r.flag(Op::HasSelectedAccount)) {
            return;
        }
        r.action(Op::ReadAccountLogin, {0.});
        if (!r.flag(Op::HasAccountLogin)) {
            r.action(Op::AccountFailure, {7.});
        }
        r.action(Op::ClickAccountLogin);
        r.action(Op::ResetAccountLoggedIn);
        r.action(Op::NavEnsureMain, {180.});
        r.action(Op::RunAccountDaily);
        r.action(Op::CompleteSelectedAccount);
        r.action(Op::LogoutAccount);
        r.action(Op::ReadCurrentAccount);
        if (!r.flag(Op::LoggedOutAccountMatches)) {
            r.action(Op::AccountFailure, {8.});
        }
    }
}

} // namespace

bool runDaily(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
              std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::DailyCountKey:
        out[0] = (a[0] == 0.) ? 0. : ((a[0] == 1.) ? 1. : 2.);
        return true;
    case WorkflowMethod::DailyReady:
        out[0] = a[0] >= 100. ? 1. : 0.;
        return true;
    case WorkflowMethod::DailyProgress:
        dailyProgress(r);
        return true;
    case WorkflowMethod::ObserveDailyProgress:
        observeDaily(r);
        return true;
    case WorkflowMethod::DailyDomain:
        if (r.flag(Op::DailyForgeryFirst)) {
            out[0] = 1.;
            return true;
        }
        switch (int(r.scalar(Op::DailyPreferredDomain))) {
        case 0:
            out[0] = 1.;
            break;
        case 1:
            out[0] = 2.;
            break;
        default:
            out[0] = 0.;
            break;
        }
        return true;
    case WorkflowMethod::DailyStatus:
        if (r.flag(Op::HasInfo)) {
            r.action(Op::DailyStatusInfo);
        }
        return true;
    case WorkflowMethod::DailyStage:
        out[0] = dailyStage(r, a[0] != 0.) ? 1. : 0.;
        return true;
    case WorkflowMethod::DailyObservationFailure:
        if (r.flag(Op::HasDailyDiagnostic)) {
            r.action(Op::EmitDailyObservationFailure);
        }
        r.fail(600.);
    default:
        return false;
    }
}

bool runDailyActions(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                     std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::DailyOpen:
        dailyOpen(r, a[0] != 0.);
        return true;
    case WorkflowMethod::DailyClaim:
        dailyClaim(r);
        return true;
    case WorkflowMethod::DailyCompleteStamina:
        dailyCompleteStamina(r);
        return true;
    case WorkflowMethod::DailyFarmCount:
        dailyFarmCount(r, a[0]);
        return true;
    case WorkflowMethod::DailyMail:
        r.action(Op::DailyEnsureMainDefault);
        r.action(Op::DailyMailEscape);
        r.action(Op::ClickRelative, {0.64, 0.95, 1.});
        r.action(Op::ClickRelative, {0.14, 0.9, 1.});
        r.action(Op::NavEnsureMain, {10.});
        return true;
    case WorkflowMethod::DailyBattlePass:
        dailyBattlePass(r);
        return true;
    case WorkflowMethod::DailyValidate:
        dailyValidate(r);
        return true;
    case WorkflowMethod::DailyStaminaBatch:
        out[0] = double(dailyStaminaBatch(r, int(a[0]), int(a[1]), int(a[2]), a[3] != 0.));
        return true;
    case WorkflowMethod::DailyQuotaOperation:
        if (r.scalar(Op::DailyRemainingQuota) != 0.) {
            r.action(Op::FarmDailyQuota);
        }
        return true;
    case WorkflowMethod::DailyQuotaSpent: {
        const int remaining = int(r.scalar(Op::DailyRemainingQuota));
        r.action(Op::StoreDailyRemainingQuota, {double((std::max)(0, remaining - int(a[0])))});
        return true;
    }
    case WorkflowMethod::DailyRun:
        dailyRun(r, a[0] != 0.);
        return true;
    default:
        return false;
    }
}

bool runStamina(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::AccountCubeJournal:
        if (!r.flag(Op::CubeAccountKnown)) {
            r.action(Op::CubeSelectLegacyPath);
            return true;
        }
        r.action(Op::CubeSelectAccountPath);
        if (!r.flag(Op::CubeAccountFileExists) && r.flag(Op::CubeLegacyFileExists)) {
            r.action(Op::CubeReadLegacyJournal);
            if (!r.flag(Op::CubeLegacyAssigned) || r.flag(Op::CubeLegacyAssignedHere)) {
                r.action(Op::CubeCopyLegacyJournal);
                r.action(Op::CubeAssignLegacyJournal);
            }
        }
        return true;
    case WorkflowMethod::ClaimStamina:
        out = claimStamina(r, a[0], a[1], a[2] != 0.);
        return true;
    case WorkflowMethod::UseDailyCube:
        out[0] = useDailyCube(r, a[0] != 0.) ? 1. : 0.;
        return true;
    case WorkflowMethod::StaminaCounters:
        staminaCounters(r);
        return true;
    case WorkflowMethod::JournalInteger:
        out[0] = journalInteger(r, a[0]);
        return true;
    case WorkflowMethod::StaminaValues:
        out = staminaValues(r);
        return true;
    case WorkflowMethod::ReadStamina:
        out = readStamina(r, a[0] != 0.);
        return true;
    case WorkflowMethod::CubeLimit:
        out[0] = double(std::clamp(int(a[0]), 0, 4));
        return true;
    case WorkflowMethod::CubeRemaining:
        out[0] = double((std::max)(0, int(a[0]) - int(a[1])));
        return true;
    case WorkflowMethod::CubeRead:
        cubeRead(r, a[0] != 0.);
        return true;
    case WorkflowMethod::CubeReserve:
        cubeReserve(r);
        return true;
    case WorkflowMethod::CubeVerify:
        cubeVerify(r);
        return true;
    default:
        return false;
    }
}

bool runAccounts(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                 std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::NormalizeAccount:
        r.action(Op::LowerTrimAccount);
        r.action(Op::RemoveAccountWhitespace);
        r.action(Op::ReplaceAccountZeros);
        r.action(Op::ReplaceAccountDomain);
        return true;
    case WorkflowMethod::CompleteAccount:
        r.action(Op::NormalizeCycleAccount);
        if (r.flag(Op::NormalizedAccountEmpty)) {
            r.action(Op::AccountFailure, {0.});
        }
        r.action(Op::InsertCompletedAccount);
        return true;
    case WorkflowMethod::AccountCompleted:
        r.action(Op::NormalizeCycleAccount);
        out = r.call(Op::CycleContainsAccount);
        return true;
    case WorkflowMethod::NextAccount:
        for (int index = 0; index < int(a[0]); ++index) {
            if (!r.flag(Op::NextAccountNameEmpty, {double(index)}) &&
                !r.flag(Op::NextAccountCompleted, {double(index)})) {
                out[0] = double(index);
                return true;
            }
        }
        out[0] = -1.;
        return true;
    case WorkflowMethod::ReadAccounts:
        readAccounts(r);
        return true;
    case WorkflowMethod::CurrentAccount:
        currentAccount(r);
        return true;
    case WorkflowMethod::LogoutAccount:
        logoutAccount(r);
        return true;
    case WorkflowMethod::ChooseAccount:
        chooseAccount(r, a[0] != 0.);
        return true;
    case WorkflowMethod::RunAccounts:
        runAccountsFlow(r);
        return true;
    case WorkflowMethod::AccountCount:
        out = r.call(Op::AccountCycleCount);
        return true;
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
