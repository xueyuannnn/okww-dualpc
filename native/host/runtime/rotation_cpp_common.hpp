#pragma once
#include "rotation_abi.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string_view>

namespace okww::rust::cpp_rot {

using Op = RotationOp;
using Method = RotationMethod;

constexpr int32_t kHostError = -1;
constexpr int32_t kInvalidWait = -2;
constexpr int32_t kInvalidAction = -3;

struct RotError {
    int32_t code;
};

namespace field {
constexpr double kInLiberation = 0.;
constexpr double kSkipCombat = 1.;
constexpr double kUseLiberation = 2.;
constexpr double kLevitator = 3.;
constexpr double kOpenWorld = 4.;
} // namespace field

namespace st {
constexpr double kIntro = 0.;
constexpr double kSubIntro = 1.;
constexpr double kCurrent = 2.;
constexpr double kElement = 3.;
constexpr double kCon = 4.;
constexpr double kLastPerform = 5.;
constexpr double kIntroMotion = 6.;
constexpr double kCycleStart = 7.;
constexpr double kLiberationReady = 8.;
constexpr double kEchoReady = 9.;
constexpr double kResonanceReady = 10.;
constexpr double kToolbox = 11.;
constexpr double kLastFullConSwitch = 12.;
constexpr double kLastResonance = 13.;
constexpr double kLastEcho = 14.;
constexpr double kLastLiberation = 15.;
constexpr double kIndex = 16.;
constexpr double kRole = 17.;
} // namespace st

namespace skill {
constexpr double kResonance = 0.;
constexpr double kEcho = 1.;
constexpr double kLiberation = 2.;
} // namespace skill

namespace virt {
constexpr double kResonance = 0.;
constexpr double kEcho = 1.;
constexpr double kLiberation = 2.;
constexpr double kSwitch = 3.;
constexpr double kForte = 4.;
constexpr double kDown = 5.;
constexpr double kFlying = 6.;
constexpr double kNormalAttacks = 7.;
constexpr double kIntro = 8.;
constexpr double kHeavyForte = 9.;
} // namespace virt

inline double cppMaxZero(double value) { return value > 0. ? value : 0.; }

class RotationRunner {
public:
    explicit RotationRunner(const RotationHost &host) : host_(host) {}

    std::array<double, 3> call(Op op, std::initializer_list<double> args = {}) const {
        return callSpan(op, args.begin(), args.size());
    }

    std::array<double, 3> callSpan(Op op, const double *args, size_t n) const {
        std::array<double, 3> out{};
        if (host_.invoke(host_.context, static_cast<int32_t>(op), args, n, out.data()) == 1) {
            return out;
        }
        throw RotError{kHostError};
    }

    double value(Op op, std::initializer_list<double> args = {}) const {
        return call(op, args)[0];
    }

    void action(Op op, std::initializer_list<double> args = {}) const { (void)call(op, args); }

    bool truth(Op op, std::initializer_list<double> args = {}) const {
        return value(op, args) != 0.;
    }

    std::array<double, 3> observeValues(int32_t kind, std::string_view name, std::string_view area,
                                        std::initializer_list<double> args = {}) const {
        if (!host_.query) throw RotError{kHostError};
        std::array<double, 3> out{};
        const int32_t status = host_.query(
            host_.context, kind, reinterpret_cast<const uint8_t *>(name.data()), name.size(),
            reinterpret_cast<const uint8_t *>(area.data()), area.size(), args.begin(), args.size(),
            out.data());
        if (status == 1) return out;
        throw RotError{kHostError};
    }

    double observe(int32_t kind, std::string_view name, std::string_view area,
                   std::initializer_list<double> args = {}) const {
        return observeValues(kind, name, area, args)[0];
    }

    bool feature(std::string_view name, double threshold, std::string_view area = "") const {
        return observe(0, name, area, {threshold}) != 0.;
    }

    bool settingBool(std::string_view name) const { return observe(1, name, "") != 0.; }

    double now() const { return value(Op::Now); }
    bool flag(double f) const { return truth(Op::HostFlag, {f}); }
    void setFlag(double f, bool v) const { action(Op::SetHostFlag, {f, v ? 1. : 0.}); }
    double state(double f) const { return value(Op::State, {f}); }
    void setState(double f, double v) const { action(Op::SetState, {f, v}); }
    void click(bool right, double interval) const { action(Op::Click, {right ? 1. : 0., interval}); }

    void sleep(double seconds, bool checkCombat) const {
        const bool previous = flag(field::kSkipCombat);
        setFlag(field::kSkipCombat, previous || !checkCombat);
        try {
            action(Op::Sleep, {cppMaxZero(seconds)});
        } catch (...) {
            try {
                setFlag(field::kSkipCombat, previous);
            } catch (...) {
            }
            throw;
        }
        setFlag(field::kSkipCombat, previous);
    }

    double elapsed(double start) const { return value(Op::Elapsed, {start, 0.}); }
    bool skillAvailable(double s) const { return truth(Op::SkillAvailable, {s}); }

    std::array<double, 3> virtualAction(std::initializer_list<double> args) const {
        return call(Op::Virtual, args);
    }

    void sendSkill(double s, double after) const { action(Op::Send, {s, after, -1., 0.01}); }

    void record(double s) const {
        const int32_t is = static_cast<int32_t>(s);
        double f = -1.;
        if (is == 0) f = st::kLastResonance;
        else if (is == 1) f = st::kLastEcho;
        else if (is == 2) f = st::kLastLiberation;
        else return;
        setState(f, now());
    }

    template <class Cond, class Post, class Pre>
    bool waitWith(Cond &&condition, double timeout, double settle, Post &&post, Pre &&pre) const {
        if (timeout < 0. || !std::isfinite(timeout) || !std::isfinite(settle) || settle < 0.) {
            throw RotError{kInvalidWait};
        }
        const double deadline = now() + (timeout == 0. ? 10. : timeout);
        double settled = -1.;
        for (;;) {
            pre();
            action(Op::NextFrame);
            if (condition()) {
                if (settle == 0. || (settled >= 0. && now() - settled > settle)) return true;
                if (settled < 0.) settled = now();
                continue;
            }
            settled = -1.;
            post();
            if (now() > deadline) return false;
        }
    }

    bool wait(double timeout, double settle) const {
        return waitWith([this]() { return truth(Op::Condition); }, timeout, settle,
                        [this]() { action(Op::Post); }, [this]() { action(Op::Pre); });
    }

    bool waitForTeam(double timeout, bool sendClick, bool present) const {
        return waitWith([this, present]() { return truth(Op::InTeam) == present; }, timeout, 0.,
                        [this, sendClick]() {
                            if (sendClick) click(false, 0.1);
                        },
                        []() {});
    }

    double currentCon() const {
        if (state(st::kCon) == 1.) return 1.;
        const double con = value(Op::Concerto);
        setState(st::kCon, con);
        return con;
    }

    bool isConFull() const { return state(st::kCon) == 1. || value(Op::Concerto) == 1.; }

    void normalAttacks(double duration, double interval, double after, bool resonance,
                       bool untilFull) const {
        const double start = now();
        while (now() - start < duration) {
            if (resonance && skillAvailable(skill::kResonance)) {
                virtualAction({virt::kResonance, 0., 0., 1., 0., 0., 1.});
                return;
            }
            if (untilFull && isConFull()) return;
            click(false, -1.);
            sleep(interval, true);
        }
        sleep(after, true);
    }

    void heavyAttack(double duration) const {
        action(Op::CheckCombat);
        action(Op::Mouse, {1.});
        try {
            sleep(duration, true);
        } catch (...) {
            try {
                action(Op::Mouse, {0.});
            } catch (...) {
            }
            throw;
        }
        action(Op::Mouse, {0.});
        sleep(0.01, true);
    }

    template <class Cond> bool heavyForte(Cond &&condition) const {
        if (!condition()) return false;
        action(Op::Mouse, {1.});
        bool res = false;
        try {
            const double deadline = now() + 2.;
            for (;;) {
                action(Op::NextFrame);
                if (!condition()) {
                    res = true;
                    break;
                }
                if (now() > deadline) {
                    res = false;
                    break;
                }
            }
        } catch (...) {
            try {
                action(Op::Mouse, {0.});
            } catch (...) {
            }
            throw;
        }
        action(Op::Mouse, {0.});
        sleep(0.05, true);
        return res;
    }

    double partyField(size_t index, double f) const { return value(Op::PartyField, {double(index), f}); }

    bool allBuffs() const;
    bool needFastPerform() const;
    void switchOther(bool allowAutoCombat) const;
    bool findCharacter() const;
    void outroSource() const;

    std::array<double, 3> resonance(const double *o) const;
    bool echo(const double *o) const;
    bool liberation(const double *o) const;

    std::array<double, 3> run(int32_t methodId, const double *args, size_t argCount) const;
    std::array<double, 3> run(Method m, std::initializer_list<double> args = {}) const {
        return run(static_cast<int32_t>(m), args.begin(), args.size());
    }

    // Submodule methods
    void basicPerform(int32_t kind) const;
    void lilyPerform() const;
    bool lilyLiberationReady() const;
    void additionalPerform(int32_t kind) const;
    void suomingUpdateRole() const;

    void extendedPerform(int32_t kind) const;
    double extendedPriority(const double *args) const;
    void extendedSwitchNext(const double *args) const;
    bool keeperDodge() const;
    bool extendedFlying() const { return virtualAction({virt::kFlying})[0] != 0.; }
    void extendedSet(size_t index, double v) const { action(Op::SetLocalAt, {double(index), v}); }

    void formsPerform(int32_t kind) const;
    double formsPriority(const double *a) const;
    double formsLifecycle(const double *a) const;
    std::array<double, 3> carlottaResonance(const double *a) const;
    bool carlottaLiberation(const double *a) const;

    void spectroPerform(int32_t kind) const;
    double spectroPriority(const double *a) const;
    double spectroLifecycle(const double *a) const;

    void gaugePerform(int32_t kind) const;
    double gaugePriority(const double *args) const;
    double gaugeLifecycle(const double *args) const;
    void gaugeSend(const double *args) const;

    void statefulPerform(int32_t kind) const;
    double statefulPriority(const double *args) const;
    void statefulInitialize(int32_t kind) const;
    void deniaPhase(int32_t phase) const;
    void deniaReset() const;
    double statefulLifecycle(const double *args) const;

    void advancedPerform(int32_t kind) const;
    double advancedPriority(const double *args) const;
    double advancedLifecycle(const double *args) const;

private:
    const RotationHost &host_;

    bool lilyHeavyChannel() const;
    bool lilyBuild(bool hasConcerto, double target) const;
    bool lilyHeavy() const;
    bool suomingDps() const { return truth(Op::SuomingDps); }
    void suomingWait(bool forte, double timeout, bool poke) const;
    void suomingHoldForte() const;
    void changliPerform() const;
    void roverPerform() const;
    void cartPerform() const;
    void carlottaPerform() const;
    void carlottaDecide() const;
    bool carlottaPartnerReady() const;
    void cartCombatEnd() const;
    void roverRole() const;
    void camellyaPerform() const;
    void phoebePerform() const;
    void zaniPerform() const;
    bool phoebeLibNow() const;
    double zaniCrisisLeft() const;
    double zaniNightfallLeft() const;
    double zaniTimeLeft() const;
    bool zaniPartnerReady() const;
    void ciacconaPerform() const;
    void hiyukiStandard() const;
    bool hiyukiPerformLib() const;
    bool hiyukiHoldLib() const;
    void morePerform(int32_t kind) const;
    double suisuiPriority(const double *args) const;
    void moreLifecycle(const double *args) const;
    void othersPerform(int32_t kind) const;
    double othersPriority(const double *args) const;
    double othersLifecycle(const double *args) const;
    void othersLastPerform(int32_t kind) const;
};

} // namespace okww::rust::cpp_rot
