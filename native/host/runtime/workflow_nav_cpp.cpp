#include "workflow_cpp_common.hpp"
#include "navigation_startup.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace okww::rust::cpp_wf {
namespace {

constexpr std::array<double, 2> kBookWheelPoint{0.53, 0.55};

int32_t retryLimit(const WorkflowRunner &r) {
    if (r.flag(WorkflowOp::InCombat) || r.flag(WorkflowOp::RetryingStep) ||
        !r.flag(WorkflowOp::RecoveryEnabled)) {
        return 0;
    }
    const size_t count = size_t(r.scalar(WorkflowOp::CatalogCount));
    for (size_t i = 0; i < count; ++i) {
        if (r.flag(WorkflowOp::IsCurrentTrigger, {double(i)})) return 0;
    }
    return std::clamp(int32_t(r.scalar(WorkflowOp::RecoveryLimit)), 1, 10);
}

template <class Op> void retry(const WorkflowRunner &r, double label, Op &&operation) {
    const int32_t limit = retryLimit(r);
    const bool previous = r.flag(WorkflowOp::RetryingStep);
    r.action(WorkflowOp::SetRetryingStep, {1.});
    try {
        int32_t attempt = 0;
        for (;;) {
            try {
                operation();
                break;
            } catch (const HostError &) {
                if (r.scalar(WorkflowOp::ExceptionKind) != 2. || attempt >= limit) throw;
                r.action(WorkflowOp::ClearException);
                if (r.flag(WorkflowOp::HasInfo)) {
                    r.action(WorkflowOp::RecoveryNotice,
                             {label, double(attempt + 1), double(limit)});
                }
                r.action(WorkflowOp::Sleep, {0.5});
                r.action(WorkflowOp::Refresh);
                attempt += 1;
            }
        }
    } catch (...) {
        r.action(WorkflowOp::SetRetryingStep, {double(previous ? 1 : 0)});
        throw;
    }
    r.action(WorkflowOp::SetRetryingStep, {double(previous ? 1 : 0)});
}

bool inRealm(const WorkflowRunner &r) {
    return r.flag(WorkflowOp::RealmIcon, {0.7}) && r.flag(WorkflowOp::InTeam) &&
           !r.flag(WorkflowOp::WorldIcon, {0.55});
}

bool inWorld(const WorkflowRunner &r) {
    return r.flag(WorkflowOp::WorldIcon, {0.55}) && r.flag(WorkflowOp::InTeam) &&
           !r.flag(WorkflowOp::RealmIcon, {0.7});
}

bool waitTeamStep(const WorkflowRunner &r, double timeout, bool required, bool back) {
    const bool success = r.observe(
        [&] {
            if (r.flag(WorkflowOp::InTeam)) return true;
            if (back && r.flag(WorkflowOp::CanBackToWorld)) {
                r.action(WorkflowOp::Key, {0., 2.});
            }
            return false;
        },
        timeout, 0.);
    if (!success && required) r.fail(0.);
    if (success) r.action(WorkflowOp::Sleep, {0.5});
    return success;
}

bool waitTeam(const WorkflowRunner &r, double timeout, bool required, bool back) {
    if (!required) return waitTeamStep(r, timeout, required, back);
    bool success = false;
    retry(r, 0., [&] { success = waitTeamStep(r, timeout, required, back); });
    return success;
}

void confirm(const WorkflowRunner &r, bool right) {
    if (!r.flag(WorkflowOp::FindConfirm, {double(right ? 1 : 0)})) r.fail(1.);
    r.action(WorkflowOp::ClickFound, {2.});
}

void exitRealm(const WorkflowRunner &r, double timeout) {
    r.action(WorkflowOp::Key, {0., 1.});
    if (r.observe([&] { return r.flag(WorkflowOp::FindExit, {0.7}); }, 3., 0.)) {
        r.action(WorkflowOp::Sleep, {0.5});
        r.action(WorkflowOp::ClickExitLeft, {1.});
    } else if (r.flag(WorkflowOp::FindConfirm, {1.})) {
        confirm(r, true);
    }
    if (!r.observe(
            [&] {
                if (r.flag(WorkflowOp::DesktopCapture)) return inWorld(r);
                return r.flag(WorkflowOp::InTeam) && !inRealm(r);
            },
            timeout, 0.)) {
        r.fail(2.);
    }
    r.action(WorkflowOp::Sleep, {0.5});
}

void ensureMain(const WorkflowRunner &r, double timeout, bool back, runtime::MainScene scene) {
    using runtime::MainScene;
    using runtime::RaidStartupScene;
    if (scene == MainScene::WorldOrGuide && r.flag(WorkflowOp::BookVisible)) {
        r.action(WorkflowOp::SetLoggedIn, {1.});
        return;
    }
    retry(r, 1., [&] {
        const double duration = r.flag(WorkflowOp::LoggedIn) ? timeout : 600.;
        if (!r.observe(
                [&] {
                    if (scene == MainScene::RaidStartup) {
                        const auto startup = RaidStartupScene(int(r.scalar(WorkflowOp::Condition)));
                        if (startup == RaidStartupScene::WaitForCapture) return false;
                        if (startup == RaidStartupScene::Ready) {
                            r.action(WorkflowOp::SetLoggedIn, {1.});
                            return true;
                        }
                    }
                    if (r.flag(WorkflowOp::InTeam)) {
                        r.action(WorkflowOp::SetLoggedIn, {1.});
                        if (scene != MainScene::RaidStartup && inRealm(r)) exitRealm(r, 120.);
                        return true;
                    }
                    if (r.flag(WorkflowOp::Login) || r.flag(WorkflowOp::MonthlyCard)) return false;
                    if (back && !r.flag(WorkflowOp::LeaveFailedChallenge) &&
                        r.flag(WorkflowOp::CanBackToWorld)) {
                        r.action(WorkflowOp::Key, {0., 2.});
                    }
                    return false;
                },
                duration, 0.)) {
            r.fail(3.);
        }
        r.action(WorkflowOp::Sleep, {0.5});
    });
}

template <class Op> void guardedKeys(const WorkflowRunner &r, Op &&operation) {
    try {
        operation();
    } catch (...) {
        r.action(WorkflowOp::ReleaseInput);
        throw;
    }
}

void verifiedBookPage(const WorkflowRunner &r) {
    r.action(WorkflowOp::Refresh);
    if (r.flag(WorkflowOp::GuidePageMatches)) return;
    for (int attempt = 0; attempt < 3; ++attempt) {
        r.action(WorkflowOp::GuidePageOpen);
        r.action(WorkflowOp::GuidePageSelect);
        if (r.waitForInterval([&] { return r.flag(WorkflowOp::GuidePageMatches); }, 5., 0.25)) {
            return;
        }
        if (attempt < 2) r.action(WorkflowOp::GuidePageRetryInfo, {double(attempt + 1)});
    }
    r.action(WorkflowOp::GuidePageFailure);
    throw HostError{kHostError};
}

bool waitBookTab(const WorkflowRunner &r, double timeout, double settle, bool local) {
    return r.observe(
        [&] {
            r.action(WorkflowOp::ClearTab);
            return (local || !r.flag(WorkflowOp::InTeam)) && r.flag(WorkflowOp::FindBookTab, {0.6});
        },
        timeout, settle);
}

void clickGuideIcon(const WorkflowRunner &r) {
    r.action(WorkflowOp::KeyDown, {1.});
    guardedKeys(r, [&] {
        r.action(WorkflowOp::Sleep, {0.05});
        r.action(WorkflowOp::ClickRelative, {0.77, 0.05, 0.});
        r.action(WorkflowOp::Sleep, {0.02});
        r.action(WorkflowOp::KeyUp, {1.});
    });
}

void openLocalBook(const WorkflowRunner &r) {
    r.action(WorkflowOp::Refresh);
    const bool alreadyOpen = r.flag(WorkflowOp::BookVisible);
    if (!alreadyOpen) {
        ensureMain(r, 30., true, runtime::MainScene::World);
        r.action(WorkflowOp::Key, {5., 0.});
    }
    bool opened = waitBookTab(r, 3., 0.3, true);
    if (!opened && !r.flag(WorkflowOp::BookVisible) && r.flag(WorkflowOp::InTeam)) {
        clickGuideIcon(r);
        opened = waitBookTab(r, 3., 0.3, true);
    }
    if (!opened) {
        if (!r.flag(WorkflowOp::BookVisible) && r.flag(WorkflowOp::InTeam)) r.fail(21.);
        r.fail(4.);
    }
    r.action(WorkflowOp::ClickTab, {1.5});
    if (!r.flag(WorkflowOp::BookVisible) && r.flag(WorkflowOp::InTeam)) r.fail(5.);
}

void openBook(const WorkflowRunner &r, bool reuseExisting) {
    const bool desktop = r.flag(WorkflowOp::DesktopCapture);
    if (desktop && r.flag(WorkflowOp::LocalDesktopGuide)) {
        retry(r, 2., [&] { openLocalBook(r); });
        return;
    }
    retry(r, 2., [&] {
        if (reuseExisting) {
            r.action(WorkflowOp::Refresh);
            r.action(WorkflowOp::ClearTab);
            const bool recognized = !r.flag(WorkflowOp::InTeam) &&
                                    r.flag(WorkflowOp::FindBookTab, {0.6}) &&
                                    waitBookTab(r, 0.8, 0.15, false);
            const bool guideOpen = !recognized && desktop && r.flag(WorkflowOp::BookVisible);
            if (recognized || (guideOpen && waitBookTab(r, 3., 0.15, false))) {
                r.action(WorkflowOp::ClickTab, {1.5});
                if (!r.flag(WorkflowOp::InTeam)) return;
            } else if (guideOpen && r.flag(WorkflowOp::BookVisible)) {
                r.fail(4.);
            }
        }
        ensureMain(r, 30., true, runtime::MainScene::World);
        if (r.flag(WorkflowOp::InTeam)) r.action(WorkflowOp::Key, {5., 4.});
        if (r.flag(WorkflowOp::InTeam)) {
            clickGuideIcon(r);
            r.action(WorkflowOp::Sleep, {4.});
        }
        if (!waitBookTab(r, 3., 0.5, false)) {
            if (desktop && r.flag(WorkflowOp::InTeam)) r.fail(21.);
            r.fail(4.);
        }
        r.action(WorkflowOp::ClickTab, {1.5});
        if (r.flag(WorkflowOp::InTeam)) r.fail(5.);
    });
}

void selectMonster(const WorkflowRunner &r, double maxPages) {
    if (r.flag(WorkflowOp::NormalizedNameEmpty) || !(maxPages >= 1. && maxPages <= 100.)) {
        r.fail(6.);
    }
    r.action(WorkflowOp::ClickRelative, {0.13, 0.14, 0.2});
    r.action(WorkflowOp::KeyDown, {2.});
    guardedKeys(r, [&] {
        r.action(WorkflowOp::Key, {3., 0.});
        r.action(WorkflowOp::KeyUp, {2.});
    });
    r.action(WorkflowOp::Key, {4., 0.});
    r.action(WorkflowOp::ClickRelative, {0.354, 0.137, 0.5});
    r.action(WorkflowOp::Scroll, {80., 0.25, 0.5});
    r.action(WorkflowOp::Sleep, {0.35});
    r.action(WorkflowOp::BuildExpectedName);
    int32_t repeated = 0;
    for (int32_t page = 0; page < int32_t(maxPages); ++page) {
        r.action(WorkflowOp::Refresh);
        const size_t count = size_t(r.scalar(WorkflowOp::ReadMonsterText, {0.7}));
        r.action(WorkflowOp::ClearFingerprint);
        for (size_t i = 0; i < count; ++i) {
            r.action(WorkflowOp::NormalizeMonsterLine, {double(i)});
            if (r.flag(WorkflowOp::MonsterNameMatches)) {
                r.action(WorkflowOp::ClickMonsterLine, {double(i), 0.5});
                return;
            }
            const double y = r.scalar(WorkflowOp::MonsterLineY, {double(i)});
            r.action(WorkflowOp::AppendFingerprint, {r.scalar(WorkflowOp::PixelRound, {y / 8.})});
        }
        repeated = (!r.flag(WorkflowOp::FingerprintEmpty) && r.flag(WorkflowOp::FingerprintMatches))
                       ? repeated + 1
                       : 0;
        if (repeated >= 2) break;
        r.action(WorkflowOp::StoreFingerprint);
        r.action(WorkflowOp::Scroll, {-4., 0.15, 0.65});
        r.action(WorkflowOp::Sleep, {0.25});
    }
    r.fail(7.);
}

void category(const WorkflowRunner &r, double after) {
    const int32_t kind = int32_t(r.scalar(WorkflowOp::CategoryKind));
    double row = 0.;
    switch (kind) {
    case 0: row = 0.4; break;
    case 1: row = 0.3; break;
    case 2: row = 0.49; break;
    case 3: row = 0.73; break;
    case 4: row = 0.61; break;
    case 5: row = 0.83; break;
    case 6: row = 0.86; break;
    default: r.fail(8.);
    }
    r.action(WorkflowOp::Refresh);
    if (r.flag(WorkflowOp::FindBookCategory)) {
        r.action(WorkflowOp::ClickFound, {after});
        return;
    }
    r.action(WorkflowOp::Sleep, {0.4});
    if (kind == 6) r.action(WorkflowOp::ClickRelative, {0.356, 0.882, after});
    r.action(WorkflowOp::ClickRelative, {0.24, row, after});
}

bool waypoint(const WorkflowRunner &r) {
    r.action(WorkflowOp::ClearWaypoint);
    for (int i = 0; i < 2; ++i) {
        if (r.flag(WorkflowOp::FindWaypoint, {double(i), 0.6}) &&
            (!r.flag(WorkflowOp::WaypointExists) ||
             r.scalar(WorkflowOp::ItemConfidence) > r.scalar(WorkflowOp::WaypointConfidence))) {
            r.action(WorkflowOp::StoreWaypoint);
        }
    }
    return r.flag(WorkflowOp::WaypointExists);
}

void teleport(const WorkflowRunner &r) {
    r.action(WorkflowOp::Sleep, {2.});
    const size_t count = size_t(r.scalar(WorkflowOp::WaypointCandidates));
    const auto frame = r.call(WorkflowOp::WaypointFrameSize);
    struct Cand {
        size_t index;
        double x, y;
    };
    std::vector<Cand> candidates;
    const double dedupe = std::max(1., frame[0] / 1920. * 30.);
    for (size_t i = 0; i < std::min<size_t>(count, 256); ++i) {
        const auto pt = r.call(WorkflowOp::WaypointGeometry, {double(i)});
        const bool dup = std::any_of(candidates.begin(), candidates.end(), [&](const Cand &c) {
            return std::abs(pt[0] - c.x) <= dedupe && std::abs(pt[1] - c.y) <= dedupe;
        });
        if (!dup) candidates.push_back({i, pt[0], pt[1]});
    }
    const auto dist = [&](const Cand &c) {
        const double dx = c.x - frame[0] / 2., dy = c.y - frame[1] / 2.;
        return dx * dx + dy * dy;
    };
    std::sort(candidates.begin(), candidates.end(),
              [&](const Cand &a, const Cand &b) { return dist(a) < dist(b); });
    if (candidates.empty()) r.fail(9.);
    bool foundTravel = false;
    for (const auto &c : candidates) {
        r.action(WorkflowOp::SelectWaypointCandidate, {double(c.index)});
        r.action(WorkflowOp::ClickWaypoint, {1.});
        if (r.observe([&] { return r.flag(WorkflowOp::FindTravel); }, 3., 0.)) {
            foundTravel = true;
            break;
        }
        r.action(WorkflowOp::CloseWaypointSelection);
    }
    if (!foundTravel) r.fail(10.);
    r.action(WorkflowOp::ClickTravelRight, {1.});
    waitTeam(r, 20., true, false);
    r.action(WorkflowOp::Sleep, {2.});
}

void heal(const WorkflowRunner &r) {
        ensureMain(r, 120., true, runtime::MainScene::World);
    r.action(WorkflowOp::DefaultBookName);
    openBook(r, false);
    r.action(WorkflowOp::CrownlessName, {r.scalar(WorkflowOp::LanguageKind)});
    selectMonster(r, 40.);
    r.action(WorkflowOp::ClickRelative, {0.89, 0.92, 1.});
    if (!r.observe([&] { return waypoint(r); }, 6., 0.)) r.fail(11.);
    teleport(r);
    r.action(WorkflowOp::Sleep, {5.});
}

void waitTravel(const WorkflowRunner &r) {
    retry(r, 3., [&] {
        if (!r.observe([&] { return r.flag(WorkflowOp::TravelButton); }, 10., 0.)) r.fail(12.);
    });
}

void startChallenge(const WorkflowRunner &r) {
    retry(r, 4., [&] {
        const bool found = r.observe(
            [&] {
                if (r.flag(WorkflowOp::FindStartChallenge)) {
                    r.action(WorkflowOp::StoreMatchPoint);
                    return true;
                }
                if (r.flag(WorkflowOp::FindChallengeText)) {
                    r.action(WorkflowOp::StoreTextPoint);
                    return true;
                }
                if (r.flag(WorkflowOp::NoEchoDrop)) {
                    if (!r.flag(WorkflowOp::AdvancedSkillMode)) r.fail(13.);
                    confirm(r, true);
                }
                return false;
            },
            10., 0.2);
        if (!found) r.fail(14.);
        r.action(WorkflowOp::Sleep, {0.5});
        r.action(WorkflowOp::ClickPoint, {1.});
        r.observe([&] { return r.flag(WorkflowOp::SkipConfirm); }, 3., 0.);
    });
}

double bookScroll(const WorkflowRunner &r, double serial, double total, double top) {
    if (serial < 1. || total < 1. || serial > total || top < 0. || top >= 0.8806) r.fail(15.);
    const size_t count = size_t(r.scalar(WorkflowOp::StructureCount));
    int32_t sum = 0, cross = 0;
    for (size_t i = 0; i < count; ++i) {
        const int32_t n = int32_t(r.scalar(WorkflowOp::StructureValue, {double(i)}));
        if (n <= 0) r.fail(16.);
        sum += n;
        if (serial > double(sum)) cross += 1;
        else break;
    }
    const double height = 0.8806 - top - (count == 0 ? 0. : double(count - 1) * 0.028);
    if (height <= 0.) r.fail(17.);
    const double value = top + height / total * serial + double(cross) * 0.028;
    return value < 0.8806 ? value : 0.8806;
}

bool bookPageSame(const WorkflowRunner &r, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        const auto ev = r.call(WorkflowOp::CompareBookRows, {double(i), double(i), 1.});
        if ((ev[0] < 0.86 && !(i == 0 && count >= 3 && ev[2] != 0.)) ||
            std::abs(ev[1]) > 0.008) {
            return false;
        }
    }
    return count > 0;
}

std::optional<std::pair<size_t, bool>> bookPageOverlap(const WorkflowRunner &r, size_t previous,
                                                       size_t current) {
    std::optional<std::pair<size_t, bool>> best;
    double bestScore = 0.;
    bool ambiguous = false;
    for (size_t offset = 0; offset < previous; ++offset) {
        const size_t overlap = std::min(previous - offset, current);
        if (overlap < 2) continue;
        int32_t matched = 0;
        double score = 0.;
        bool invalid = false;
        std::optional<double> displacement;
        for (size_t i = 0; i < overlap; ++i) {
            const auto ev = r.call(WorkflowOp::CompareBookRows, {double(offset + i), double(i), 0.});
            const double val = ev[0];
            if (val >= 0.82 && ev[1] >= -0.008 &&
                (!displacement.has_value() || std::abs(*displacement - ev[1]) <= 0.012)) {
                if (!displacement) displacement = ev[1];
                matched += 1;
                score += val;
            } else if (i != 0 && i + 1 != overlap) {
                invalid = true;
            }
        }
        const double quality = double(matched) + score / double(overlap);
        if (!invalid && matched >= 2) {
            if (quality > bestScore + 0.08) {
                best = {offset, displacement.has_value() && *displacement > 0.008};
                bestScore = quality;
                ambiguous = false;
            } else if (std::abs(quality - bestScore) <= 0.08) {
                ambiguous = true;
            }
        }
    }
    if (ambiguous) return std::nullopt;
    if (best) return best;
    // Allow a single-row boundary overlap only on an unambiguous exact title match
    // that genuinely moved upward, so 3-row scrolls still advance cleanly.
    if (previous >= 2 && current >= 2) {
        const auto tail = r.call(WorkflowOp::CompareBookRows, {double(previous - 1), 0., 0.});
        if (tail[0] >= 0.99 && tail[1] > 0.08) {
            bool unique = true;
            for (size_t j = 1; j < current; ++j) {
                const auto other = r.call(WorkflowOp::CompareBookRows, {double(previous - 1), double(j), 0.});
                if (other[0] >= 0.82) {
                    unique = false;
                    break;
                }
            }
            if (unique) return std::pair<size_t, bool>{previous - 1, true};
        }
    }
    return std::nullopt;
}

std::optional<std::pair<size_t, bool>> settledBookOverlap(const WorkflowRunner &r, size_t previous,
                                                          size_t &current) {
    for (int sample = 0; sample < 6; ++sample) {
        if (const auto res = bookPageOverlap(r, previous, current)) return res;
        if (sample < 5) {
            r.action(WorkflowOp::Sleep, {0.2});
            current = size_t(r.scalar(WorkflowOp::ReadProceedRows));
        }
    }
    return std::nullopt;
}

size_t locateBookEntry(const WorkflowRunner &r, double serial, double total, bool fromEnd) {
    if (!std::isfinite(serial) || std::trunc(serial) != serial || !std::isfinite(total) ||
        std::trunc(total) != total || serial < 1. || serial > total || total > 1000.) {
        r.fail(15.);
    }
    size_t count = 0;
    const auto [wx, wy] = kBookWheelPoint;
    auto resetList = [&](bool checkCurrentFirst) {
        bool topReady = false;
        if (checkCurrentFirst && !fromEnd) {
            count = size_t(r.scalar(WorkflowOp::ReadProceedRows));
            auto atTop = [&](size_t rows) {
                const double b = r.scalar(WorkflowOp::BookAtTop, {0.});
                return b == 1. || (b < 0. && double(rows) == total);
            };
            if (count > 0 && atTop(count)) {
                r.action(WorkflowOp::StoreBookRows);
                r.action(WorkflowOp::Sleep, {0.2});
                const size_t obs = size_t(r.scalar(WorkflowOp::ReadProceedRows));
                topReady = obs == count && bookPageSame(r, count) && atTop(obs);
                count = obs;
            }
        }
        for (int resetAttempt = 0; resetAttempt < 3 && !topReady; ++resetAttempt) {
            r.action(WorkflowOp::Scroll, {fromEnd ? -100. : 100., wx, wy});
            r.action(WorkflowOp::Sleep, {0.45});
            count = size_t(r.scalar(WorkflowOp::ReadProceedRows));
            for (int s = 0; s < 10; ++s) {
                r.action(WorkflowOp::StoreBookRows);
                r.action(WorkflowOp::Sleep, {0.2});
                const size_t obs = size_t(r.scalar(WorkflowOp::ReadProceedRows));
                const bool stable = obs == count && count > 0 && bookPageSame(r, count);
                count = obs;
                if (stable) {
                    const double boundary = r.scalar(WorkflowOp::BookAtTop, {double(fromEnd ? 1 : 0)});
                    topReady = boundary == 1. || (boundary < 0. && double(count) == total);
                    if (topReady) break;
                    if (resetAttempt == 2 && boundary < 0.) {
                        topReady = true;
                        break;
                    }
                }
            }
        }
        return topReady;
    };
    if (!resetList(true)) {
        r.action(WorkflowOp::BookSelectionFailure, {serial, total, 0.});
        throw HostError{kHostError};
    }
    size_t first = 1;
    int32_t stalled = 0;
    int scrollMode = 0;
    std::optional<size_t> target;
    const size_t maxSteps = (std::min)(size_t(total) * 6 + 24, size_t(240));
    for (size_t step = 0; step < maxSteps; ++step) {
        r.action(WorkflowOp::Checkpoint);
        const size_t req = fromEnd ? (count >= size_t(serial) ? count - size_t(serial) + 1 : 0)
                                   : size_t(serial);
        if (fromEnd && count < size_t(serial)) break;
        if (req >= first && req < first + count) {
            const size_t index = req - first;
            r.action(WorkflowOp::StoreBookRows);
            for (int s = 0; s < 5; ++s) {
                r.action(WorkflowOp::Sleep, {0.2});
                const size_t obs = size_t(r.scalar(WorkflowOp::ReadProceedRows));
                if (obs == count && bookPageSame(r, count)) {
                    target = index;
                    break;
                }
            }
            break;
        }
        r.action(WorkflowOp::StoreBookRows);
        if (scrollMode == 0) {
            r.action(WorkflowOp::Scroll, {-2., wx, wy});
        } else if (scrollMode == 1) {
            r.action(WorkflowOp::Scroll, {-1., wx, wy});
        } else {
            r.action(WorkflowOp::Scroll, {0., wx, 0.72, 0.44});
        }
        r.action(WorkflowOp::Sleep, {0.45});
        size_t obs = size_t(r.scalar(WorkflowOp::ReadProceedRows));
        if (const auto res = settledBookOverlap(r, count, obs)) {
            stalled = (res->first != 0 || res->second) ? 0 : stalled + 1;
            first += res->first;
            count = obs;
        } else if (!fromEnd && scrollMode < 2) {
            ++scrollMode;
            if (!resetList(false)) {
                r.action(WorkflowOp::BookSelectionFailure, {serial, total, 0.});
                throw HostError{kHostError};
            }
            first = 1;
            stalled = 0;
            continue;
        } else {
            r.action(WorkflowOp::BookSelectionFailure, {serial, total, 2.});
            throw HostError{kHostError};
        }
        if (stalled >= 5 || (stalled >= 2 && r.scalar(WorkflowOp::BookAtTop, {2.}) == 1.)) break;
    }
    if (!target) {
        r.action(WorkflowOp::BookSelectionFailure, {serial, total, 1.});
        throw HostError{kHostError};
    }
    return *target;
}

size_t locateLastBookEntry(const WorkflowRunner &r, double serial, double total) {
    const auto [wx, wy] = kBookWheelPoint;
    for (int attempt = 0; attempt <= 1; ++attempt) {
        if (attempt > 0) {
            r.action(WorkflowOp::Scroll, {-100., wx, wy});
            r.action(WorkflowOp::Sleep, {0.45});
        }
        for (int s = 0; s < (attempt == 0 ? 1 : 12); ++s) {
            const size_t count = size_t(r.scalar(WorkflowOp::ReadProceedRows));
            if (count >= 2 && r.scalar(WorkflowOp::BookAtTop, {2.}) == 1.) {
                r.action(WorkflowOp::StoreBookRows);
                r.action(WorkflowOp::Sleep, {0.3});
                const size_t obs = size_t(r.scalar(WorkflowOp::ReadProceedRows));
                if (obs == count && r.scalar(WorkflowOp::BookAtTop, {2.}) == 1. &&
                    bookPageSame(r, count)) {
                    return count - 1;
                }
            } else if (attempt != 0) {
                r.action(WorkflowOp::Sleep, {0.25});
            }
        }
    }
    r.action(WorkflowOp::BookSelectionFailure, {serial, total, 3.});
    throw HostError{kHostError};
}

bool selectEntry(const WorkflowRunner &r, double serial, double total, double mode) {
    const bool fromEnd = mode == 1.;
    const size_t index = (mode == 2.) ? locateLastBookEntry(r, serial, total)
                                      : locateBookEntry(r, serial, total, fromEnd);
    r.action(WorkflowOp::StoreBookRows);
    const double signedSerial = fromEnd ? -serial : serial;
    bool confirmed = false;
    auto waitForEntry = [&] {
        return r.observe(
            [&] {
                if (r.flag(WorkflowOp::FindNextInterface)) return true;
                if (!confirmed && r.flag(WorkflowOp::WeeklyTeleport) &&
                    r.flag(WorkflowOp::EarlyTeleportWarning)) {
                    confirm(r, true);
                    confirmed = true;
                }
                return false;
            },
            10., 0.5);
    };
    r.action(WorkflowOp::ClickProceedRow, {double(index), 0.6, signedSerial});
    if (!waitForEntry()) {
        if (!confirmed && r.flag(WorkflowOp::BookEntryStillVisible, {double(index)})) {
            r.action(WorkflowOp::Sleep, {0.25});
            if (r.flag(WorkflowOp::BookEntryStillVisible, {double(index)})) {
                r.action(WorkflowOp::ClickProceedRow, {double(index), 0.6, signedSerial});
                if (waitForEntry()) return r.flag(WorkflowOp::NextIsTeamClose);
            }
        }
        r.action(WorkflowOp::BookEntryTransitionFailure, {double(index)});
        r.fail(20.);
    }
    return r.flag(WorkflowOp::NextIsTeamClose);
}

} // namespace

bool runNavigation(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t,
                   std::array<double, 3> &out) {
    double value = 0.;
    switch (method) {
    case WorkflowMethod::BookScroll:
        value = bookScroll(r, a[0], a[1], a[2]);
        break;
    case WorkflowMethod::RetryLimit:
        value = double(retryLimit(r));
        break;
    case WorkflowMethod::Retry:
        retry(r, -1., [&] { r.action(WorkflowOp::Operation); });
        break;
    case WorkflowMethod::Observe:
        value = double(r.observe([&] { return r.flag(WorkflowOp::Condition); }, a[0], a[1]) ? 1 : 0);
        break;
    case WorkflowMethod::WaitMatch:
        value = double(r.observe([&] { return r.flag(WorkflowOp::FindNamed); }, a[0], a[1]) ? 1 : 0);
        break;
    case WorkflowMethod::InRealm:
        value = double(inRealm(r) ? 1 : 0);
        break;
    case WorkflowMethod::InWorld:
        value = double(inWorld(r) ? 1 : 0);
        break;
    case WorkflowMethod::WaitTeam:
        value = double(waitTeam(r, a[0], a[1] != 0., a[2] != 0.) ? 1 : 0);
        break;
    case WorkflowMethod::Confirm:
        confirm(r, a[0] != 0.);
        break;
    case WorkflowMethod::ExitRealm:
        exitRealm(r, a[0]);
        break;
    case WorkflowMethod::EnsureMain:
        ensureMain(r, a[0], a[1] != 0., runtime::MainScene(int(a[2])));
        break;
    case WorkflowMethod::OpenBook:
        openBook(r, a[0] != 0.);
        break;
    case WorkflowMethod::VerifiedBookPage:
        verifiedBookPage(r);
        break;
    case WorkflowMethod::SelectMonster:
        selectMonster(r, a[0]);
        break;
    case WorkflowMethod::Category:
        category(r, a[0]);
        break;
    case WorkflowMethod::Waypoint:
        value = double(waypoint(r) ? 1 : 0);
        break;
    case WorkflowMethod::Teleport:
        teleport(r);
        break;
    case WorkflowMethod::Heal:
        heal(r);
        break;
    case WorkflowMethod::Travel:
        waitTravel(r);
        break;
    case WorkflowMethod::StartChallenge:
        startChallenge(r);
        break;
    case WorkflowMethod::SelectEntry:
        value = double(selectEntry(r, a[0], a[1], a[2]) ? 1 : 0);
        break;
    default:
        return false;
    }
    out = {value, 0., 0.};
    return true;
}

} // namespace okww::rust::cpp_wf
