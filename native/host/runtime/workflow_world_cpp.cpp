#include "workflow_cpp_common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

constexpr double kEchoPromptAbsent = 0.;
constexpr double kEchoPromptActive = 1.;
constexpr double kEchoPromptBelow = 2.;
constexpr double kPi = 3.14159265358979323846;

bool worldFindInteract(const WorkflowRunner &r) {
    r.action(Op::WorldFindInteract);
    if (!r.flag(Op::WorldHasMatch) || r.flag(Op::WorldPatternEmpty)) {
        return r.flag(Op::WorldHasMatch);
    }
    r.waitForInterval(
        [&] {
            r.action(Op::WorldReadInteractWhite);
            return r.scalar(Op::WorldInteractWhite) > 0.5;
        },
        1., 0.01);
    if (r.scalar(Op::WorldInteractWhite) < 0.5) {
        r.action(Op::WorldClearMatch);
        return false;
    }
    r.action(Op::WorldReadInteractText);
    if (r.flag(Op::WorldHasInteractText)) {
        if (r.flag(Op::WorldInteractTextBelow)) {
            r.action(Op::WorldScrollInteract);
        }
        return true;
    }
    r.action(Op::WorldClearMatch);
    return false;
}

bool worldPickEcho(const WorkflowRunner &r, bool dismissClaim) {
    r.action(Op::Refresh);
    const double prompt = r.scalar(Op::ReadEchoPickupPrompt);
    if (prompt == kEchoPromptBelow) {
        const double previous = r.scalar(Op::EchoPickupFrame);
        r.action(Op::WorldScrollInteract);
        if (!r.waitForInterval(
                [&] {
                    return r.scalar(Op::EchoPickupFrame) != previous &&
                           r.scalar(Op::ReadEchoPickupPrompt) == kEchoPromptActive;
                },
                1., 0.1)) {
            return false;
        }
    } else if (prompt != kEchoPromptActive) {
        return false;
    }
    double previous = r.scalar(Op::EchoPickupFrame);
    r.action(Op::WorldKeyF, {0.1});
    bool hasAbsentSince = false;
    double absentSince = 0.;
    bool blocked = false;
    const bool outcome = r.waitForInterval(
        [&] {
            const double frame = r.scalar(Op::EchoPickupFrame);
            if (frame == previous) {
                return false;
            }
            previous = frame;
            if (r.flag(Op::WorldClaimDialog)) {
                blocked = true;
                return true;
            }
            if (!r.flag(Op::InTeam) || r.scalar(Op::ReadEchoPickupPrompt) != kEchoPromptAbsent) {
                hasAbsentSince = false;
                return false;
            }
            const double now = r.now();
            if (hasAbsentSince) {
                return now - absentSince >= 0.22;
            }
            hasAbsentSince = true;
            absentSince = now;
            return false;
        },
        1.8, 0.1);
    if (blocked && dismissClaim) {
        r.action(Op::WorldDismissClaim);
    }
    return outcome && !blocked;
}

void worldMoveDirection(const WorkflowRunner &r) {
    if (r.flag(Op::WorldSameDirection)) {
        return;
    }
    if (!r.flag(Op::WorldOldDirectionEmpty)) {
        r.action(Op::WorldOldDirectionUp);
        r.action(Op::WorldClearOldDirection);
        r.action(Op::Sleep, {0.01});
    }
    if (!r.flag(Op::WorldNewDirectionEmpty)) {
        r.action(Op::WorldNewDirectionDown);
        r.action(Op::WorldStoreDirection);
    }
}

bool worldWalkUntil(const WorkflowRunner &r, const double *a) {
    const double timeout = a[0];
    const bool running = a[1] != 0.;
    const bool required = a[2] != 0.;
    const double post = a[3];
    if (!std::isfinite(timeout) || timeout < 0. || post < 0.) {
        r.action(Op::WorldFailure, {0.});
    }
    if (timeout == 0.) {
        return false;
    }
    r.action(Op::CreateWorldMovement);
    r.action(Op::WorldMovementRequestedDirection);
    if (running) {
        r.action(Op::WorldMovementRun);
    }
    const bool found = r.waitForInterval([&] { return r.flag(Op::WorldCondition); }, timeout, 0.02);
    if (found && post > 0.) {
        r.action(Op::Sleep, {post});
    }
    r.action(Op::WorldMovementStop);
    if (!found && required) {
        r.action(Op::WorldFailure, {1.});
    }
    return found;
}

bool worldWalkInteract(const WorkflowRunner &r, const double *a) {
    if (r.flag(Op::WorldFindRequestedInteract)) {
        return true;
    }
    r.action(Op::WorldMiddleClick, {0.01});
    r.action(Op::Sleep, {0.2});
    if (a[2] > 0. && r.flag(Op::WorldWalkInteractUntil, {1., a[2], a[4], a[1], a[3]})) {
        return true;
    }
    return r.flag(Op::WorldWalkInteractUntil, {0., a[0], a[4], a[1], a[3]});
}

bool worldWalkEcho(const WorkflowRunner &r, double timeout, double threshold) {
    r.action(Op::CreateWorldMovement);
    const double end = r.now() + timeout;
    double noEcho = -1.;
    bool moving = false;
    while (r.now() < end) {
        r.action(Op::Sleep, {0.001});
        const double prompt = r.scalar(Op::ReadEchoPickupPrompt);
        if (prompt == kEchoPromptActive || prompt == kEchoPromptBelow) {
            r.action(Op::WorldMovementStop);
            if (r.flag(Op::WorldPickEchoOnly)) {
                return true;
            }
            moving = false;
        }
        if (r.flag(Op::WorldHasCombat) && r.flag(Op::WorldCombat)) {
            r.action(Op::WorldMovementStop);
            return false;
        }
        r.action(Op::WorldReadEchoes, {threshold});
        if (r.scalar(Op::WorldEchoCount) == 0.) {
            if (noEcho < 0.) {
                noEcho = r.now();
            } else if (r.now() - noEcho > 3.) {
                break;
            }
        } else {
            noEcho = -1.;
        }
        r.action(Op::WorldMoveEchoDirection, {moving ? 1. : 0.});
        moving = true;
        if (r.flag(Op::WorldHasUpdate)) {
            r.action(Op::WorldUpdate);
        }
    }
    r.action(Op::WorldMovementStop);
    return false;
}

std::array<double, 3> worldFindEcho(const WorkflowRunner &r, const double *a) {
    if (r.flag(Op::WorldPickEchoOnly)) {
        r.action(Op::Sleep, {0.5});
        return {1., 1., 0.};
    }
    double maximum = 0.;
    for (int index = 0; index < 4; ++index) {
        if (a[1] != 0.) {
            r.action(Op::WorldCenterCamera);
        }
        r.action(Op::WorldReadEchoes, {a[3]});
        const double count = r.scalar(Op::WorldEchoCount);
        maximum = (std::max)(maximum, count);
        if (count != 0.) {
            return {r.scalar(Op::WorldWalkEcho, {a[2], 0.5}), maximum > 1. ? 1. : 0., 0.};
        }
        r.action(Op::WorldReadFrontBox);
        if (a[0] != 0. && r.scalar(Op::WorldFrontColor) > 0.02) {
            return {r.scalar(Op::WorldWalkEcho, {8., 0.5}), maximum > 1. ? 1. : 0., 0.};
        }
        if (a[1] == 0. && index == 0) {
            return {0., maximum > 1. ? 1. : 0., 0.};
        }
        r.action(Op::WorldTapDirection, {1., 0.5, 0.05});
    }
    r.action(Op::WorldCenterCamera);
    return {0., maximum > 1. ? 1. : 0., 0.};
}

bool worldWalkBox(const WorkflowRunner &r, const double *a) {
    if (!r.flag(Op::WorldHasFind) || !std::isfinite(a[0]) || a[0] <= 0. || a[0] > 180.) {
        r.action(Op::WorldMovementFailure, {0.});
    }
    const double deadline = r.now() + a[0];
    if (r.flag(Op::WorldHasEnd) &&
        !r.waitFor([&] { return r.flag(Op::WorldEnd) || r.flag(Op::WorldProbeFind); }, a[0])) {
        return false;
    }
    r.action(Op::CreateWorldMovement);
    int last = -1;
    bool centered = false;
    bool ended = false;
    bool running = false;
    while (r.now() < deadline) {
        r.action(Op::Sleep, {0.001});
        if (r.flag(Op::WorldHasEnd) && r.flag(Op::WorldEnd)) {
            ended = true;
            break;
        }
        r.action(Op::WorldReadFind);
        if (r.flag(Op::WorldHasCandidate)) {
            r.action(Op::WorldStoreWalkTarget);
        }
        int next = 0;
        if (!r.flag(Op::WorldHasWalkTarget)) {
            switch (last) {
            case 0:
                next = 2;
                break;
            case 2:
                next = 0;
                break;
            case 1:
                next = 3;
                break;
            case 3:
                next = 1;
                break;
            default:
                next = 0;
                break;
            }
        } else {
            const auto pt = r.call(Op::WorldWalkTargetPoint);
            const double width = r.scalar(Op::WorldFrameWidth);
            const double y = (std::max)(0., pt[1] - pt[2] * a[1]);
            const double dx = pt[0] - width * 0.5;
            centered = centered || std::abs(dx) <= width * (last < 0 ? 0.04 : a[2]);
            if (!centered) {
                next = dx > 0. ? 3 : 1;
            } else {
                const double center = last == 2 ? 0.45 : (last == 0 ? 0.6 : 0.5);
                next = y > pt[2] * center ? 2 : 0;
            }
        }
        r.action(Op::WorldMoveDirectionId, {double(next)});
        last = next;
        if (running) {
            if (!r.flag(Op::WorldOnWall)) {
                r.action(Op::WorldMovementStopRunning);
                running = false;
            }
        } else if (next == 0 && r.flag(Op::WorldOnWall)) {
            r.action(Op::WorldMovementRun);
            running = true;
        }
        if (a[3] != 0. && next == 0 && r.flag(Op::WorldHookFound)) {
            r.action(Op::WorldUseHook);
        }
    }
    r.action(Op::WorldMovementStop);
    return r.flag(Op::WorldHasEnd) ? ended : (last >= 0);
}

bool worldFollowBoss(const WorkflowRunner &r, double timeout, double threshold) {
    if (!r.flag(Op::WorldHasCombat)) {
        r.action(Op::WorldMovementFailure, {2.});
    }
    r.action(Op::WorldCenterCamera);
    r.action(Op::CreateWorldMovement);
    bool forward = false;
    const double end = r.now() + timeout;
    while (r.now() < end) {
        r.action(Op::Sleep, {0.01});
        if (r.flag(Op::WorldCombat)) {
            r.action(Op::WorldMovementStop);
            return true;
        }
        const double angle = r.scalar(Op::WorldBossMinimapTurn, {threshold});
        if (forward && ((angle >= 10. && angle <= 80.) || (angle >= -80. && angle <= -10.))) {
            const double key = angle > 0. ? 3. : 1.;
            r.action(Op::WorldDirectionDown, {key});
            try {
                r.action(Op::Sleep, {0.1});
                r.action(Op::WorldMiddleClick, {0.1});
                r.action(Op::WorldDirectionUp, {key});
                r.action(Op::Sleep, {0.01});
            } catch (const HostError &) {
                r.action(Op::ClearException);
                r.action(Op::WorldReleaseInput);
                r.action(Op::RethrowHandled);
                throw HostError{kHostError};
            }
            continue;
        }
        int direction = 2;
        if (angle >= -45. && angle <= 45.) {
            direction = 0;
        } else if (angle > 45. && angle <= 135.) {
            direction = 3;
        } else if (angle > -135. && angle <= -45.) {
            direction = 1;
        }
        if (!forward || direction != 0) {
            if (forward) {
                r.action(Op::WorldMovementStop);
                r.waitFor([&] { return r.flag(Op::WorldCombat); }, 0.2);
            }
            if (direction != 0) {
                r.action(Op::WorldTapDirection, {double(direction), 0.5, 0.05});
            }
            r.action(Op::WorldCenterCamera);
            r.action(Op::WorldMoveDirectionId, {0.});
            r.waitFor([&] { return r.flag(Op::WorldCombat); }, 0.2);
            r.action(Op::WorldMovementRun);
            forward = true;
            r.waitFor([&] { return r.flag(Op::WorldCombat); }, 1.);
        }
    }
    r.action(Op::WorldMovementStop);
    return r.flag(Op::WorldCombat);
}

} // namespace

bool runWorld(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
              std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    case WorkflowMethod::WorldFSearchBox: {
        const auto box = r.call(Op::WorldInteractBox);
        const double h = r.scalar(Op::WorldInteractBoxHeight);
        r.action(Op::WorldStoreSearchBox,
                 {std::nearbyint(box[0] - 0.3 * box[2]), box[1] - 5. * h,
                  std::nearbyint(box[2] * 1.65), std::nearbyint(h * 7.5)});
        return true;
    }
    case WorkflowMethod::WorldFindInteract:
        out[0] = worldFindInteract(r) ? 1. : 0.;
        return true;
    case WorkflowMethod::WorldDialogInteract:
        r.action(Op::WorldReadUnfilteredInteract);
        if (r.flag(Op::WorldHasMatch)) {
            r.action(Op::WorldFindDialogDots);
            out[0] = r.flag(Op::WorldHasDialogDots) ? 1. : 0.;
        }
        return true;
    case WorkflowMethod::WorldClaimDialog:
        out[0] = (!r.flag(Op::InTeam) && r.flag(Op::WorldClaimCancelFound)) ? 1. : 0.;
        return true;
    case WorkflowMethod::WorldDismissClaim:
        if (r.waitFor([&] { return r.flag(Op::WorldClaimDialog); }, 1.5)) {
            r.action(Op::Sleep, {0.5});
            r.action(Op::WorldEscape, {0.5});
            out[0] = 1.;
        }
        return true;
    case WorkflowMethod::WorldPick:
        if (a[1] != 0.) {
            out[0] = worldPickEcho(r, a[0] != 0.) ? 1. : 0.;
        } else if (r.flag(Op::WorldFindPick, {0.})) {
            r.action(Op::WorldKeyF, {1.});
            out[0] = (a[0] == 0. || !r.flag(Op::WorldDismissClaim)) ? 1. : 0.;
        }
        return true;
    case WorkflowMethod::WorldMoveDirection:
        worldMoveDirection(r);
        return true;
    case WorkflowMethod::WorldMoveRun:
        r.action(Op::Sleep, {0.1});
        r.action(Op::WorldRightDown);
        r.action(Op::WorldStoreRunning, {1.});
        return true;
    case WorkflowMethod::WorldMoveStopRunning:
        if (r.flag(Op::WorldMovementRunning)) {
            r.action(Op::WorldRightUp);
            r.action(Op::WorldStoreRunning, {0.});
        }
        return true;
    case WorkflowMethod::WorldMoveStop:
        r.action(Op::WorldMovementClearDirection);
        if (r.flag(Op::WorldMovementRunning)) {
            r.action(Op::Sleep, {0.1});
            r.action(Op::WorldRightUp);
            r.action(Op::WorldStoreRunning, {0.});
        }
        return true;
    case WorkflowMethod::WorldMoveDrop:
        if (!r.flag(Op::WorldOldDirectionEmpty) || r.flag(Op::WorldMovementRunning)) {
            r.action(Op::WorldReleaseInput);
        }
        return true;
    case WorkflowMethod::WorldEchoes: {
        if (!r.flag(Op::WorldHasDetector)) {
            r.action(Op::WorldFailure, {2.});
        }
        r.action(Op::Checkpoint);
        r.action(Op::WorldDetectEchoes, {a[0]});
        r.action(Op::Checkpoint);
        const int echoCount = int(r.scalar(Op::WorldEchoCount));
        for (int index = 0; index < echoCount; ++index) {
            r.action(Op::WorldFlattenEcho, {double(index)});
        }
        return true;
    }
    case WorkflowMethod::WorldCenterCamera:
        r.action(Op::WorldCenterMiddleClick);
        r.action(Op::Sleep, {1.});
        return true;
    case WorkflowMethod::WorldCircleEcho: {
        const int circles = int(a[0]);
        if (circles < 0 || circles > 20) {
            r.action(Op::WorldFailure, {3.});
        }
        int index = 0;
        double duration = 0.8;
        for (int countIdx = 0; countIdx < circles; ++countIdx) {
            for (int key = 0; key < 4; ++key) {
                if (index > 2 && (index + 1) % 2 == 0 && !(countIdx == circles - 1 && key == 3)) {
                    duration += 0.8;
                }
                if (r.flag(Op::WorldCircleWalk, {double(key), duration}) &&
                    r.flag(Op::WorldPickEchoOnly)) {
                    out[0] = 1.;
                    return true;
                }
                index += 1;
            }
        }
        return true;
    }
    case WorkflowMethod::WorldTreasure:
        r.action(Op::WorldFindTreasure);
        return true;
    case WorkflowMethod::WorldArrowAngle: {
        r.action(Op::WorldReadArrowBox);
        double best = 0.;
        double angle = 0.;
        for (int index = 0; index < 360; ++index) {
            r.action(Op::Checkpoint);
            r.action(Op::WorldFindRotatedArrow, {double(index)});
            if (r.flag(Op::WorldHasMatch)) {
                const double confidence = r.scalar(Op::WorldMatchConfidence);
                if (confidence > best) {
                    best = confidence;
                    angle = double(index);
                }
            }
        }
        out[0] = angle;
        return true;
    }
    case WorkflowMethod::WorldMiniMapTurn: {
        r.action(Op::WorldReadMinimapBox);
        r.action(Op::WorldFindMinimapTarget, {a[0]});
        if (!r.flag(Op::WorldHasMatch)) {
            return true;
        }
        const auto d = r.call(Op::WorldMinimapDelta, {a[1], a[2]});
        double angle = std::atan2(d[1], d[0]) * 180. / kPi;
        if (angle < 0.) {
            angle += 360.;
        }
        double turn = angle - r.scalar(Op::WorldReadArrowAngle);
        if (turn > 180.) {
            turn -= 360.;
        } else if (turn < -180.) {
            turn += 360.;
        }
        out = {turn, 1., 0.};
        return true;
    }
    case WorkflowMethod::WorldWalkUntil:
        out[0] = worldWalkUntil(r, a) ? 1. : 0.;
        return true;
    case WorkflowMethod::WorldWalkInteract:
        out[0] = worldWalkInteract(r, a) ? 1. : 0.;
        return true;
    case WorkflowMethod::WorldInteractCondition:
        out[0] = (r.flag(Op::WorldFindRequestedInteract) ||
                  (a[0] != 0. && r.flag(Op::WorldHasCombat) && r.flag(Op::WorldCombat)))
                     ? 1.
                     : 0.;
        return true;
    case WorkflowMethod::WorldWalkEcho:
        out[0] = worldWalkEcho(r, a[0], a[1]) ? 1. : 0.;
        return true;
    case WorkflowMethod::WorldFindEcho:
        out = worldFindEcho(r, a);
        return true;
    case WorkflowMethod::WorldWalkBox:
        out[0] = worldWalkBox(r, a) ? 1. : 0.;
        return true;
    case WorkflowMethod::WorldWalkTreasure:
        if (!r.flag(Op::WorldWalkClaimTreasure) && !r.flag(Op::WorldWalkAnyTreasure)) {
            r.action(Op::WorldMovementFailure, {1.});
        }
        if (a[0] != 0.) {
            r.action(Op::WorldRequireTreasureInteract);
        }
        r.action(Op::Sleep, {1.});
        return true;
    case WorkflowMethod::WorldFollowBoss:
        out[0] = worldFollowBoss(r, a[0], a[1]) ? 1. : 0.;
        return true;
    case WorkflowMethod::WorldEchoDirection: {
        if (r.scalar(Op::WorldEchoCount) == 0.) {
            return true;
        }
        const auto geom = r.call(Op::WorldFirstEchoGeometry);
        const double width = r.scalar(Op::WorldFrameWidth);
        const double dx = geom[0] - width * 0.5;
        if (std::abs(dx) < geom[2] * (a[0] != 0. ? 0.15 : 0.05)) {
            out[0] = geom[1] > geom[2] * 0.65 ? 2. : 0.;
        } else {
            out[0] = dx > 0. ? 3. : 1.;
        }
        return true;
    }
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
