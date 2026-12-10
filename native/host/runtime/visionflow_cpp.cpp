#include "vision_abi.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace okww::rust {
namespace {

constexpr int32_t kHostError = -1;
constexpr int32_t kInvalidAction = -3;

struct HostError {
    int32_t code = kHostError;
};

struct VisionRunner {
    const VisionHost &host;

    std::array<double, 3> call(VisionOp op, std::initializer_list<double> args = {}) const {
        std::array<double, 3> out{};
        if (host.invoke(host.context, int32_t(op), args.size() ? args.begin() : nullptr,
                        args.size(), out.data()) != 1) {
            throw HostError{kHostError};
        }
        return out;
    }

    double scalar(VisionOp op, std::initializer_list<double> args = {}) const {
        return call(op, args)[0];
    }

    bool flag(VisionOp op, std::initializer_list<double> args = {}) const {
        return scalar(op, args) != 0.;
    }

    void action(VisionOp op, std::initializer_list<double> args = {}) const {
        (void)call(op, args);
    }

    [[noreturn]] void fail(double reason) const {
        action(VisionOp::Throw, {reason});
        throw HostError{kHostError};
    }

    double round(double value) const {
        return scalar(VisionOp::PixelRound, {value});
    }

    void initialize() const {
        const size_t count = size_t(scalar(VisionOp::CharacterEntries));
        for (size_t index = 0; index < count; ++index) {
            action(VisionOp::SelectEntry, {double(index)});
            action(VisionOp::InitializeDefinition);
            const size_t templates = size_t(scalar(VisionOp::TemplateEntries));
            for (size_t t = 0; t < templates; ++t) {
                action(VisionOp::AppendTemplate, {double(t)});
            }
            if (flag(VisionOp::TemplatesEmpty) || flag(VisionOp::ClassNameEmpty)) {
                fail(0.);
            }
            action(VisionOp::AppendDefinition);
        }
    }

    std::array<double, 3> party() const {
        if (!flag(VisionOp::PartyVersionMatches)) {
            action(VisionOp::ReadParty);
            action(VisionOp::StorePartyVersion);
        }
        return call(VisionOp::PartyData);
    }

    void best(double threshold) const {
        const size_t count = size_t(scalar(VisionOp::MatchNamesCount));
        for (size_t index = 0; index < count; ++index) {
            if (flag(VisionOp::FindMatch, {double(index), threshold}) &&
                (!flag(VisionOp::ResultExists) ||
                 scalar(VisionOp::CandidateConfidence) > scalar(VisionOp::ResultConfidence))) {
                action(VisionOp::StoreMatch);
            }
        }
    }

    void character(double index) const {
        if (!(index >= 0. && index <= 2.)) {
            fail(1.);
        }
        action(VisionOp::CharacterArea, {index});
        if (flag(VisionOp::PreviousExists) && scalar(VisionOp::PreviousConfidence) > 0.92) {
            const size_t count = size_t(scalar(VisionOp::DefinitionsCount));
            for (size_t def = 0; def < count; ++def) {
                action(VisionOp::SelectDefinition, {double(def)});
                if (flag(VisionOp::DefinitionHasPrevious) &&
                    flag(VisionOp::FindDefinitionBest, {0.6})) {
                    action(VisionOp::BuildResultIdentity);
                    return;
                }
            }
        }
        const size_t count = size_t(scalar(VisionOp::DefinitionsCount));
        for (size_t def = 0; def < count; ++def) {
            action(VisionOp::SelectDefinition, {double(def)});
            if (flag(VisionOp::FindDefinitionBest, {0.6}) &&
                (!flag(VisionOp::ResultIdentityExists) ||
                 scalar(VisionOp::CandidateConfidence) > scalar(VisionOp::IdentityConfidence))) {
                action(VisionOp::BuildResultIdentity);
            }
        }
        if (!flag(VisionOp::ResultIdentityExists) || scalar(VisionOp::IdentityConfidence) < 0.75) {
            double second = 0.;
            const size_t defs = size_t(scalar(VisionOp::DefinitionsCount));
            for (size_t def = 0; def < defs; ++def) {
                action(VisionOp::SelectDefinition, {double(def)});
                double score = 0.;
                const size_t templates = size_t(scalar(VisionOp::TemplateCount));
                for (size_t t = 0; t < templates; ++t) {
                    if (flag(VisionOp::FindSoftTemplate, {double(t), 0.75, 0.9})) {
                        score = std::max(score, scalar(VisionOp::SoftConfidence));
                    }
                }
                if (flag(VisionOp::SoftResultExists) &&
                    score <= scalar(VisionOp::SoftResultConfidence)) {
                    second = std::max(second, score);
                } else if (score > 0.) {
                    if (flag(VisionOp::SoftResultExists)) {
                        second = std::max(second, scalar(VisionOp::SoftResultConfidence));
                    }
                    action(VisionOp::StoreSoftIdentity, {score});
                }
            }
            if (flag(VisionOp::SoftResultExists) &&
                scalar(VisionOp::SoftResultConfidence) >= 0.82 &&
                scalar(VisionOp::SoftResultConfidence) - second >= 0.04 &&
                (!flag(VisionOp::ResultIdentityExists) ||
                 scalar(VisionOp::SoftResultConfidence) > scalar(VisionOp::IdentityConfidence))) {
                action(VisionOp::AdoptSoftIdentity);
            }
        }
    }

    bool runDialog() const {
        return flag(VisionOp::RunAnchor, {0.}) && flag(VisionOp::RunAnchor, {1.}) &&
               flag(VisionOp::RunAnchor, {2.});
    }

    bool levelConfirmed() const {
        if (flag(VisionOp::FullLevel)) return true;
        const size_t count = size_t(scalar(VisionOp::TextCount));
        for (size_t prefix = 0; prefix < count; ++prefix) {
            if (!flag(VisionOp::LevelPrefix, {double(prefix)})) continue;
            for (size_t number = 0; number < count; ++number) {
                if (!flag(VisionOp::LevelNumber, {double(number)})) continue;
                const auto g = call(VisionOp::LevelGeometry, {double(prefix), double(number)});
                const double height = g[0], gap = g[1], difference = g[2];
                if (std::abs(difference) <= height * 0.6 && gap >= -height * 0.5 &&
                    gap <= height * 2.) {
                    return true;
                }
            }
        }
        return false;
    }

    void collectCooldowns(bool enlarged, double w, double h, int32_t &recognized,
                          uint32_t &seen) const {
        const size_t count = size_t(scalar(
            VisionOp::ReadCooldownText, {double(enlarged ? 1 : 0), enlarged ? 0.65 : 0.7, 2.}));
        for (size_t line = 0; line < count; ++line) {
            const auto pt = call(VisionOp::CooldownTextCenter, {double(line)});
            const double x = pt[0], y = pt[1];
            if (y < h * 0.885) continue;
            if (!flag(VisionOp::ParseCooldown, {double(line)})) continue;
            const double seconds = scalar(VisionOp::ParsedCooldown);
            if (!(seconds >= 0. && seconds <= 60.)) continue;
            const double minDim = std::min(w, h * 16. / 9.);
            int skill = 1;
            if (x < w * (1. - (1. - 0.86) * minDim / w)) {
                skill = 0;
            } else if (x > w * (1. - (1. - 0.91) * minDim / w)) {
                skill = 2;
            }
            const double chosen = (seen & (1u << skill)) != 0
                                      ? std::max(scalar(VisionOp::WorkingCooldown, {double(skill)}),
                                                 seconds)
                                      : seconds;
            action(VisionOp::SetWorkingCooldown, {double(skill), chosen});
            seen |= (1u << skill);
            recognized += 1;
        }
    }

    void refreshCooldowns(double index) const {
        if (flag(VisionOp::CooldownVersionMatches) || index < 0.) return;
        const auto hud = call(VisionOp::ReadHud);
        if (hud[0] == 0. || hud[1] != index) return;
        const double now = scalar(VisionOp::Now);
        if (flag(VisionOp::CooldownExists, {index}) &&
            now - scalar(VisionOp::CooldownTimestamp, {index}) < 0.1) {
            return;
        }
        action(VisionOp::CopyCooldowns, {index});
        action(VisionOp::SetCooldownTimestamp, {scalar(VisionOp::Now)});
        const auto sz = call(VisionOp::ImageSize);
        const double w = sz[0], h = sz[1];
        action(VisionOp::CooldownArea);
        int32_t recognized = 0;
        uint32_t seen = 0;
        collectCooldowns(false, w, h, recognized, seen);
        const double fallback = scalar(VisionOp::FallbackAt);
        if (recognized < 3 && (fallback < 0. || now - fallback >= 0.3)) {
            action(VisionOp::SetFallbackAt, {now});
            collectCooldowns(true, w, h, recognized, seen);
        }
        action(VisionOp::CommitCooldowns, {index});
        action(VisionOp::StoreCooldownVersion);
    }

    void scaled(const double *a) const {
        const double w = scalar(VisionOp::PixelRound, {a[2] * a[4]});
        const double h = scalar(VisionOp::PixelRound, {a[3] * a[5]});
        const double x = std::max(0., scalar(VisionOp::PixelRound, {a[0] + a[2] / 2. - w / 2.}));
        const double y = std::max(0., scalar(VisionOp::PixelRound, {a[1] + a[3] / 2. - h / 2.}));
        action(VisionOp::StoreScaled, {x, y, w, h});
    }

    bool observeTarget(double area) const {
        action(VisionOp::TargetArea, {area});
        action(VisionOp::FindTargetRaw, {0.6});
        const bool hadRaw = flag(VisionOp::RawExists);
        const bool rawLocked = hadRaw && flag(VisionOp::RawHasTarget);
        if (!hadRaw || scalar(VisionOp::RawConfidence) < 0.82) {
            action(VisionOp::FindTargetYes, {0.8, 0.9});
            action(VisionOp::FindTargetNo, {0.8, 0.9});
            const double minMargin = (hadRaw && !rawLocked) ? 0.02 : 0.;
            if (flag(VisionOp::YesExists) &&
                (!flag(VisionOp::NoExists) ||
                 scalar(VisionOp::YesConfidence) > scalar(VisionOp::NoConfidence) + minMargin)) {
                action(VisionOp::AdoptYes);
            } else if (flag(VisionOp::NoExists)) {
                action(VisionOp::AdoptNo);
            }
        }
        if ((flag(VisionOp::StreamedMode) || flag(VisionOp::CloudMode)) &&
            flag(VisionOp::RawExists) && scalar(VisionOp::RawConfidence) >= 0.75 &&
            scalar(VisionOp::RingCount) > 0. && flag(VisionOp::RawSizeMatches)) {
            const double ratio = scalar(VisionOp::GoldRatio);
            if (ratio >= 0.35) {
                action(VisionOp::NameRaw, {1.});
            } else if (ratio <= 0.1) {
                action(VisionOp::NameRaw, {0.});
            }
        }
        return flag(VisionOp::RawExists);
    }

    std::array<double, 3> target(bool isShort, bool extended) const {
        if (flag(VisionOp::CloudMode)) {
            action(VisionOp::CloudTargetPrepare);
            const bool matched = flag(VisionOp::RawExists);
            const bool locked = matched && scalar(VisionOp::CloudTargetGold) >= 0.02;
            return {double(matched ? 1 : 0), double(locked ? 1 : 0), 0.};
        }
        const double w = scalar(VisionOp::ImageSize);
        action(VisionOp::TargetNames, {double(w == 1600. ? 1 : 0)});
        action(VisionOp::LoadTargetRing);
        bool matched = observeTarget(0.);
        if (!matched) matched = observeTarget(1.);
        if (!matched) matched = observeTarget(2.);
        if (!matched && isShort) matched = observeTarget(3.);
        bool expanded = false;
        if (!matched && extended) {
            matched = observeTarget(4.);
            expanded = matched;
        }
        return {double(matched ? 1 : 0),
                double(matched && flag(VisionOp::RawHasTarget) ? 1 : 0),
                double(expanded ? 1 : 0)};
    }

    bool health(bool inCombat) const {
        const auto sz = call(VisionOp::ImageSize);
        const double w = sz[0], h = sz[1];
        const int32_t minHeight = int32_t(h * 9. / 2160.);
        const int32_t minWidth = int32_t(w * (inCombat ? 12. : 100.) / 3840.);
        if (flag(VisionOp::NormalHealth,
                 {double(minWidth), double(minHeight), double(minHeight * 3)})) {
            return true;
        }
        if (scalar(VisionOp::BossHealth, {double(minWidth), double(minHeight) * 1.3}) == 1.) {
            return true;
        }
        return flag(VisionOp::StreamedMode) &&
               flag(VisionOp::StreamedHealth,
                    {double(minWidth), double(minHeight), double(minHeight * 3), 0.6});
    }

    bool death() const {
        return flag(VisionOp::DeathAnchor, {0.}) && flag(VisionOp::DeathAnchor, {1.});
    }

    std::array<double, 3> challenge() const {
        action(VisionOp::ReadChallengeTitles);
        const bool success = flag(VisionOp::ChallengeTitle, {1.});
        const bool failure = flag(VisionOp::ChallengeTitle, {0.});
        if ((!success && !failure) || !flag(VisionOp::ChallengeButton)) {
            return {0., 0., 0.};
        }
        return {1., double(success ? 1 : 0), 0.};
    }

    bool forte(double kind) const {
        if (kind == 0.) return flag(VisionOp::MouseForte, {0.6, 0.025, 0.015});
        if (kind == 1.) return flag(VisionOp::ResonanceForte, {0.6, 0.025});
        return scalar(VisionOp::BarForte) > 0.08;
    }

    double white() const {
        action(VisionOp::WhiteArea);
        const double strictVal = scalar(VisionOp::WhiteRatio, {244.});
        if (strictVal > 0.) return strictVal;
        const double tolerant = scalar(VisionOp::WhiteRatio, {222.});
        const auto sz = call(VisionOp::WhiteSize);
        return (tolerant * sz[0] * sz[1] >= 3.) ? tolerant : 0.;
    }

    void rectangles(const double *a) const {
        action(VisionOp::IntersectColorArea);
        if (flag(VisionOp::ColorAreaEmpty)) return;
        action(VisionOp::MakeColorContours);
        const size_t count = size_t(scalar(VisionOp::ContourCount));
        for (size_t index = 0; index < count; ++index) {
            action(VisionOp::SelectContour, {double(index)});
            const auto bounds = call(VisionOp::ContourBounds);
            if (bounds[0] < a[0] || bounds[1] < a[1] || (a[2] >= 0. && bounds[1] > a[2])) {
                continue;
            }
            const double fraction = scalar(VisionOp::ContourFill);
            if (fraction >= a[3]) {
                action(VisionOp::AppendColorRect, {fraction});
            }
        }
    }

    void shiftedCandidates() const {
        const auto sz = call(VisionOp::ImageSize);
        const double w = sz[0], h = sz[1];
        const double scale = h / 1080.;
        action(VisionOp::PrepareShifted, {std::max(3., round(3. * w / 1920.))});
        for (const double value : {75., 110., 150., 190., 230.}) {
            action(VisionOp::ShiftedContours, {value, std::max(3., round(48. * w / 1920.))});
            const size_t count = size_t(scalar(VisionOp::ContourCount));
            for (size_t index = 0; index < count; ++index) {
                action(VisionOp::SelectContour, {double(index)});
                const auto b = call(VisionOp::ContourBounds);
                const double bw = b[0], bh = b[1], y = b[2];
                if (bw < round(50. * w / 1920.) || bw > round(345. * w / 1920.) ||
                    bh < std::max(2., round(4. * scale)) || bh > std::max(3., round(22. * scale)) ||
                    bw < bh * 6. || y <= h * 0.08 || y >= h * 0.85) {
                    continue;
                }
                const double filled = scalar(VisionOp::ContourFill);
                action(VisionOp::SelectContourCore, {double(bh > 2. ? 1 : 0)});
                if (filled >= 0.75 && scalar(VisionOp::CoreFill) >= 0.8) {
                    action(VisionOp::AppendShiftedRect, {filled});
                }
            }
        }
        const size_t count = size_t(scalar(VisionOp::CandidateCount));
        std::vector<std::pair<size_t, double>> ordered;
        try {
            ordered.reserve(count);
        } catch (const std::bad_alloc &) {
            action(VisionOp::AllocationFailure);
            throw HostError{kHostError};
        }
        for (size_t index = 0; index < count; ++index) {
            const double confidence = scalar(VisionOp::BarConfidence, {double(index)});
            auto it = std::find_if(ordered.begin(), ordered.end(),
                                   [&](const auto &other) { return confidence > other.second; });
            ordered.insert(it, {index, confidence});
        }
        std::array<size_t, 6> selected{};
        size_t used = 0;
        for (const auto &[index, _] : ordered) {
            bool overlap = false;
            for (size_t i = 0; i < used; ++i) {
                if (scalar(VisionOp::CandidateOverlap, {double(index), double(selected[i])}) >
                    0.8) {
                    overlap = true;
                    break;
                }
            }
            if (!overlap) {
                selected[used++] = index;
                action(VisionOp::AppendUnique, {double(index)});
            }
            if (used == 6) break;
        }
    }

    bool levelAt() const {
        return flag(VisionOp::ReadLevel, {0., 0.65, 2.}) ||
               flag(VisionOp::ReadLevel, {1., 0.6, 2.});
    }

    bool shiftedHealth() const {
        const auto sz = call(VisionOp::ImageSize);
        const double w = sz[0], h = sz[1];
        const double scale = h / 1080.;
        action(VisionOp::PrepareTopHealth);
        const size_t contours = size_t(scalar(VisionOp::ContourCount));
        for (size_t index = 0; index < contours; ++index) {
            action(VisionOp::SelectContour, {double(index)});
            const auto b = call(VisionOp::ContourBounds);
            const double bw = b[0], bh = b[1];
            if (bw >= w * 0.15 && bh >= std::max(2., 4. * scale) && bh <= 16. * scale &&
                bw / bh >= 20. && scalar(VisionOp::ContourAreaRatio) >= 0.7) {
                action(VisionOp::TopLevelArea);
                if (levelAt()) return true;
            }
        }
        const size_t bars = size_t(scalar(VisionOp::ReadShiftedBars));
        for (size_t index = 0; index < bars; ++index) {
            const auto pos = call(VisionOp::ShiftedBarPosition, {double(index)});
            const auto bsz = call(VisionOp::ShiftedBarSize, {double(index)});
            const double left = std::max(0., pos[0] - round(12. * scale));
            const double top = std::max(0., pos[1] - round(48. * scale));
            const double right = std::min(w, pos[0] + bsz[0] + round(55. * scale));
            const double bottom = std::max(top + 1., pos[1] - round(3. * scale));
            action(VisionOp::SetLevelArea, {left, top, right - left, bottom - top});
            if (levelAt()) return true;
        }
        return false;
    }

    std::array<double, 3> run(int32_t method, const double *args, size_t count) const {
        size_t expectedCount = std::numeric_limits<size_t>::max();
        switch (VisionMethod(method)) {
#define OKWW_VISION_OP(name, id)
#define OKWW_VISION_METHOD(name, id, cnt)                                                          \
    case VisionMethod::name:                                                                       \
        expectedCount = cnt;                                                                       \
        break;
#include "visionflow.def"
#undef OKWW_VISION_METHOD
#undef OKWW_VISION_OP
        default:
            throw HostError{kInvalidAction};
        }
        if (count != expectedCount) throw HostError{kInvalidAction};

        switch (VisionMethod(method)) {
        case VisionMethod::SegmentedGauge: {
            if (flag(VisionOp::ImageEmpty) || args[0] < 1.) return {0., 0., 0.};
            action(VisionOp::MakeGaugeMask);
            std::array<double, 3> out{};
            if (host.invoke(host.context, int32_t(VisionOp::AnalyzeGauge), args, count,
                            out.data()) != 1) {
                throw HostError{kHostError};
            }
            return out;
        }
        case VisionMethod::Initialize:
            initialize();
            return {0., 0., 0.};
        case VisionMethod::Party:
            return party();
        case VisionMethod::Best:
            best(args[0]);
            return {0., 0., 0.};
        case VisionMethod::Character:
            character(args[0]);
            return {0., 0., 0.};
        case VisionMethod::CdX:
            return {1. - (1. - args[2]) * std::min(args[0], args[1] * 16. / 9.) / args[0], 0.,
                    0.};
        case VisionMethod::Cooldown:
            if (args[0] == 3. || !flag(VisionOp::CooldownExists, {args[1]})) return {0., 0., 0.};
            return {scalar(VisionOp::CooldownSeconds, {args[0], args[1]}) -
                        scalar(VisionOp::ObservedElapsed, {args[0], args[1]}),
                    0., 0.};
        case VisionMethod::RunDialog:
            return {double(runDialog() ? 1 : 0), 0., 0.};
        case VisionMethod::LevelConfirmed:
            return {double(levelConfirmed() ? 1 : 0), 0., 0.};
        case VisionMethod::RefreshCooldowns:
            refreshCooldowns(args[0]);
            return {0., 0., 0.};
        case VisionMethod::Scaled:
            scaled(args);
            return {0., 0., 0.};
        case VisionMethod::Target:
            return target(args[0] != 0., args[1] != 0.);
        case VisionMethod::Health:
            return {double(health(args[0] != 0.) ? 1 : 0), 0., 0.};
        case VisionMethod::Death:
            return {double(death() ? 1 : 0), 0., 0.};
        case VisionMethod::Challenge:
            return challenge();
        case VisionMethod::Forte:
            return {double(forte(args[0]) ? 1 : 0), 0., 0.};
        case VisionMethod::White:
            return {white(), 0., 0.};
        case VisionMethod::Rectangles:
            rectangles(args);
            return {0., 0., 0.};
        case VisionMethod::ShiftedCandidates:
            shiftedCandidates();
            return {0., 0., 0.};
        case VisionMethod::ShiftedHealth:
            return {double(shiftedHealth() ? 1 : 0), 0., 0.};
        case VisionMethod::Reset:
            action(VisionOp::ClearCooldowns);
            action(VisionOp::ResetPartyVersion);
            action(VisionOp::ResetCooldownVersion);
            return {0., 0., 0.};
        }
        throw HostError{kInvalidAction};
    }
};

} // namespace

extern "C" int32_t okww_rs_vision_run(const VisionHost *host, int32_t method, const double *args,
                                      size_t count, double *out) {
    if (!host || !out || (count > 0 && !args)) return kHostError;
    try {
        const auto value = VisionRunner{*host}.run(method, args, count);
        out[0] = value[0];
        out[1] = value[1];
        out[2] = value[2];
        return 1;
    } catch (const HostError &e) {
        return e.code;
    }
}

} // namespace okww::rust
