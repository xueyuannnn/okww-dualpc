#include "session_abi.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace okww::rust {
namespace {

constexpr int32_t kHostError = -1;
constexpr int32_t kInvalidAction = -3;

constexpr uint32_t kObserveTarget = 1;
constexpr uint32_t kObserveHealth = 2;
constexpr uint32_t kObserveHealthIfUnlocked = 4;
constexpr uint32_t kObserveSkills = 8;

enum class Bool : int32_t {
#define OKWW_SESSION_BOOL(name, id, field) name = id,
#define OKWW_SESSION_TIME(name, id, field)
#define OKWW_SESSION_COUNT(name, id, field)
#include "session_state.def"
#undef OKWW_SESSION_COUNT
#undef OKWW_SESSION_TIME
#undef OKWW_SESSION_BOOL
};

enum class Time : int32_t {
#define OKWW_SESSION_BOOL(name, id, field)
#define OKWW_SESSION_TIME(name, id, field) name = id,
#define OKWW_SESSION_COUNT(name, id, field)
#include "session_state.def"
#undef OKWW_SESSION_COUNT
#undef OKWW_SESSION_TIME
#undef OKWW_SESSION_BOOL
};

enum class Count : int32_t {
#define OKWW_SESSION_BOOL(name, id, field)
#define OKWW_SESSION_TIME(name, id, field)
#define OKWW_SESSION_COUNT(name, id, field) name = id,
#include "session_state.def"
#undef OKWW_SESSION_COUNT
#undef OKWW_SESSION_TIME
#undef OKWW_SESSION_BOOL
};

struct HostError {
    int32_t code = kHostError;
};

struct CombatEvidence {
    bool positive = false;
    uint64_t sequence = 0;
    bool valid = false;
    uint64_t sessionId = 0;
    bool outConfirmed = false;
};

uint8_t switchEvidence(uint64_t sent, uint64_t first, uint64_t latest) {
    if (latest == 0 || latest <= sent) return 0;
    if (first > sent && latest > first) return 2;
    return 1;
}

struct SessionRunner {
    const SessionHost &host;

    std::array<double, 3> values(SessionOp op, std::initializer_list<double> args = {}) const {
        std::array<double, 3> out{};
        if (host.invoke(host.context, int32_t(op), args.size() ? args.begin() : nullptr,
                        args.size(), out.data()) != 1) {
            throw HostError{kHostError};
        }
        return out;
    }

    double call(SessionOp op, std::initializer_list<double> args = {}) const {
        return values(op, args)[0];
    }

    void action(SessionOp op, std::initializer_list<double> args = {}) const {
        (void)call(op, args);
    }

    bool flag(SessionOp op, std::initializer_list<double> args = {}) const {
        return call(op, args) != 0.;
    }

    bool getBool(Bool field) const { return flag(SessionOp::GetBool, {double(int32_t(field))}); }
    void setBool(Bool field, bool value) const {
        action(SessionOp::SetBool, {double(int32_t(field)), double(value ? 1 : 0)});
    }
    double getTime(Time field) const { return call(SessionOp::GetTime, {double(int32_t(field))}); }
    void setTime(Time field, double value) const {
        action(SessionOp::SetTime, {double(int32_t(field)), value});
    }
    void setCount(Count field, double value) const {
        action(SessionOp::SetCount, {double(int32_t(field)), value});
    }
    double now() const { return call(SessionOp::Now); }

    [[noreturn]] void fail(double reason) const {
        action(SessionOp::Throw, {reason});
        throw HostError{kHostError};
    }

    template <class Body> auto guarded(Bool field, bool value, Body &&body) const {
        const bool previous = getBool(field);
        struct ScopeRestore {
            const SessionRunner &runner;
            Bool field;
            bool previous;
            ~ScopeRestore() {
                try {
                    runner.setBool(field, previous);
                } catch (...) {
                }
            }
        } restore{*this, field, previous};
        setBool(field, value);
        return body();
    }

    std::optional<BattleObservation> observeFrame(uint32_t request) const {
        if (!host.observe) return std::nullopt;
        BattleObservation obs{};
        if (host.observe(host.context, request, &obs) != 1) throw HostError{kHostError};
        return obs;
    }

    bool observedHud() const {
        if (const auto frame = observeFrame(0)) {
            return frame->hud == BattleSignal::Present;
        }
        return flag(SessionOp::InTeam);
    }

    BattleObservation observedParty() const {
        if (const auto frame = observeFrame(0)) return *frame;
        const auto hud = values(SessionOp::ReadHud);
        BattleObservation obs{};
        obs.current = int32_t(hud[2]);
        obs.partySize = uint8_t(hud[1]);
        obs.hud = hud[0] != 0. ? BattleSignal::Present : BattleSignal::Absent;
        return obs;
    }

    template <class Observe>
    bool resolveTargetWith(bool locked, bool extended, Observe &&obs) const {
        if (!locked || !extended ||
            call(SessionOp::GetCount, {double(int32_t(Count::TargetEscCount))}) != 0.) {
            return locked;
        }
        if (flag(SessionOp::DesktopCapture) || flag(SessionOp::StreamedImage)) {
            return true;
        }
        return guarded(Bool::Checking, true, [&] {
            action(SessionOp::Sleep, {1.});
            const auto [nextLocked, nextExtended] = obs();
            if (!nextLocked || !nextExtended) return nextLocked;
            action(SessionOp::TapEscape, {2.});
            action(SessionOp::TapEscape, {1.5});
            setCount(Count::TargetEscCount, 1.);
            return false;
        });
    }

    bool resolveTarget(bool locked, bool extended) const {
        return resolveTargetWith(locked, extended, [&]() -> std::pair<bool, bool> {
            const auto frame = observeFrame(kObserveTarget);
            if (!frame) return {false, false};
            return {frame->target == BattleSignal::Present, frame->targetExtended != 0};
        });
    }

    bool targetLocked() const {
        if (const auto frame = observeFrame(kObserveTarget)) {
            return resolveTarget(frame->target == BattleSignal::Present,
                                 frame->targetExtended != 0);
        }
        const bool current = flag(SessionOp::CurrentExists);
        const bool python = flag(SessionOp::PythonMacro);
        const bool isShort = current && (python ? flag(SessionOp::PythonShortTarget)
                                                : flag(SessionOp::BuiltinShortTarget));
        auto obs = [&]() -> std::pair<bool, bool> {
            const auto t = values(SessionOp::ObserveTarget, {double(isShort ? 1 : 0)});
            return {t[0] != 0., t[1] != 0.};
        };
        const auto [locked, extended] = obs();
        return resolveTargetWith(locked, extended, obs);
    }

    struct BattleEvidenceResult {
        bool locked = false;
        bool health = false;
        CombatEvidence evidence{};
    };

    BattleEvidenceResult battleEvidence(bool readHealth) const {
        const uint32_t request =
            kObserveTarget | (readHealth ? kObserveHealthIfUnlocked : 0u);
        const auto frame = observeFrame(request);
        CombatEvidence evidence{};
        if (!frame) {
            evidence.valid = true;
            const bool locked = flag(SessionOp::TargetLocked);
            if (locked || !readHealth) {
                evidence.positive = locked;
                return {locked, false, evidence};
            }
            const bool health = flag(SessionOp::SessionHealthBar);
            evidence.positive = health;
            return {false, health, evidence};
        }
        evidence.sequence = frame->sequence;
        evidence.valid = frame->valid != 0;
        evidence.sessionId = frame->captureSessionId;
        evidence.outConfirmed = frame->combatOutConfirmed != 0;
        const bool locked =
            resolveTarget(frame->target == BattleSignal::Present, frame->targetExtended != 0);
        if (locked || !readHealth) {
            evidence.positive = locked;
            return {locked, false, evidence};
        }
        bool health = false;
        if (frame->health != BattleSignal::Unknown) {
            health = frame->health == BattleSignal::Present;
        } else if (frame->sequence != 0) {
            if (const auto next = observeFrame(kObserveHealth)) {
                evidence.sequence = next->sequence;
                evidence.valid = next->valid != 0;
                health = next->health == BattleSignal::Present;
            }
        }
        evidence.positive = health;
        return {false, health, evidence};
    }

    bool combatObserve(const CombatEvidence &evidence) const {
        const double session = double(evidence.sessionId);
        if (session != getTime(Time::LastCaptureSession)) {
            setTime(Time::LastCaptureSession, session);
            setTime(Time::LastEvidenceSeq, -1.);
        }
        if (evidence.outConfirmed) {
            if (call(SessionOp::GetCount, {double(int32_t(Count::CombatState))}) != 0.) {
                setCount(Count::CombatState, 0.);
            }
            if (getTime(Time::UncertainSince) != 0.) {
                setTime(Time::UncertainSince, 0.);
            }
            return false;
        }
        if (!evidence.valid && !evidence.positive) {
            return call(SessionOp::GetCount, {double(int32_t(Count::CombatState))}) != 0.;
        }
        if (evidence.positive) {
            const double sequence = double(evidence.sequence);
            if (sequence != 0.) {
                if (sequence != getTime(Time::LastEvidenceSeq)) {
                    setTime(Time::LastEvidenceSeq, sequence);
                    setTime(Time::LastEvidenceAt, now());
                }
            } else {
                setTime(Time::LastEvidenceAt, now());
            }
            if (getTime(Time::UncertainSince) != 0.) setTime(Time::UncertainSince, 0.);
            if (call(SessionOp::GetCount, {double(int32_t(Count::CombatState))}) != 2.) {
                setCount(Count::CombatState, 2.);
            }
            return true;
        }
        if (call(SessionOp::GetCount, {double(int32_t(Count::CombatState))}) == 0.) {
            return false;
        }
        const double last = getTime(Time::LastEvidenceAt);
        const double limit = std::clamp(call(SessionOp::CombatMaxUncertain), 0., 15.);
        if (now() - last <= limit) {
            if (getTime(Time::UncertainSince) == 0.) setTime(Time::UncertainSince, now());
            setCount(Count::CombatState, 1.);
            return true;
        }
        setCount(Count::CombatState, 0.);
        if (getTime(Time::UncertainSince) != 0.) setTime(Time::UncertainSince, 0.);
        return false;
    }

    void initialize() const {
        if (flag(SessionOp::CalibrationExists)) {
            action(SessionOp::ReadCalibration);
            for (int i = 0; i < 6; ++i) action(SessionOp::CalibrationValue, {double(i)});
        }
        action(SessionOp::CreateConcerto);
        action(SessionOp::InitialRevision);
    }

    void pollControls() const {
        if (flag(SessionOp::AutoTask) && !flag(SessionOp::AutoEnabled)) fail(0.);
        if (flag(SessionOp::RevisionChanged)) {
            action(SessionOp::StoreRevision);
            if (flag(SessionOp::AutoTask)) {
                setTime(Time::MacroRearmAt, now());
                setBool(Bool::PendingMacroReset, true);
            }
        }
        if (getBool(Bool::PendingMacroReset)) {
            if (getBool(Bool::MacroBusy)) fail(1.);
            setBool(Bool::PendingMacroReset, false);
            if (flag(SessionOp::MacroExists)) action(SessionOp::MacroReset);
        }
        const bool down = flag(SessionOp::PhysicalFExists) && flag(SessionOp::PhysicalFRead);
        if (down && !getBool(Bool::PhysicalFWasDown) && !getBool(Bool::MacroBusy)) {
            setTime(Time::MacroRearmAt, now());
        }
        setBool(Bool::PhysicalFWasDown, down);
    }

    double current() const {
        const size_t count = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < count; ++i) {
            if (flag(SessionOp::MemberCurrent, {double(i)})) return double(i);
        }
        return -1.;
    }

    bool interval(double seconds) const {
        if (seconds <= 0.) return true;
        if (now() - getTime(Time::LastInterval) < seconds) {
            action(SessionOp::Wait, {0.001});
            action(SessionOp::Refresh);
            return false;
        }
        setTime(Time::LastInterval, now());
        return true;
    }

    void tap(const double *args) const {
        if (!flag(SessionOp::Interval, {args[1]})) return;
        action(SessionOp::InputKey, {args[2]});
        action(SessionOp::Refresh);
        if (args[0] > 0.) action(SessionOp::Sleep, {args[0]});
    }

    void click(double between) const {
        if (!flag(SessionOp::Interval, {between})) return;
        action(SessionOp::InputClick, {0.01});
        action(SessionOp::Refresh);
    }

    void watchdogBody() const {
        if (flag(SessionOp::ReadRunDialog)) {
            action(SessionOp::ReleaseInput);
            action(SessionOp::Log, {0.});
            for (int i = 0; i < 3; ++i) {
                action(SessionOp::InputEscape, {0.05});
                action(SessionOp::Wait, {0.4});
                action(SessionOp::Refresh);
                if (!flag(SessionOp::ReadRunDialog)) {
                    action(SessionOp::Log, {1.});
                    return;
                }
            }
            fail(4.);
        }
        if (flag(SessionOp::DeathDialog)) {
            action(SessionOp::ReleaseInput);
            fail(5.);
        }
        if (getBool(Bool::MacroBusy) && !flag(SessionOp::HudVisible)) {
            const double result = call(SessionOp::ChallengeResult);
            if (result != 0.) {
                action(SessionOp::ReleaseInput);
                fail(result == 2. ? 6. : 7.);
            }
        }
    }

    void watchdog() const {
        action(SessionOp::Checkpoint);
        const double deadline = getTime(Time::Deadline);
        if (deadline > 0. && now() > deadline) fail(3.);
        if ((!getBool(Bool::Engaged) && !getBool(Bool::CombatScope) &&
             !getBool(Bool::MacroBusy)) ||
            getBool(Bool::CheckingDialog) || now() - getTime(Time::LastDeathCheck) < 1.) {
            return;
        }
        setTime(Time::LastDeathCheck, now());
        guarded(Bool::CheckingDialog, true, [&] { watchdogBody(); });
    }

    void nextFrame() const {
        action(SessionOp::Wait, {0.001});
        action(SessionOp::Refresh);
        action(SessionOp::Watchdog);
    }

    void sleep(double seconds) const {
        if (!std::isfinite(seconds) || !(seconds >= 0. && seconds <= 86400.)) fail(2.);
        const double end = now() + seconds;
        for (;;) {
            const double remaining = std::min(0.4, std::max(0., end - now()));
            action(SessionOp::Wait, {remaining});
            action(SessionOp::Refresh);
            action(SessionOp::Watchdog);
            if (!getBool(Bool::SkipCombatCheck) && !getBool(Bool::Checking)) {
                action(SessionOp::CheckCombat);
            }
            if (now() < end) continue;
            break;
        }
    }

    double cooldown(double skill, double index) const {
        if (!flag(SessionOp::CurrentExists)) return 0.;
        const double cur = call(SessionOp::CurrentIndex);
        action(SessionOp::RefreshCooldowns, {cur});
        return call(SessionOp::Cooldown, {skill, index < 0. ? cur : index});
    }

    bool available(const double *args) const {
        if (args[2] != 0.) {
            if (const auto frame = observeFrame(kObserveSkills)) {
                const size_t skill = size_t(args[0]);
                if (skill >= 4 || frame->hud != BattleSignal::Present || frame->current < 0 ||
                    (args[1] >= 0. && double(frame->current) != args[1])) {
                    return false;
                }
                return args[3] != 0. ? frame->skillStates[skill] == BattleSignal::Present
                                     : (frame->skillHighlighted & (1u << skill)) != 0;
            }
        }
        return (args[2] == 0. || call(SessionOp::Highlighted, {args[0]}) > 0.) &&
               (args[3] == 0. || !flag(SessionOp::HasCd, {args[0], args[1]}));
    }

    bool healthBar() const {
        const bool engaged = getBool(Bool::Engaged);
        if (flag(SessionOp::HealthBarNative, {double(engaged ? 1 : 0)})) return true;
        if (!flag(SessionOp::InTeam)) return false;
        if (now() - getTime(Time::LastHealthCheck) >= 0.2) {
            const bool found =
                flag(SessionOp::ShiftedHealthBar) || flag(SessionOp::BossFeatures);
            setBool(Bool::HealthCache, found);
            setTime(Time::LastHealthCheck, now());
        }
        return getBool(Bool::HealthCache);
    }

    void tryMiddleClick(double iv) const {
        const double t = now();
        const double last = getTime(Time::LastLockAttemptAt);
        if (last >= 0. && t - last < iv) return;
        action(SessionOp::ClickMiddle, {0.01});
        setTime(Time::LastLockAttemptAt, t);
    }

    bool targetEnemy() const {
        const bool engaged = getBool(Bool::Engaged);
        if (engaged && flag(SessionOp::InTeam) && flag(SessionOp::SessionHealthBar)) return true;
        if (flag(SessionOp::TargetLocked)) return true;
        const double start = now();
        const double iv =
            flag(SessionOp::CloudMode)
                ? std::clamp(call(SessionOp::CloudRetargetInterval), 0.35, 2.)
                : 0.35;
        const double timeout = getTime(Time::TargetEnemyTimeout);
        double healthLostSince = -1.;
        while (now() - start < timeout) {
            tryMiddleClick(iv);
            if (flag(SessionOp::TargetLocked)) return true;
            if (engaged && flag(SessionOp::InTeam)) {
                if (flag(SessionOp::SessionHealthBar)) return true;
                const double t = now();
                if (healthLostSince < 0.)
                    healthLostSince = t;
                else if (t - healthLostSince > 1.2)
                    return false;
            }
            action(SessionOp::NextFrame);
        }
        if (engaged && healthLostSince >= 0. && now() - healthLostSince > 1.2) return false;
        return flag(SessionOp::InTeam) && flag(SessionOp::SessionHealthBar);
    }

    void refreshObservation() const {
        action(SessionOp::Refresh);
        action(SessionOp::Watchdog);
    }

    void workshopCheckpoint() const {
        action(SessionOp::Checkpoint);
        const double last = getTime(Time::LastWorkshopObservation);
        if (last < 0. || now() - last >= 0.1) {
            setTime(Time::LastWorkshopObservation, now());
            action(SessionOp::RefreshObservation);
        }
    }

    bool checkBreak() const {
        if (getBool(Bool::CanBreak)) return true;
        if (flag(SessionOp::FullBreakFeature)) {
            setBool(Bool::CanBreak, true);
            return true;
        }
        if (!getBool(Bool::InLiberation) && now() - getTime(Time::LastBreakCheck) > 1.) {
            setTime(Time::LastBreakCheck, now());
            if (flag(SessionOp::BreakFeature) && !flag(SessionOp::DialogInteract)) {
                setBool(Bool::CanBreak, true);
                return true;
            }
        }
        return false;
    }

    bool visibleBreakPrompt(double threshold) const {
        return flag(SessionOp::FindBreakPrompt, {threshold}) && !flag(SessionOp::DialogInteract);
    }

    bool macroBreakPrompt() const {
        if (flag(SessionOp::VisibleBreakPrompt, {0.8})) setBool(Bool::CanBreak, true);
        return getBool(Bool::CanBreak);
    }

    bool breakF(bool force) const {
        if (force) action(SessionOp::TapF, {0.05});
        if (!getBool(Bool::CanBreak) && !flag(SessionOp::CheckBreak)) return false;
        const double start = now();
        while (now() - start < 0.5 ||
               (now() - start < 5. &&
                (getBool(Bool::CanBreak) || flag(SessionOp::CheckBreak)))) {
            action(SessionOp::TapF, {0.1});
            action(SessionOp::ClickDefault);
            action(SessionOp::Sleep, {0.1});
            setBool(Bool::CanBreak, false);
        }
        return true;
    }

    void checkCombat() const {
        action(SessionOp::Checkpoint);
        action(SessionOp::Watchdog);
        if (getBool(Bool::SkipCombatCheck) || getBool(Bool::Checking) ||
            !getBool(Bool::Engaged)) {
            return;
        }
        guarded(Bool::Checking, true, [&] {
            if (!flag(SessionOp::CombatActive)) fail(8.);
        });
    }

    void resetCombat() const {
        if (flag(SessionOp::StreamedImage) && !flag(SessionOp::CloudMode)) {
            action(SessionOp::SetLastHealthSeen, {-1.});
        }
        setBool(Bool::ContextCombat, false);
        setCount(Count::TargetEscCount, 0.);
        for (const auto field :
             {Bool::CanBreak, Bool::HasLevitator, Bool::InLiberation, Bool::Engaged,
              Bool::LockConfirmed}) {
            setBool(field, false);
        }
        action(SessionOp::ClearCheckedVersion);
        action(SessionOp::VisionReset);
        setCount(Count::CombatState, 0.);
        setCount(Count::LockStableCount, 0.);
        setCount(Count::UnlockStableCount, 0.);
        setTime(Time::LastLockAttemptAt, -1.);
        setTime(Time::LastLockAttemptSeq, -1.);
        setTime(Time::LockWindowStartAt, -1.);
        setTime(Time::LastHealthCheck, -1.);
        setBool(Bool::HealthCache, false);
    }

    void syncCurrentMembers(double cur) const {
        const size_t count = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < count; ++i) {
            const bool matches = call(SessionOp::MemberIndex, {double(i)}) == cur;
            action(SessionOp::SetMemberCurrent, {double(i), double(matches ? 1 : 0)});
        }
    }

    void performCurrent() const {
        auto hud = observedParty();
        if (hud.current < 0 && flag(SessionOp::StreamedImage)) {
            action(SessionOp::ReleaseInput);
            if (!flag(SessionOp::WaitCurrentRestore, {1.5})) fail(9.);
            hud = observedParty();
        }
        if (hud.hud == BattleSignal::Present &&
            double(hud.partySize) == call(SessionOp::PartySize) && hud.current >= 0 &&
            hud.current < int32_t(hud.partySize)) {
            syncCurrentMembers(double(hud.current));
        }
        if (!flag(SessionOp::CurrentExists)) fail(9.);
        action(SessionOp::SetActorPerform, {now()});
        if (!flag(SessionOp::MacroExists) || !flag(SessionOp::MacroPerform)) {
            action(SessionOp::ActorPerform);
        }
        action(SessionOp::PublishParty);
    }

    bool restoreCondition() const {
        action(SessionOp::Watchdog);
        if (observedHud()) return true;
        if (!flag(SessionOp::ResultChecked) ||
            now() - call(SessionOp::ResultCheckedAt) >= 0.5) {
            action(SessionOp::SetResultChecked, {1.});
            action(SessionOp::SetResultCheckedAt, {now()});
            const double result = call(SessionOp::ChallengeResult);
            if (result != 0.) fail(result == 2. ? 10. : 11.);
        }
        return false;
    }

    void maintainTargetLock(bool locked, bool health, uint64_t seq) const {
        if (!locked && !health) return;
        const bool autoTarget =
            !flag(SessionOp::AutoTask) || flag(SessionOp::AutoTargetSetting);
        if (!autoTarget) return;
        const double t = now();
        const double lastAttempt = getTime(Time::LastLockAttemptAt);
        if (locked) {
            setCount(Count::UnlockStableCount, 0.);
            if (getBool(Bool::LockConfirmed)) return;
            // Ignore pre-toggle or transient frames right after sending middle click.
            if (lastAttempt >= 0. && t - lastAttempt < 0.35) return;
            const double stable =
                call(SessionOp::GetCount, {double(int32_t(Count::LockStableCount))}) + 1.;
            setCount(Count::LockStableCount, stable);
            if (stable >= 3.) setBool(Bool::LockConfirmed, true);
            return;
        }
        setCount(Count::LockStableCount, 0.);
        if (getBool(Bool::LockConfirmed)) return;
        const double winStart = getTime(Time::LockWindowStartAt);
        if (winStart < 0. || t - winStart > 12.0) return;
        const double unlocked =
            call(SessionOp::GetCount, {double(int32_t(Count::UnlockStableCount))}) + 1.;
        setCount(Count::UnlockStableCount, unlocked);
        const double requiredUnlocked = (lastAttempt < 0.) ? 2. : 3.;
        if (unlocked < requiredUnlocked) return;
        const double iv =
            flag(SessionOp::CloudMode)
                ? std::clamp(call(SessionOp::CloudRetargetInterval), 0.7, 2.)
                : 0.7;
        if (lastAttempt >= 0. && t - lastAttempt < iv) return;
        const double lastSeq = getTime(Time::LastLockAttemptSeq);
        if (lastSeq >= 0. && seq != 0 && double(seq) < lastSeq + 2.) return;
        action(SessionOp::ClickMiddle, {iv});
        setTime(Time::LastLockAttemptAt, t);
        setTime(Time::LastLockAttemptSeq, seq != 0 ? double(seq) : -1.);
        setCount(Count::UnlockStableCount, 0.);
    }

    bool combatActive() const {
        const bool forcedEndgame = flag(SessionOp::ForcedEndgameBattle);
        if (forcedEndgame && flag(SessionOp::HasEndCondition) && flag(SessionOp::EndCondition)) {
            action(SessionOp::ReleaseInput);
            action(SessionOp::ResetCombat);
            return false;
        }
        if (getBool(Bool::InLiberation)) return true;
        const bool echoFarm = flag(SessionOp::EchoFinishAssist);
        const bool local = flag(SessionOp::LocalDesktopGame);
        if (getBool(Bool::Engaged)) {
            if (flag(SessionOp::CheckedVersionMatches)) return true;
            if (!observedHud()) {
                action(SessionOp::ReleaseInput);
                action(SessionOp::Log, {2.});
                if (!flag(SessionOp::WaitHudRestore,
                          {flag(SessionOp::AutoTask) ? 1.5 : 15., 0.1})) {
                    fail(12.);
                }
                action(SessionOp::Log, {3.});
            }
            if ((flag(SessionOp::DesktopCapture) || flag(SessionOp::StreamedImage)) &&
                flag(SessionOp::HasEndCondition) && flag(SessionOp::EndCondition)) {
                action(SessionOp::ReleaseInput);
                action(SessionOp::ResetCombat);
                return false;
            }
            action(SessionOp::CheckBreak);
            const bool cur = flag(SessionOp::CurrentExists);
            const bool python = flag(SessionOp::PythonMacro);
            if (cur && (python ? flag(SessionOp::PythonSkipCombatCheck)
                               : flag(SessionOp::BuiltinSkipCombatCheck))) {
                return true;
            }
            if (flag(SessionOp::HasOnCombatCheck) && !flag(SessionOp::OnCombatCheck)) {
                action(SessionOp::ResetCombat);
                return false;
            }
            if (forcedEndgame) {
                // Lock-on remains a best-effort action; its failure must not
                // turn the explicitly armed F-start challenge into a win/exit.
                (void)flag(SessionOp::TargetEnemy);
                action(SessionOp::SetCheckedVersionFrame);
                return true;
            }
            const auto [locked, health, evidence] = battleEvidence(true);
            const bool inCombat = combatObserve(evidence);
            if (locked || health) {
                maintainTargetLock(locked, health, evidence.sequence);
                action(SessionOp::SetCheckedVersionFrame);
                return true;
            }
            if (inCombat) return true;
            if (flag(SessionOp::HasEndCondition) && flag(SessionOp::EndCondition)) {
                action(SessionOp::ResetCombat);
                return false;
            }
            const bool retarget =
                !local || !flag(SessionOp::AutoTask) || flag(SessionOp::AutoTargetSetting);
            if (retarget && flag(SessionOp::TargetEnemy)) {
                if (local) action(SessionOp::SetLastHealthSeen, {now()});
                action(SessionOp::SetCheckedVersionFrame);
                return true;
            }
            if (flag(SessionOp::MonthlyCard)) return true;
            if (local) action(SessionOp::ReleaseInput);
            action(SessionOp::ResetCombat);
            return false;
        }
        if (!flag(SessionOp::LoadParty)) return false;
        const bool target = flag(SessionOp::TargetLocked);
        const bool autoTarget =
            !flag(SessionOp::AutoTask) || flag(SessionOp::AutoTargetSetting);
        const bool boss = flag(SessionOp::BossFeatures);
        if (!forcedEndgame && !target && !(autoTarget && (flag(SessionOp::SessionHealthBar) || boss))) {
            return false;
        }
        if (!forcedEndgame && !target && !flag(SessionOp::TargetEnemy)) return false;
        if (echoFarm || local) action(SessionOp::SetLastHealthSeen, {now()});
        setBool(Bool::HasLevitator, flag(SessionOp::LevitatorFeature));
        if (flag(SessionOp::PythonMacro)) action(SessionOp::MacroReset);
        setBool(Bool::Engaged, true);
        setBool(Bool::ContextCombat, true);
        setCount(Count::CombatState, 2.);
        setTime(Time::LastEvidenceAt, now());
        setBool(Bool::LockConfirmed, false);
        setCount(Count::LockStableCount, double(target ? 1 : 0));
        setCount(Count::UnlockStableCount, 0.);
        if (target) setTime(Time::LastLockAttemptAt, -1.);
        setTime(Time::LastLockAttemptSeq, -1.);
        setTime(Time::LockWindowStartAt, now());
        return true;
    }

    void autoLoop(bool &ran) const {
        bool switched = getBool(Bool::Engaged);
        while (flag(SessionOp::CombatActive)) {
            ran = true;
            if (!switched) {
                action(SessionOp::SwitchHealer);
                switched = true;
            }
            action(SessionOp::PerformCurrent);
            action(SessionOp::NextFrame);
        }
    }

    void releaseReset() const {
        action(SessionOp::ReleaseInput);
        action(SessionOp::ResetCombat);
    }

    [[noreturn]] void releaseRethrow() const {
        action(SessionOp::ClearException);
        releaseReset();
        action(SessionOp::RethrowHandled);
        throw HostError{kHostError};
    }

    void autoEnd(bool ran) const {
        if (!ran) return;
        if (flag(SessionOp::AutoEnabled)) {
            if (flag(SessionOp::MacroExists)) action(SessionOp::MacroCombatEnd);
            if ((!flag(SessionOp::MacroExists) || !flag(SessionOp::SelectedPython)) &&
                flag(SessionOp::CurrentExists)) {
                action(SessionOp::ActorCombatEnd);
            }
        }
        const size_t count = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < count; ++i) action(SessionOp::ResetMember, {double(i)});
        if (flag(SessionOp::AutoEnabled)) action(SessionOp::SwitchHealer);
    }

    bool runAutoCombat() const {
        if (!flag(SessionOp::InTeam)) return false;
        const bool earth = flag(SessionOp::EarthFeature);
        const bool exit = flag(SessionOp::RealmExitFeature);
        const bool world = earth && !exit;
        const bool realm = exit && !earth;
        setBool(Bool::OpenWorld, !realm);
        setBool(Bool::UseLiberation, flag(SessionOp::UseLiberationSetting) || !world);
        bool ran = false;
        try {
            autoLoop(ran);
        } catch (const HostError &) {
            const int32_t kind = int32_t(call(SessionOp::ExceptionKind));
            if (kind == 3) {
                action(SessionOp::ClearException);
                if (getBool(Bool::Engaged) && !flag(SessionOp::InTeam)) {
                    action(SessionOp::ReleaseInput);
                    setBool(Bool::InLiberation, false);
                    action(SessionOp::ClearCheckedVersion);
                } else {
                    releaseReset();
                }
                action(SessionOp::LogException);
                return ran;
            } else if (kind == 4 || kind == 7) {
                action(SessionOp::ClearException);
                action(SessionOp::LogException);
            } else {
                releaseRethrow();
            }
        }
        action(SessionOp::ReleaseInput);
        try {
            autoEnd(ran);
        } catch (const HostError &) {
            releaseRethrow();
        }
        action(SessionOp::ResetCombat);
        return ran;
    }

    bool chooseNext(bool intro, bool lowCon) const {
        action(SessionOp::ClearCandidates);
        const size_t count = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < count; ++i) {
            const double iD = double(i), inD = double(intro ? 1 : 0), lcD = double(lowCon ? 1 : 0);
            std::array<double, 3> overridden{};
            if (flag(SessionOp::PythonMacro)) {
                overridden = values(SessionOp::PythonPriority, {iD, inD, lcD});
            } else if (flag(SessionOp::MacroExists)) {
                overridden = values(SessionOp::NativeMacroPriority, {iD, inD, lcD});
            }
            const double priority = overridden[0] != 0.
                                        ? overridden[1]
                                        : call(SessionOp::BuiltinPriority, {iD, inD, lcD});
            action(SessionOp::AppendCandidate, {iD, priority});
        }
        const double index = call(SessionOp::ChooseDecision, {double(intro ? 1 : 0)});
        action(SessionOp::LogSwitch);
        const bool same = flag(SessionOp::DecisionMatchesPrevious);
        action(SessionOp::DisposeCandidates);
        if (same) {
            action(SessionOp::ClearTarget);
            return false;
        }
        action(SessionOp::SetTarget, {index});
        return true;
    }

    void switchNext(bool freeIntro, bool lowCon) const {
        action(SessionOp::UpdatePortraits);
        bool intro = freeIntro;
        if (!intro) {
            double concerto = call(SessionOp::PreviousCon);
            if (concerto > 0.8 && concerto != 1.) {
                action(SessionOp::Sleep, {0.05});
                action(SessionOp::NextFrame);
                concerto = call(SessionOp::PreviousCon);
            }
            intro = concerto == 1.;
        }
        if (!chooseNext(intro, lowCon)) {
            action(SessionOp::PreviousNormalAttack, {0.2});
            return;
        }
        action(SessionOp::ApplyIntro, {double(intro ? 1 : 0)});
        const double start = now();
        double lastClick = 0.;
        const bool remote = flag(SessionOp::DesktopCapture) && flag(SessionOp::StreamedImage) &&
                            !flag(SessionOp::LocalDesktopGame);
        const bool typed = host.observe != nullptr;
        const bool useTyped = remote && typed;
        std::optional<uint64_t> firstTargetFrame;
        std::optional<uint64_t> firstPreviousFrame;
        std::optional<uint64_t> sentFrame;
        int32_t stableOther = -1;
        uint64_t stableOtherFrame = 0;

        while (now() - start <= 10.) {
            if (!flag(SessionOp::TargetSkipCheck, {double(intro ? 1 : 0)})) {
                action(SessionOp::CheckCombat);
            } else {
                action(SessionOp::Watchdog);
            }
            const auto party = observedParty();
            std::array<double, 3> hud{double(party.hud == BattleSignal::Present ? 1 : 0),
                                      double(party.partySize), double(party.current)};
            if ((!useTyped || !sentFrame.has_value()) && flag(SessionOp::TargetDowned)) {
                if (!chooseNext(intro, lowCon)) {
                    action(SessionOp::PreviousNormalAttack, {0.2});
                    return;
                }
                firstTargetFrame.reset();
                firstPreviousFrame.reset();
                sentFrame.reset();
                action(SessionOp::ApplyIntro, {double(intro ? 1 : 0)});
                action(SessionOp::NextFrame);
                continue;
            }
            bool targetConfirmed = false;
            if (remote) {
                const double target = call(SessionOp::TargetIndex);
                if (hud[0] == 0. || hud[1] != call(SessionOp::PartySize) || hud[2] < 0.) {
                    firstTargetFrame.reset();
                    firstPreviousFrame.reset();
                    stableOther = -1;
                    action(SessionOp::Sleep, {0.025});
                    action(SessionOp::NextFrame);
                    continue;
                }
                if (hud[2] == target) {
                    firstPreviousFrame.reset();
                    const uint64_t frame =
                        useTyped ? party.sequence : uint64_t(call(SessionOp::SwitchFrameSequence));
                    targetConfirmed =
                        useTyped
                            ? switchEvidence(sentFrame.value_or(0), firstTargetFrame.value_or(0),
                                             frame) == 2
                            : (firstTargetFrame.has_value() && frame != *firstTargetFrame);
                    if (!targetConfirmed) {
                        if (!useTyped || frame > sentFrame.value_or(0)) {
                            if (!firstTargetFrame) firstTargetFrame = frame;
                        }
                        action(SessionOp::Sleep, {0.025});
                        action(SessionOp::NextFrame);
                        continue;
                    }
                } else {
                    firstTargetFrame.reset();
                }
            }
            const double old = call(SessionOp::PreviousIndex);
            if (useTyped && !targetConfirmed && hud[2] != old) {
                firstPreviousFrame.reset();
                if (stableOther == party.current && party.sequence > stableOtherFrame) {
                    (void)flag(SessionOp::LoadParty, {0.});
                    return;
                }
                stableOther = party.current;
                stableOtherFrame = party.sequence;
                action(SessionOp::Sleep, {0.025});
                action(SessionOp::NextFrame);
                continue;
            }
            stableOther = -1;
            if (sentFrame.has_value() && useTyped && !targetConfirmed) {
                const uint8_t state =
                    switchEvidence(*sentFrame, firstPreviousFrame.value_or(0), party.sequence);
                if (state == 1 && !firstPreviousFrame) firstPreviousFrame = party.sequence;
                if (state != 2 || now() - lastClick < 0.45) {
                    action(SessionOp::Sleep, {0.025});
                    action(SessionOp::NextFrame);
                    continue;
                }
                if (flag(SessionOp::TargetDowned)) {
                    (void)flag(SessionOp::LoadParty, {0.});
                    return;
                }
            }
            if (hud[2] == old && (!useTyped || !sentFrame.has_value())) {
                action(SessionOp::UpdatePortraits);
                const bool refreshed = intro || flag(SessionOp::PreviousConFull);
                if (refreshed != intro) {
                    intro = refreshed;
                    if (!chooseNext(intro, lowCon)) {
                        action(SessionOp::PreviousNormalAttack, {0.2});
                        return;
                    }
                }
                action(SessionOp::ApplyIntro, {double(intro ? 1 : 0)});
                if (intro && flag(SessionOp::PreviousCheckF)) action(SessionOp::BreakF);
            }
            if (!targetConfirmed && flag(SessionOp::TargetWaitSwitch)) {
                action(SessionOp::ClickDefault);
                action(SessionOp::Sleep, {0.1});
                continue;
            }
            const double cd = useTyped ? 0.35 : (remote ? 0.25 : 0.1);
            if (!targetConfirmed && now() - lastClick > cd) {
                lastClick = now();
                if (useTyped) {
                    sentFrame = party.sequence;
                    firstPreviousFrame.reset();
                }
                action(SessionOp::TapTargetIndex, {remote || useTyped ? 0.05 : 0.01});
                if (!remote && !useTyped) {
                    action(SessionOp::Sleep, {0.001});
                    action(SessionOp::ClickDefault);
                    action(SessionOp::Sleep, {0.001});
                }
            }
            if ((remote || useTyped) && !targetConfirmed) {
                action(SessionOp::Sleep, {0.025});
                action(SessionOp::NextFrame);
                continue;
            }
            const auto currentHud = useTyped ? hud : values(SessionOp::ReadHud);
            if (currentHud[0] == 0.) {
                if (flag(SessionOp::StreamedImage) && flag(SessionOp::WaitCurrentRestore, {1.})) {
                    continue;
                }
                action(SessionOp::Watchdog);
                fail(14.);
            }
            if (currentHud[2] == call(SessionOp::TargetIndex)) {
                setBool(Bool::InLiberation, false);
                if (!intro && flag(SessionOp::PreviousCheckF)) action(SessionOp::BreakF);
                action(SessionOp::PreviousSwitchOut, {double(intro ? 1 : 0)});
                action(SessionOp::SetTargetCurrent);
                action(SessionOp::SetTargetSwitchIn, {now()});
                if (intro) {
                    action(SessionOp::FreezeSwitchIntro);
                    action(SessionOp::SetPreviousOutro, {now()});
                }
                if (flag(SessionOp::HasSwitchPost)) {
                    action(SessionOp::RunSwitchPost, {double(intro ? 1 : 0)});
                }
                action(SessionOp::PublishParty);
                return;
            }
            action(SessionOp::NextFrame);
        }
        if (flag(SessionOp::DeathDialog)) fail(5.);
        if (useTyped && flag(SessionOp::LoadParty, {0.})) return;
        fail(13.);
    }

    void freeHeal(bool entryAtHeal) const {
        action(SessionOp::CreateNavigation);
        const bool realm = flag(SessionOp::InRealm);
        if (realm) action(SessionOp::ExitRealm, {120.});
        if (!realm || !entryAtHeal) action(SessionOp::HealAtBeacon);
    }

    void recoverStartingPopup(bool entryAtHeal) const {
        if (!flag(SessionOp::DeathDialog)) return;
        action(SessionOp::ResetCombat);
        action(SessionOp::CloseRevivalDialog);
        freeHeal(entryAtHeal);
        action(SessionOp::Log, {5.});
    }

    void recoverDead(bool entryAtHeal) const {
        action(SessionOp::ReleaseInput);
        action(SessionOp::ResetCombat);
        setTime(Time::Deadline, 0.);
        action(SessionOp::CloseRevivalDialog);
        if (flag(SessionOp::HasRecovery)) {
            action(SessionOp::CustomRecovery);
        } else {
            freeHeal(entryAtHeal);
        }
        action(SessionOp::ResetCombat);
        action(SessionOp::Log, {4.});
        fail(18.);
    }

    bool closeRevivalDialog() const {
        if (!flag(SessionOp::DeathDialog)) return false;
        action(SessionOp::ReleaseInput);
        return guarded(Bool::CheckingDialog, true, [&] {
            return guarded(Bool::SkipCombatCheck, true, [&] {
                action(SessionOp::ContextEscape, {0.5});
                if (flag(SessionOp::WaitDeathClosed, {2.})) return true;
                action(SessionOp::ClosePopupClick, {0.803, 0.196, 0.5});
                if (!flag(SessionOp::WaitDeathClosed, {2.})) fail(19.);
                return true;
            });
        });
    }

    void updatePortraits() const {
        const size_t count = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < count; ++i) {
            const double iD = double(i);
            if (!flag(SessionOp::MemberCurrent, {iD}) && call(SessionOp::MemberRing, {iD}) >= 0. &&
                !flag(SessionOp::MemberLiberationReady, {iD}) &&
                flag(SessionOp::FindLiberationPortrait, {iD})) {
                action(SessionOp::SetMemberLiberationReady, {iD});
            }
        }
    }

    bool isHealer(double member) const {
        return flag(SessionOp::PythonMacro) ? flag(SessionOp::PythonHealer, {member})
                                            : call(SessionOp::MemberRole, {member}) == 2.;
    }

    void switchHealer() const {
        if (!flag(SessionOp::HudVisible)) return;
        const bool task = flag(SessionOp::TaskIdMatch, {0.}) || flag(SessionOp::TaskIdMatch, {1.});
        const bool own = task || flag(SessionOp::AutoTask);
        const bool enabled = own ? flag(SessionOp::HealerTaskSetting) : flag(SessionOp::HealerGlobalSetting);
        if (!enabled) return;
        if (!flag(SessionOp::CurrentExists) || isHealer(-1.)) return;
        int32_t healer = -1;
        const int32_t count = int32_t(call(SessionOp::PartySize));
        for (int32_t i = 0; i < count; ++i) {
            if (isHealer(double(i))) {
                healer = i;
                break;
            }
        }
        if (healer < 0) return;
        guarded(Bool::SkipCombatCheck, true, [&] {
            const double start = now();
            while (now() - start < 6.) {
                const auto hud = values(SessionOp::ReadHud);
                if (hud[0] != 0. && hud[2] != call(SessionOp::CurrentIndex)) {
                    syncCurrentMembers(hud[2]);
                    return;
                }
                action(SessionOp::TapMember, {double(healer)});
                action(SessionOp::Sleep, {0.2});
            }
        });
    }

    void roundLoop(int32_t retryLimit) const {
        int32_t interruptions = 0;
        for (;;) {
            try {
                while (flag(SessionOp::CombatActive)) {
                    action(SessionOp::Watchdog);
                    action(SessionOp::PerformCurrent);
                    action(SessionOp::NextFrame);
                }
                break;
            } catch (const HostError &) {
                const int32_t kind = int32_t(call(SessionOp::ExceptionKind));
                if (kind == 3) {
                    action(SessionOp::ClearException);
                    action(SessionOp::ReleaseInput);
                    setBool(Bool::InLiberation, false);
                    action(SessionOp::LogException);
                    interruptions += 1;
                    if (interruptions > retryLimit) fail(16.);
                    if (!flag(SessionOp::WaitTeamOrDeath, {5.})) fail(17.);
                    action(SessionOp::Watchdog);
                    if (flag(SessionOp::DeathDialog)) fail(5.);
                    action(SessionOp::LogRetry, {double(interruptions), double(retryLimit)});
                } else if (kind == 4 || kind == 7) {
                    action(SessionOp::ClearException);
                    action(SessionOp::LogException);
                    break;
                } else {
                    throw;
                }
            }
        }
    }

    bool combatOnceBody(const double *args, bool confirmedSettlementHandoff) const {
        if (flag(SessionOp::DeathDialog)) fail(5.);
        const double until = now() + args[0];
        bool found = false;
        for (;;) {
            action(SessionOp::Watchdog);
            if (flag(SessionOp::ForcedEndgameBattle) && flag(SessionOp::HasEndCondition) &&
                flag(SessionOp::EndCondition)) {
                action(SessionOp::ReleaseInput);
                action(SessionOp::ResetCombat);
                return false;
            }
            if (flag(SessionOp::CombatActive)) {
                found = true;
                break;
            }
            if (args[2] != 0.) tryMiddleClick(0.5);
            action(SessionOp::ContextSleep, {0.02});
            if (now() < until) continue;
            break;
        }
        if (!found) {
            if (args[1] != 0.) fail(15.);
            action(SessionOp::ResetCombat);
            return false;
        }
        setTime(Time::Deadline, now() + args[5]);
        const double count = call(SessionOp::GetCount, {double(int32_t(Count::CombatCount))}) + 1.;
        setCount(Count::CombatCount, count);
        if (flag(SessionOp::HasInfo)) action(SessionOp::CombatCountInfo, {count});
        action(SessionOp::SwitchHealer);
        const int32_t retryLimit =
            flag(SessionOp::ResumeInterrupted)
                ? std::clamp(int32_t(call(SessionOp::RecoveryRetryLimit)), 1, 10)
                : 0;
        roundLoop(retryLimit);
        // Only a stage-owned, verified result lets normal Tower recognition
        // hand control back before the world-combat healer/HUD cleanup.
        if ((confirmedSettlementHandoff || flag(SessionOp::ForcedEndgameBattle)) &&
            flag(SessionOp::HasEndCondition) && flag(SessionOp::EndCondition)) {
            action(SessionOp::ReleaseInput);
            setTime(Time::Deadline, 0.);
            action(SessionOp::ResetCombat);
            return true;
        }
        if (flag(SessionOp::DeathDialog)) fail(5.);
        if (flag(SessionOp::EchoFinishAssist)) (void)call(SessionOp::ChallengeResult);
        action(SessionOp::ReleaseInput);
        if (flag(SessionOp::MacroExists)) action(SessionOp::MacroCombatEnd);
        if ((!flag(SessionOp::MacroExists) || !flag(SessionOp::SelectedPython)) &&
            flag(SessionOp::CurrentExists)) {
            action(SessionOp::ActorCombatEnd);
        }
        const size_t partyCount = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < partyCount; ++i) action(SessionOp::ResetMember, {double(i)});
        action(SessionOp::SwitchHealer);
        if (flag(SessionOp::DeathDialog)) fail(5.);
        setTime(Time::Deadline, 0.);
        action(SessionOp::ResetCombat);
        action(SessionOp::WaitTeamAfterCombat, {10.});
        return true;
    }

    void clearRound() const {
        action(SessionOp::ReleaseInput);
        setTime(Time::Deadline, 0.);
        action(SessionOp::ResetCombat);
    }

    bool combatOnce(const double *args, bool confirmedSettlementHandoff) const {
        if (!std::isfinite(args[0]) || args[0] < 0. || !std::isfinite(args[5]) ||
            args[5] <= 0. || args[5] > 7200.) {
            fail(20.);
        }
        return guarded(Bool::CombatScope, true, [&] {
            return guarded(Bool::SkipCombatCheck, false, [&] {
                setBool(Bool::OpenWorld, false);
                setBool(Bool::UseLiberation, args[4] != 0.);
                setTime(Time::LastDeathCheck, -1.);
                try {
                    return combatOnceBody(args, confirmedSettlementHandoff);
                } catch (const HostError &) {
                    const int32_t kind = int32_t(call(SessionOp::ExceptionKind));
                    action(SessionOp::ClearException);
                    if (kind == 2) {
                        action(SessionOp::RecoverDead);
                        return false;
                    }
                    clearRound();
                    if (kind != 1 && flag(SessionOp::DeathDialog)) {
                        action(SessionOp::RecoverDead);
                        return false;
                    }
                    action(SessionOp::RethrowHandled);
                    throw;
                }
            });
        });
    }

    bool loadParty() const {
        const auto hud = values(SessionOp::ReadHud);
        if (hud[0] == 0.) return false;
        if (flag(SessionOp::PartyScanMatches) && call(SessionOp::PartySize) == hud[1]) {
            syncCurrentMembers(hud[2]);
            action(SessionOp::PublishParty);
            return call(SessionOp::PartySize) >= 2.;
        }
        action(SessionOp::StorePartyScan);
        const size_t count = size_t(hud[1]);
        for (size_t i = 0; i < count; ++i) {
            const bool prev = double(i) < call(SessionOp::PartySize);
            action(SessionOp::ReadIdentity, {double(i), double(prev ? 1 : 0)});
            if (flag(SessionOp::ObservedIdentityExists) &&
                !flag(SessionOp::ObservedIdentitySupported)) {
                action(SessionOp::UnsupportedCharacter, {double(i)});
                throw HostError{kHostError};
            }
            action(SessionOp::AppendIdentity);
        }
        bool changed = call(SessionOp::PartySize) != hud[1];
        const size_t identities = size_t(call(SessionOp::IdentityCount));
        for (size_t i = 0; i < identities; ++i) {
            const double iD = double(i);
            if (flag(SessionOp::IdentityExists, {iD}) &&
                (iD >= call(SessionOp::PartySize) || !flag(SessionOp::MemberExists, {iD}) ||
                 !flag(SessionOp::MemberMatchesIdentity, {iD}))) {
                changed = true;
            }
        }
        if (changed) {
            action(SessionOp::DropMacro);
            action(SessionOp::ClearSelectedTeam);
        }
        action(SessionOp::ResizeParty, {hud[1]});
        action(SessionOp::ResizeDefinitions, {hud[1]});
        for (size_t i = 0; i < count; ++i) {
            const double iD = double(i);
            if (flag(SessionOp::IdentityExists, {iD})) {
                action(SessionOp::CopyIdentityDefinition, {iD});
                if (!flag(SessionOp::MemberExists, {iD}) ||
                    !flag(SessionOp::MemberMatchesIdentity, {iD})) {
                    action(SessionOp::CreateIdentifiedMember, {iD});
                }
                action(SessionOp::StoreIdentityDefinition, {iD});
            } else if (!flag(SessionOp::MemberExists, {iD})) {
                action(SessionOp::CreateUnknownMember, {iD});
            }
            action(SessionOp::ResetMember, {iD});
            action(SessionOp::SetMemberCurrent, {iD, double(iD == hud[2] ? 1 : 0)});
        }
        if (flag(SessionOp::TeamsExist)) {
            action(SessionOp::ReadTeamSelection);
        } else {
            action(SessionOp::EmptyTeamSelection);
        }
        if (!flag(SessionOp::TeamSelectionMatches)) {
            action(SessionOp::DropMacro);
            action(SessionOp::StoreTeamSelection);
            action(SessionOp::ClearBridgeInfo);
            const bool python = flag(SessionOp::SelectionPython);
            action(SessionOp::PublishPartyState, {double(python ? 1 : 0)});
            if (flag(SessionOp::TeamsExist)) action(SessionOp::CreateSelectedMacro);
        }
        if (flag(SessionOp::MacroExists) && !flag(SessionOp::PythonMacro)) {
            action(SessionOp::MacroReset);
        }
        setTime(Time::CombatStart, now());
        action(SessionOp::PublishParty);
        return call(SessionOp::PartySize) >= 2.;
    }

    void publishParty() const {
        if (!flag(SessionOp::HasCombatInfo)) return;
        const auto hud = values(SessionOp::ReadHud);
        const size_t count = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < count; ++i) {
            const bool cur = hud[0] != 0. && call(SessionOp::MemberIndex, {double(i)}) == hud[2];
            action(SessionOp::AppendPartyMember, {double(i), double(cur ? 1 : 0)});
        }
        const double mode = flag(SessionOp::SelectedPython)
                                ? 1.
                                : (flag(SessionOp::SelectedTeamEmpty) ? 0. : 2.);
        action(SessionOp::BuildPartyIdentity, {mode, hud[0]});
        action(SessionOp::BuildPartyKey);
        action(SessionOp::InitializePartyReport);
        if (flag(SessionOp::SelectedPython)) action(SessionOp::AppendPartyBridge);
        if (flag(SessionOp::PartyReportMatches) ||
            (flag(SessionOp::PartyKeyMatches) && now() - getTime(Time::LastPartyReport) < 0.25)) {
            return;
        }
        action(SessionOp::StorePartyKey);
        action(SessionOp::StorePartyReport);
        setTime(Time::LastPartyReport, now());
        action(SessionOp::EmitPartyInfo);
    }

    void snapshot() const {
        action(SessionOp::SnapshotPath);
        if (!flag(SessionOp::MakeSnapshotDirectory)) {
            action(SessionOp::Log, {6.});
            return;
        }
        action(SessionOp::SanitizeSnapshotName);
        if (!flag(SessionOp::EncodeSnapshot)) return;
        action(SessionOp::CreateSnapshotFile);
        if (!flag(SessionOp::OpenSnapshot) || !flag(SessionOp::WriteSnapshot) ||
            !flag(SessionOp::CommitSnapshot)) {
            action(SessionOp::Log, {7.});
        }
    }

    void characters() const {
        const size_t count = size_t(call(SessionOp::PartySize));
        for (size_t i = 0; i < count; ++i) action(SessionOp::AppendMemberPointer, {double(i)});
    }

    void hotkey(double skill) const {
        if (skill == 0. || skill == 1. || skill == 2.) {
            action(SessionOp::ReadHotkey, {skill});
        } else {
            action(SessionOp::ExtraHotkey);
        }
    }

    bool feature() const {
        if (!flag(SessionOp::FeatureBoxEmpty)) action(SessionOp::FeatureSearchBox);
        return flag(SessionOp::FindFeature);
    }

    void bestInBox(double threshold) const {
        double score = threshold;
        const size_t count = size_t(call(SessionOp::CandidateNameCount));
        for (size_t i = 0; i < count; ++i) {
            if (flag(SessionOp::FindCandidate, {double(i)})) {
                const double confidence = call(SessionOp::CandidateConfidence);
                if (confidence >= score) {
                    action(SessionOp::StoreBestCandidate, {double(i)});
                    score = confidence;
                }
            }
        }
    }

    static bool regionInside(const double *a) {
        return !(a[0] < 0. || a[1] < 0. || a[2] >= a[4] || a[3] >= a[5]);
    }

    double concerto() const {
        action(SessionOp::CaptureConcertoState);
        const double percent = call(SessionOp::DetectConcerto);
        action(SessionOp::RestoreConcertoCache);
        bool changed = false;
        for (int i = 0; i < 6; ++i) {
            if (call(SessionOp::BeforeCalibrationArea, {double(i)}) !=
                call(SessionOp::CurrentCalibrationArea, {double(i)})) {
                changed = true;
                break;
            }
        }
        if (changed) {
            for (int i = 0; i < 6; ++i) {
                action(SessionOp::StoreCalibrationArea,
                       {double(i), call(SessionOp::CurrentCalibrationArea, {double(i)})});
            }
            action(SessionOp::WriteCalibration);
        }
        return percent;
    }

    double concertoAreaRatio() const {
        if (call(SessionOp::CharacterRing) < 0.) action(SessionOp::CallCharacterConcerto);
        const double index = call(SessionOp::CharacterRing);
        if (!(index >= 0. && index < 6.) ||
            call(SessionOp::CurrentCalibrationArea, {index}) <= 0.) {
            return 0.;
        }
        action(SessionOp::BuildConcertoRegion);
        if (!flag(SessionOp::ConcertoRegionInside)) return 0.;
        const auto sz = values(SessionOp::FrameSize);
        const double minimum = 1500. / 3840. / 2160. * sz[0] * sz[1];
        const double area = call(SessionOp::CountConcertoRing, {index, minimum});
        return area / call(SessionOp::CurrentCalibrationArea, {index});
    }

    void workshopTaskConfig() const {
        action(SessionOp::ReadTaskConfig);
        const size_t count = size_t(call(SessionOp::OverrideCount));
        for (size_t i = 0; i < count; ++i) action(SessionOp::MergeOverride, {double(i)});
    }

    double run(int32_t method, const double *args, size_t count) const {
        size_t expectedCount = std::numeric_limits<size_t>::max();
        switch (SessionMethod(method)) {
#define OKWW_SESSION_OP(name, id)
#define OKWW_SESSION_METHOD(name, id, cnt)                                                         \
    case SessionMethod::name:                                                                      \
        expectedCount = cnt;                                                                       \
        break;
#include "session.def"
#undef OKWW_SESSION_METHOD
#undef OKWW_SESSION_OP
        default:
            throw HostError{kInvalidAction};
        }
        const bool extendedCombatOnce = SessionMethod(method)==SessionMethod::CombatOnce && count==7;
        if (count != expectedCount && !extendedCombatOnce) throw HostError{kInvalidAction};

        switch (SessionMethod(method)) {
        case SessionMethod::Initialize:
            initialize();
            return 0.;
        case SessionMethod::PollControls:
            pollControls();
            return 0.;
        case SessionMethod::Current:
            return current();
        case SessionMethod::Interval:
            return double(interval(args[0]) ? 1 : 0);
        case SessionMethod::Tap:
            tap(args);
            return 0.;
        case SessionMethod::Click:
            click(args[0]);
            return 0.;
        case SessionMethod::Watchdog:
            watchdog();
            return 0.;
        case SessionMethod::NextFrame:
            nextFrame();
            return 0.;
        case SessionMethod::Sleep:
            sleep(args[0]);
            return 0.;
        case SessionMethod::Cooldown:
            return cooldown(args[0], args[1]);
        case SessionMethod::Available:
            return double(available(args) ? 1 : 0);
        case SessionMethod::HealthBar:
            return double(healthBar() ? 1 : 0);
        case SessionMethod::TargetEnemy:
            return double(targetEnemy() ? 1 : 0);
        case SessionMethod::RefreshObservation:
            refreshObservation();
            return 0.;
        case SessionMethod::WorkshopCheckpoint:
            workshopCheckpoint();
            return 0.;
        case SessionMethod::HasCd:
            return double(cooldown(args[0], args[1]) > 0.2 ? 1 : 0);
        case SessionMethod::TargetLocked:
            return double(targetLocked() ? 1 : 0);
        case SessionMethod::CheckBreak:
            return double(checkBreak() ? 1 : 0);
        case SessionMethod::MacroBreakPrompt:
            return double(macroBreakPrompt() ? 1 : 0);
        case SessionMethod::VisibleBreakPrompt:
            return double(visibleBreakPrompt(args[0]) ? 1 : 0);
        case SessionMethod::BreakF:
            return double(breakF(args[0] != 0.) ? 1 : 0);
        case SessionMethod::CheckCombat:
            checkCombat();
            return 0.;
        case SessionMethod::ResetCombat:
            resetCombat();
            return 0.;
        case SessionMethod::PerformCurrent:
            performCurrent();
            return 0.;
        case SessionMethod::UpdatePortraits:
            updatePortraits();
            return 0.;
        case SessionMethod::SwitchHealer:
            switchHealer();
            return 0.;
        case SessionMethod::CombatActive:
            return double(combatActive() ? 1 : 0);
        case SessionMethod::RestoreCondition:
            return double(restoreCondition() ? 1 : 0);
        case SessionMethod::RunAutoCombat:
            return double(runAutoCombat() ? 1 : 0);
        case SessionMethod::Active:
            action(SessionOp::Watchdog);
            return double(flag(SessionOp::CombatActive) ? 1 : 0);
        case SessionMethod::SwitchNext:
            switchNext(args[0] != 0., args[1] != 0.);
            return 0.;
        case SessionMethod::RecoverStartingPopup:
            recoverStartingPopup(args[0] != 0.);
            return 0.;
        case SessionMethod::CloseRevivalDialog:
            return double(closeRevivalDialog() ? 1 : 0);
        case SessionMethod::CombatOnce:
            return double(combatOnce(args, extendedCombatOnce && args[6]==1.) ? 1 : 0);
        case SessionMethod::RecoverDead:
            recoverDead(args[0] != 0.);
            return 0.;
        case SessionMethod::DeathClosed:
            return double(!flag(SessionOp::DeathDialog) ? 1 : 0);
        case SessionMethod::TeamOrDeath:
            return double((flag(SessionOp::InTeam) || flag(SessionOp::DeathDialog)) ? 1 : 0);
        case SessionMethod::LoadParty:
            return double(loadParty() ? 1 : 0);
        case SessionMethod::PublishParty:
            publishParty();
            return 0.;
        case SessionMethod::NamedImage:
            if (!flag(SessionOp::NamedRegionEmpty)) action(SessionOp::CloneNamedImage);
            return 0.;
        case SessionMethod::Snapshot:
            snapshot();
            return 0.;
        case SessionMethod::Characters:
            characters();
            return 0.;
        case SessionMethod::Hotkey:
            hotkey(args[0]);
            return 0.;
        case SessionMethod::Feature:
            return double(feature() ? 1 : 0);
        case SessionMethod::BestInBox:
            bestInBox(args[0]);
            return 0.;
        case SessionMethod::ImageRegion:
            if (regionInside(args)) action(SessionOp::ExtractRegionImage);
            return 0.;
        case SessionMethod::SegmentedGauge:
            return regionInside(args) ? call(SessionOp::MeasureSegmentedGauge) : 0.;
        case SessionMethod::Concerto:
            return concerto();
        case SessionMethod::ConcertoAreaRatio:
            return concertoAreaRatio();
        case SessionMethod::WorkshopTaskConfig:
            workshopTaskConfig();
            return 0.;
        case SessionMethod::EnsureElement:
            if (call(SessionOp::CharacterRing) < 0.) action(SessionOp::CallCharacterConcerto);
            return 0.;
        case SessionMethod::LogIfInfo:
            if (flag(SessionOp::HasInfo)) action(SessionOp::EmitCombatLog);
            return 0.;
        case SessionMethod::TargetName:
            return double(args[0] == 1600. ? 1 : 0);
        }
        throw HostError{kInvalidAction};
    }
};

} // namespace

extern "C" uint8_t okww_rs_switch_evidence(uint64_t sent, uint64_t first, uint64_t latest) {
    return switchEvidence(sent, first, latest);
}

extern "C" int32_t okww_rs_session_run(const SessionHost *host, int32_t method, const double *args,
                                       size_t count, double *out) {
    if (!host || !out || (count > 0 && !args)) return kHostError;
    try {
        out[0] = SessionRunner{*host}.run(method, args, count);
        out[1] = 0.;
        out[2] = 0.;
        return 1;
    } catch (const HostError &e) {
        return e.code;
    }
}

} // namespace okww::rust
