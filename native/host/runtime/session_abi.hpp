#pragma once
#include "common.hpp"
#include <span>
#include <type_traits>
namespace okww::rust {
enum class SessionOp : int32_t {
#define OKWW_SESSION_OP(name, id) name = id,
#define OKWW_SESSION_METHOD(name, id, count)
#include "session.def"
#undef OKWW_SESSION_METHOD
#undef OKWW_SESSION_OP
};
enum class SessionMethod : int32_t {
#define OKWW_SESSION_OP(name, id)
#define OKWW_SESSION_METHOD(name, id, count) name = id,
#include "session.def"
#undef OKWW_SESSION_METHOD
#undef OKWW_SESSION_OP
};
enum class BattleSignal : uint8_t { Unknown = 0, Absent = 1, Present = 2 };
enum BattleRead : uint32_t { ReadBattleHud = 0, ReadBattleTarget = 1, ReadBattleHealth = 2,
    ReadBattleHealthIfUnlocked = 4, ReadBattleSkills = 8, ReadBattleConcerto = 16 };
struct BattleObservation {
    uint64_t sequence = 0;
    int32_t current = -1;
    uint8_t partySize = 0;
    BattleSignal hud = BattleSignal::Unknown;
    BattleSignal target = BattleSignal::Unknown;
    BattleSignal health = BattleSignal::Unknown;
    uint8_t targetExtended = 0;
    std::array<BattleSignal, 4> skillStates{};
    uint8_t skillHighlighted = 0;
    uint8_t concertoKnown = 0;
    float concerto = 0;
    // Evidence provenance for the Rust-owned combat state machine.
    // ts_ns: monotonic clock (same steady_clock domain as nowNs()).
    // valid: 1 = this frame is usable as evidence; 0 must never mean "out of combat".
    uint64_t ts_ns = 0;
    uint8_t valid = 0;
    // Capture session identity: changes whenever the capture pipeline restarts
    // (frame counter reset). Rust resets its frame-sequence bookkeeping on a new id.
    uint64_t captureSessionId = 0;
    // Authoritative "combat is over" signal (challenge result screen). Unlike a
    // missing lock-on frame this may transition the state machine straight to OUT.
    uint8_t combatOutConfirmed = 0;
};
static_assert(sizeof(BattleObservation) == 64);
struct SessionHost {
    void *context;
    int32_t (*invoke)(void *, int32_t, const double *, size_t, double *);
    int32_t (*observe)(void *, uint32_t, BattleObservation *);
};
static_assert(sizeof(SessionHost) == 24);
extern "C" int32_t okww_rs_session_run(const SessionHost *, int32_t, const double *, size_t, double *);
extern "C" uint8_t okww_rs_switch_evidence(uint64_t sent, uint64_t first, uint64_t latest);
int32_t sessionException(const std::exception_ptr &) noexcept;
template <class Action, class Read = std::nullptr_t>
double sessionRun(SessionMethod method, std::span<const double> args, Action &&action, Read &&read = nullptr) {
    struct Context {
        Action &action;
        Read &read;
        std::exception_ptr error, handled;
    } context{action, read, {}, {}};
    SessionHost host{
        &context, [](void *opaque, int32_t operation, const double *args, size_t, double *out) -> int32_t {
            auto &c = *static_cast<Context *>(opaque);
            const auto op = SessionOp(operation);
            try {
                if (op == SessionOp::ExceptionKind)
                    out[0] = sessionException(c.error);
                else if (op == SessionOp::ClearException)
                    c.handled = std::exchange(c.error, {});
                else if (op == SessionOp::RethrowHandled) {
                    if (c.handled)
                        std::rethrow_exception(c.handled);
                }
                else
                    c.action(op, args, out, c.error ? c.error : c.handled);
                return 1;
            } catch (...) {
                if (!c.error)
                    c.error = std::current_exception();
                return 0;
            }
        }, nullptr};
    if constexpr (!std::is_same_v<std::remove_cvref_t<Read>, std::nullptr_t>) {
        host.observe = [](void *opaque, uint32_t request, BattleObservation *out) -> int32_t {
            auto &c = *static_cast<Context *>(opaque);
            try {
                *out = c.read(request);
                return 1;
            } catch (...) {
                if (!c.error)
                    c.error = std::current_exception();
                return 0;
            }
        };
    }
    double out[3]{};
    const auto status = okww_rs_session_run(&host, int(method), args.data(), args.size(), out);
    if (context.error)
        std::rethrow_exception(context.error);
    if (status != 1)
        throw std::runtime_error("Rust 战斗会话接口异常");
    return out[0];
}
} // namespace okww::rust
