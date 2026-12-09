#include "rotation_cpp_common.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace okww::rust::cpp_rot {

using namespace std::string_view_literals;

namespace {
template <class Cond>
bool waitObservation(const RotationRunner &r, Cond &&cond, double timeout) {
    if (timeout < 0. || !std::isfinite(timeout)) throw RotError{kInvalidWait};
    const double deadline = r.now() + (timeout == 0. ? 10. : timeout);
    for (;;) {
        r.action(Op::NextFrame);
        if (cond()) return true;
        if (r.now() > deadline) return false;
    }
}
} // namespace

// stateful.rs + stateful/more.rs + stateful/others.rs
void RotationRunner::deniaPhase(int32_t phase) const {
    action(Op::SetLocalAt, {1., (phase == 1) ? 1. : 0.});
    if (phase == 2) action(Op::SetLocalAt, {0., now()});
}

void RotationRunner::deniaReset() const {
    run(Method::ResetState);
    action(Op::SetLocalAt, {0., -1.});
    action(Op::SetLocalAt, {1., 0.});
}

void RotationRunner::statefulInitialize(int32_t kind) const {
    if (kind == 6) {
        setState(19., 0.);
        return;
    }
    bool enabled = false;
    if (kind == 2) enabled = settingBool("Chisa DPS");
    else if (kind == 3) enabled = settingBool("Iuno C6");
    else throw RotError{kInvalidAction};
    if (enabled) {
        setState(st::kRole, 0.);
        setState(18., 14.);
        setState(19., 1.);
    }
}

double RotationRunner::statefulPriority(const double *args) const {
    auto stLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    const int32_t k = static_cast<int32_t>(args[0]);
    if (k == 0) {
        if (args[1] != 0.) {
            if (args[2] != 0. && args[3] != 0. && !truth(Op::HasBuff)) return 200.;
            return 1.;
        }
        if (truth(Op::HasBuff)) return 100.;
        return truth(Op::HealerLocked) ? 0. : 200.;
    }
    if (k == 1) return (elapsed(state(st::kLastPerform)) < 8.) ? 0. : 200.;
    if (k == 5) return suisuiPriority(args);
    if (k == 10 || k == 11 || k == 12 || k == 14) return othersPriority(args);
    (void)stLocal;
    throw RotError{kInvalidAction};
}

double RotationRunner::statefulLifecycle(const double *args) const {
    if (args[0] >= 7.) return othersLifecycle(args);
    moreLifecycle(args);
    return 0.;
}

void RotationRunner::statefulPerform(int32_t kind) const {
    auto stLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto stSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto stRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto stLib = [this](double w) {
        return virtualAction({virt::kLiberation, -1., 0., w, 0., 1.})[0] != 0.;
    };
    auto stEcho = [this](double to) { virtualAction({virt::kEcho, 0., 0., to}); };
    auto stNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto stSw = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto stFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto stDown = [this]() { run(Method::WaitDown, {1.}); };
    auto stCycle = [this]() { setState(st::kCycleStart, now()); };
    auto stCycleEnd = [this]() { run(Method::CycleSleep, {0.1}); };
    auto stForteFull = [this]() { return virtualAction({virt::kForte})[0] != 0.; };

    auto chisaForte = [&]() -> bool {
        if (stFlying()) stDown();
        action(Op::TapSkill, {skill::kResonance, 0., -1., 1.2});
        if (stForteFull()) return false;
        heavyAttack(3.5);
        return true;
    };

    switch (kind) {
    case 0: {
        if (state(st::kIntro) != 0.) stNorm(2.);
        else if (stLocal(1) != 0.) stNorm(1.3);
        const double duration = (stLocal(1) != 0.) ? 4.4 : 1.2;
        const double start = now();
        while (elapsed(start) < duration) {
            stCycle();
            if (elapsed(stLocal(0)) < 10. && isConFull()) {
                stSw();
                return;
            }
            if (stRes(true, 0.)) {
            } else if (skillAvailable(skill::kLiberation)) {
                const bool second = feature("denia_end_lib", 0.8);
                if (stLib(0.)) {
                    if (second) {
                        stSet(0, now());
                        stSet(1, 0.);
                        stEcho(0.);
                    } else {
                        stSet(1, 1.);
                        stNorm(1.9);
                    }
                    stSw();
                    return;
                }
            } else {
                click(false, -1.);
            }
            stCycleEnd();
        }
        stSw();
        break;
    }
    case 1:
        if (stLocal(0) == 1.) {
            {
                const double start = now();
                while (now() - start < 1.2) {
                    stCycle();
                    if (stFlying()) {
                        stDown();
                        break;
                    }
                    click(false, -1.);
                    stCycleEnd();
                }
            }
            if (stFlying()) stDown();
            action(Op::CheckCombat);
            if (!stRes(true, 0.5)) {
                stEcho(0.);
                stLib(0.1);
                stSet(0, 1.);
                stSw();
                return;
            }
            sleep(0.2, true);
            if (stFlying()) stDown();
            action(Op::CheckCombat);
            {
                const double start = now();
                while (now() - start < 1.) {
                    stCycle();
                    if (stFlying()) {
                        stDown();
                        break;
                    }
                    click(false, -1.);
                    stCycleEnd();
                }
            }
            stSet(0, 2.);
            stSw();
        } else {
            action(Op::CheckCombat);
            action(Op::Tap, {3., 0.01, -1., 0.01});
            sleep(0.05, true);
            action(Op::CheckCombat);
            if (stFlying()) {
                click(false, -1.);
                sleep(0.05, true);
            } else {
                stDown();
            }
            action(Op::CheckCombat);
            for (int i = 0; i < 3; ++i) {
                action(Op::CheckCombat);
                action(Op::Mouse, {1.});
                bool interrupted = false;
                try {
                    const double hs = now();
                    while (now() - hs < 2.5) {
                        if (stFlying()) {
                            interrupted = true;
                            break;
                        }
                        sleep(0.1, true);
                    }
                } catch (...) {
                    try {
                        action(Op::Mouse, {0.});
                    } catch (...) {
                    }
                    throw;
                }
                action(Op::Mouse, {0.});
                sleep(0.01, true);
                if (!interrupted) break;
                stDown();
            }
            stEcho(0.);
            stLib(0.1);
            stSet(0, 1.);
            stSw();
        }
        break;
    case 2:
        if (!settingBool("Chisa DPS")) {
            const bool longAct = (state(st::kIntro) != 0. && !truth(Op::HasBuff));
            if (state(st::kIntro) != 0.) stNorm(2.);
            if (stFlying() && !skillAvailable(skill::kLiberation) &&
                !skillAvailable(skill::kResonance)) {
                stDown();
            }
            stEcho(0.);
            const double start = now();
            const double dur = longAct ? 10. : 1.2;
            while (elapsed(start) < dur) {
                stCycle();
                if (isConFull()) {
                    stSw();
                    return;
                }
                if (skillAvailable(skill::kLiberation)) {
                    stLib(0.);
                } else if (stForteFull()) {
                    if (chisaForte()) break;
                } else if (!stRes(true, 0.)) {
                    click(false, -1.);
                }
                stCycleEnd();
            }
            stSw();
            return;
        }
        {
            double timeout = 2.5;
            setState(19., 1.);
            if (state(st::kIntro) != 0.) {
                stNorm(0.8);
                timeout = 2.3;
            }
            if (stFlying() && !skillAvailable(skill::kLiberation) &&
                !skillAvailable(skill::kResonance)) {
                stDown();
            }
            stEcho(1.);
            double start = now();
        double lastNormalResAt = -1.;
            const double deadline = start + 30.;
            bool underLib = false;
            while (now() - start < timeout) {
                if (now() >= deadline) {
                    action(Op::Interrupted, {7.});
                    throw RotError{kHostError};
                }
                if (now() - start < 0.5 && stLib(0.1)) {
                    start = now();
                    underLib = true;
                    timeout = 10.;
                    sleep(0.2, true);
                }
                if (now() - start < 0.5 && !stForteFull() && stRes(true, 0.)) {
                    start = now();
                    if (timeout != 10.) timeout = 1.7;
                }
                if ((underLib || settingBool("Chisa DPS")) && stForteFull() && chisaForte()) {
                    setState(19., 0.);
                    stSw();
                    return;
                }
                click(false, -1.);
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
            stSw();
        }
        break;
    case 3: {
        stDown();
        double timeout = (state(st::kIntro) != 0.) ? 5.5 : 1.5;
        double start = now();
        double lastNormalResAt = -1.;
        const double deadline = start + 30.;
        bool lastWasClick = true;
        stEcho(1.);
        bool c6Performed = false, jumped = false;
        while (elapsed(start) < timeout) {
            if (now() >= deadline) {
                action(Op::Interrupted, {8.});
                throw RotError{kHostError};
            }
            const double cycle = now();
            bool heavy = false;
            while (elapsed(stLocal(0)) > 20. && feature("iuno_heavy", 0.6, "box_extra_action")) {
                if (now() >= deadline) {
                    action(Op::Interrupted, {9.});
                    throw RotError{kHostError};
                }
                sleep(0.05, true);
                heavyAttack(0.6);
                sleep(0.05, true);
                heavy = true;
            }
            if (heavy) {
                stSet(0, now());
                if (!c6Performed && settingBool("Iuno C6")) {
                    c6Performed = true;
                    start = now();
                    timeout = 5.;
                } else {
                    stSw();
                    return;
                }
            }
            if (!jumped && feature("iuno_jump", 0.6, "box_extra_action")) {
                while (feature("iuno_jump", 0.6, "box_extra_action")) {
                    if (now() >= deadline) {
                        action(Op::Interrupted, {10.});
                        throw RotError{kHostError};
                    }
                    action(Op::Tap, {3., 0.1, -1., 0.01});
                }
                timeout += 3.;
                jumped = true;
                if (state(st::kIntro) != 0.) continue;
                stSw();
                return;
            }
            if (elapsed(state(st::kLastLiberation)) > 20. && stLib(0.)) {
                start = now();
                timeout = 3.;
            }
            if (lastWasClick) {
                lastWasClick = false;
                sendSkill(skill::kResonance, 0.);
            } else {
                lastWasClick = true;
                click(false, -1.);
            }
            sleep(0.1 - (now() - cycle), true);
        }
        stSw();
        break;
    }
    case 4:
    case 5:
    case 6: morePerform(kind); break;
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14: othersPerform(kind); break;
    default: throw RotError{kInvalidAction};
    }
}

void RotationRunner::morePerform(int32_t kind) const {
    auto stLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto stSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto stRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto stLib = [this](double w) {
        return virtualAction({virt::kLiberation, -1., 0., w, 0., 1.})[0] != 0.;
    };
    auto stEcho = [this](double to) { virtualAction({virt::kEcho, 0., 0., to}); };
    auto stNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto stSw = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };

    switch (kind) {
    case 4: {
        stSet(0, 0.);
        const double start = now();
        const double duration = (state(st::kIntro) != 0.) ? 12. : 6.;
        auto hsinHeavyReady = [this]() {
            return feature("hsin_h1", 0.7) || feature("hsin_h2", 0.7);
        };
        while (elapsed(start) < duration) {
            setState(st::kCycleStart, now());
            if (skillAvailable(skill::kResonance) &&
                virtualAction({virt::kResonance, 0., 0., 1., 0.5, 0., 1.})[0] != 0.) {
            } else {
                const bool second = feature("hsin_lib2", 0.7);
                if ((second || feature("hsin_lib1", 0.7)) &&
                    skillAvailable(skill::kLiberation) && stLib(0.)) {
                    if (second) {
                        stSet(0, 1.);
                        break;
                    }
                } else if (hsinHeavyReady() && (duration - elapsed(start)) > 0.) {
                    const double rem = duration - elapsed(start);
                    action(Op::CheckCombat);
                    action(Op::Mouse, {1.});
                    try {
                        waitObservation(*this, [&]() { return !hsinHeavyReady(); },
                                        std::min(1.2, rem));
                    } catch (...) {
                        try {
                            action(Op::Mouse, {0.});
                        } catch (...) {
                        }
                        throw;
                    }
                    action(Op::Mouse, {0.});
                    sleep(0.01, true);
                } else if (virtualAction({virt::kEcho, 0., 0., 0.})[0] == 0.) {
                    click(false, -1.);
                }
            }
            run(Method::CycleSleep, {0.1});
        }
        stSw();
        break;
    }
    case 5: {
        if (stLocal(1) == 0.) stSet(1, state(st::kIntro));
        const double start = now();
        if (stLocal(1) != 0.) {
            if (state(st::kIntro) != 0.) heavyAttack(1.5);
            stRes(true, 0.);
            stSet(1, 0.);
        }
        bool ready = false;
        while (elapsed(start) < 26.) {
            if (feature("suisui_forte3", 0.75)) {
                ready = true;
                break;
            }
            if (feature("suisui_forte2", 0.75) || feature("suisui_forte3", 0.75)) {
                for (int i = 0; i < 7; ++i) {
                    if (feature("suisui_forte3", 0.75)) break;
                    click(false, -1.);
                    sleep(0.1, true);
                }
                ready = true;
                break;
            }
            setState(st::kCycleStart, now());
            if (state(st::kIntro) == 0. && feature("suisui_e1", 0.8)) {
                const double es = now();
                while (feature("suisui_e1", 0.8) && elapsed(es) < 2.) {
                    sendSkill(skill::kResonance, 0.);
                    sleep(0.05, true);
                }
                stSw();
                return;
            }
            click(false, -1.);
            run(Method::CycleSleep, {0.1});
        }
        if (ready) {
            bool liberated = false;
            const double fill = now();
            while (elapsed(fill) < 12.) {
                if (!liberated) {
                    liberated = stLib(0.);
                    if (liberated) {
                        action(Op::NextFrame);
                        continue;
                    }
                }
                if (isConFull() && feature("suisui_forte3", 0.75)) break;
                click(false, -1.);
                sleep(0.1, true);
            }
        }
        stSw();
        break;
    }
    case 6: {
        auto reenter = [&]() { return now() - stLocal(0) < 17.; };
        if (reenter()) {
            stRes(true, 0.);
            stNorm(0.5);
        } else {
            stNorm(state(st::kIntro) != 0. ? 1.3 : 1.8);
            waitObservation(*this, [this]() { return skillAvailable(skill::kResonance); }, 2.);
            virtualAction({virt::kResonance, 1.5, 0., 1., 0., 0., 1.});
            virtualAction({virt::kResonance, 1.5, 0., 1., 0., 0., 1.});
            if (state(st::kIntro) == 0.) virtualAction({virt::kResonance, 1., 0., 1., 0., 0., 1.});
            sendSkill(skill::kResonance, 0.);
            const double fs = now();
            while (!truth(Op::Forte, {0.}) && now() - fs < 4.) {
                click(false, -1.);
                sleep(0.1, true);
                action(Op::NextFrame);
            }
            if (truth(Op::Forte, {0.})) heavyAttack(1.5);
            stEcho(1.);
            const double entry = now();
            while (now() - entry < 0.8) {
                sendSkill(skill::kLiberation, 0.);
                sleep(0.1, false);
            }
            record(skill::kLiberation);
            const double hs = now();
            double last = hs;
            while (now() - hs < 5.2) {
                click(false, 0.08);
                const double tNow = now();
                if (tNow - last > 0.9) {
                    sendSkill(skill::kLiberation, 0.);
                    last = tNow;
                }
                sleep(0.01, false);
            }
            stSet(0, now());
        }
        if (reenter()) {
            const double start = now();
            while (!isConFull() && now() - start < 2.2) {
                stNorm(1.);
                sleep(0.1, true);
            }
        }
        stSw();
        break;
    }
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::suisuiPriority(const double *args) const {
    const double since = elapsed(value(Op::LocalAt, {0.}));
    if (since > 40.) return 400.;
    if (since < 16.) return 0.;
    bool main = false;
    const size_t size = static_cast<size_t>(value(Op::LoadParty));
    for (size_t i = 0; i < size; ++i) {
        if (partyField(i, 0.) != 0. && partyField(i, 1.) == 0. && partyField(i, 2.) == 0.) {
            main = true;
        }
    }
    if (main && args[2] != 0. && args[3] != 0. && args[1] != 0.) return 400.;
    return truth(Op::HealerLocked) ? 0. : 200.;
}

void RotationRunner::moreLifecycle(const double *args) const {
    if (args[0] != 5.) throw RotError{kInvalidAction};
    switch (static_cast<int32_t>(args[1])) {
    case 0:
        run(Method::ResetState);
        action(Op::SetLocalAt, {0., -1.});
        action(Op::SetLocalAt, {1., 0.});
        break;
    case 1:
        action(Op::BaseSwitchOut, {args[2]});
        if (args[2] != 0.) action(Op::SetLocalAt, {0., now()});
        break;
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::othersPriority(const double *args) const {
    switch (static_cast<int32_t>(args[0])) {
    case 10:
        if (args[1] != 0. && args[2] != 0. && args[3] != 0.) return 400.;
        break;
    case 11:
        if (elapsed(state(st::kLastLiberation)) > 14. && args[1] != 0. && args[2] != 0. &&
            args[3] != 0.) {
            return 400.;
        }
        if (elapsed(state(st::kLastLiberation)) < 24.) return 0.;
        break;
    case 12: {
        const uint32_t names = static_cast<uint32_t>(args[3]);
        if (args[1] != 0. && args[2] != 0. && (names & 1u) != 0) return 400.;
        if (args[1] != 0. && args[2] != 0. && observe(6, "Linnai", "") != 0. &&
            (names & 2u) == 0) {
            return 400.;
        }
        break;
    }
    case 14:
        if (now() - value(Op::LocalAt, {0.}) > 24. && args[1] != 0.) return 400.;
        break;
    default: throw RotError{kInvalidAction};
    }
    return truth(Op::HealerLocked) ? 0. : 200.;
}

double RotationRunner::othersLifecycle(const double *args) const {
    auto stLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    const int32_t k0 = static_cast<int32_t>(args[0]);
    const int32_t k1 = static_cast<int32_t>(args[1]);
    if (k0 == 10 && k1 == 2) {
        if (!truth(Op::Forte, {0.}) && virtualAction({virt::kForte})[0] != 0.) {
            return !truth(Op::HasCd, {skill::kResonance, -1.}) ? 1. : 0.;
        }
        return run(Method::Available, {skill::kResonance, 0., 1.})[0];
    }
    if (k0 == 11 && k1 == 2) {
        if (stLocal(0) != 0.) {
            return !(virtualAction({virt::kFlying})[0] != 0. ||
                     truth(Op::HasCd, {skill::kResonance, -1.}))
                       ? 1.
                       : 0.;
        }
        return run(Method::Available, {skill::kResonance, 0., 1.})[0];
    }
    if (k0 == 10 && k1 == 3) {
        return observe(3, "", "", {5120., 2880., 3034., 2640., 56., 60., 250., 246., 244., 1.}) >
                       0.06
                   ? 1.
                   : 0.;
    }
    if (k0 == 13 && k1 == 3) {
        return observe(3, "", "", {5120., 2880., 3032., 2654., 44., 46., 250., 246., 244., 1.}) >
                       0.1
                   ? 1.
                   : 0.;
    }
    if (k0 == 11 && k1 == 4) return elapsed(state(st::kLastLiberation)) < 2. ? 1. : 0.;
    if (k0 == 10 && k1 == 5) {
        const int64_t size = static_cast<int64_t>(value(Op::LoadParty));
        if (size != 0) {
            action(Op::TapSlot, {double((static_cast<int64_t>(state(st::kIndex)) + 1) % size)});
        }
        return 0.;
    }
    if ((k0 == 8 || k0 == 12) && k1 == 5) {
        switchOther(false);
        return 0.;
    }
    throw RotError{kInvalidAction};
}

void RotationRunner::othersPerform(int32_t kind) const {
    auto stLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto stSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto stRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto stLib = [this](double w) {
        return virtualAction({virt::kLiberation, -1., 0., w, 0., 1.})[0] != 0.;
    };
    auto stEcho = [this](double to) { virtualAction({virt::kEcho, 0., 0., to}); };
    auto stEchoRes = [this]() { return virtualAction({virt::kEcho, 0., 0., 1.})[0] != 0.; };
    auto stNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto stSw = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto stFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto stDown = [this]() { run(Method::WaitDown, {1.}); };
    auto stCycle = [this]() { setState(st::kCycleStart, now()); };
    auto stCycleEnd = [this]() { run(Method::CycleSleep, {0.1}); };
    auto stForteFull = [this]() { return virtualAction({virt::kForte})[0] != 0.; };
    auto sfLong = [this](int32_t v) { return run(Method::LongAction, {double(v)})[0] != 0.; };
    auto sfRight = [this](double d) { run(Method::RightClicks, {d, 0.1, 0.}); };
    auto sfHeavyForte = [this]() { return run(Method::HeavyForteKind, {0.})[0] != 0.; };
    auto sfDodge = [this]() { action(Op::KeeperDodgeQuery); };
    auto sfBreak = [this]() { return truth(Op::BreakF, {0.}); };
    auto sfHeldWait = [&](bool mouse, double to, auto &&cond) -> bool {
        const Op op = mouse ? Op::Mouse : Op::Key;
        action(op, {1.});
        bool ok = false;
        try {
            ok = waitWith(cond, to, 0., []() {}, []() {});
        } catch (...) {
            try {
                action(op, {0.});
            } catch (...) {
            }
            throw;
        }
        action(op, {0.});
        sleep(0.01, true);
        return ok;
    };

    switch (kind) {
    case 7: {
        auto qxEnhanced = [&]() {
            return feature("qingxiao_e", 0.7) &&
                   virtualAction({virt::kResonance, 0., 1., 1., 0.5, 1.5, 1.})[0] != 0.;
        };
        auto qxHeavyKind = [this]() -> int32_t {
            if (feature("qingxiao_h1", 0.7)) return 1;
            if (feature("qingxiao_h2", 0.7)) return 2;
            return 0;
        };
        auto qxHeavy = [&]() -> int32_t {
            const int32_t hk = qxHeavyKind();
            if (hk == 0) return 0;
            const double start = now();
            bool confirmed = false;
            action(Op::Mouse, {1.});
            try {
                while (elapsed(start) < 2.) {
                    if (qxHeavyKind() != 0) {
                        action(Op::NextFrame);
                    } else {
                        sleep(0.25, true);
                        action(Op::NextFrame);
                        if (qxHeavyKind() == 0) {
                            confirmed = true;
                            break;
                        }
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
            sleep(0.01, true);
            return confirmed ? hk : 0;
        };
        if (!(allBuffs() && state(st::kIntro) != 0.)) {
            qxEnhanced();
            stSw();
            return;
        }
        const double start = now();
        bool broke = false;
        while (elapsed(start) < 18.) {
            stCycle();
            const int32_t hk = qxHeavy();
            if (hk != 0) {
                sfBreak();
                if (hk == 2) {
                    if (!skillAvailable(skill::kLiberation)) {
                        waitWith([this]() { return skillAvailable(skill::kLiberation); }, 1.5, 0.,
                                 []() {}, []() {});
                    }
                    stLib(0.1);
                    broke = true;
                    break;
                }
            } else if (!qxEnhanced()) {
                click(false, -1.);
            }
            stCycleEnd();
        }
        if (!broke) qxHeavy();
        if (broke) waitForTeam(1., false, true);
        stSw();
        break;
    }
    case 8: {
        auto aeHeavy = [&]() {
            return sfLong(1) && sfHeldWait(true, 1.2, [&]() { return !sfLong(1); });
        };
        auto aeLib = [&]() {
            const bool second = feature("aemeath_lib2", 0.7);
            const bool cast = stLib(0.);
            if (cast && second) stSet(1, 1.);
            return cast;
        };
        auto aePending = [&]() {
            return (state(st::kIntro) != 0. && stLocal(0) == 0.) ||
                   (stLocal(2) != 0. && stLocal(1) == 0.);
        };
        stSet(0, 0.);
        stSet(1, 0.);
        stSet(2, (allBuffs() && state(st::kIntro) != 0.) ? 1. : 0.);
        const double deadline = now() + 60.;
        if (stLocal(2) == 0.) {
            while (sfLong(1)) {
                if (now() >= deadline) {
                    action(Op::Interrupted, {11.});
                    throw RotError{kHostError};
                }
                if (aeHeavy()) sleep(0.3, true);
            }
            stSw();
            return;
        }
        if (state(st::kIntro) != 0.) stNorm(2.1);
        double start = now();
        double lastNormalResAt = -1.;
        while (elapsed(start) < 12.) {
            if (now() >= deadline) {
                action(Op::Interrupted, {12.});
                throw RotError{kHostError};
            }
            stCycle();
            if (aeHeavy()) {
                start = now();
                if (!sfBreak()) sleep(0.1, true);
                action(Op::CheckCombat);
                continue;
            }
            bool acted = false;
            if (aeLib()) {
                if (stLocal(1) != 0.) break;
                acted = true;
            } else if (feature("aemeath_e1", 0.7) || feature("aemeath_e2", 0.7)) {
                if (virtualAction({virt::kResonance, 0., 1., 1., 0.5, 1.5, 1.})[0] != 0.) {
                    stSet(0, 1.);
                    stEcho(0.);
                    action(Op::NextFrame);
                }
                aeLib();
                if (stLocal(1) != 0.) break;
                acted = true;
            } else {
                if (lastNormalResAt < 0. || now() - lastNormalResAt >= 1.0) {
                    stRes(true, 0.);
                    lastNormalResAt = now();
                }
                click(false, -1.);
                sleep(0.05, true);
            }
            if (acted) {
                if (sfLong(1)) start = now();
                else if (!aePending()) break;
            }
            stCycleEnd();
        }
        stSw();
        break;
    }
    case 9: {
        auto galRes = [this]() {
            return truth(Op::InTeam) &&
                   observe(2, "has_target\0no_target"sv, "box_target_enemy_long", {0.6}) != 0.;
        };
        if (state(st::kIntro) != 0.) {
            action(Op::Mouse, {1.});
            bool held = true;
            bool ret = false;
            try {
                sleep(1., true);
                if (needFastPerform()) {
                    held = false;
                    action(Op::Mouse, {0.});
                    stSw();
                    ret = true;
                } else {
                    sleep(0.44, true);
                    held = false;
                    action(Op::Mouse, {0.});
                    sfRight(0.6);
                }
            } catch (...) {
                if (held) {
                    try {
                        action(Op::Mouse, {0.});
                    } catch (...) {
                    }
                }
                throw;
            }
            if (ret) return;
        } else if (stFlying()) {
            stDown();
        }
        stEcho(0.);
        if (stForteFull() && !needFastPerform()) {
            stRes(true, 0.);
            if (stLib(0.1)) stNorm(1.);
        }
        if (galRes() && !needFastPerform()) {
            stLib(0.1);
            const double start = now();
            while (galRes() && now() - start < 10.) {
                if (stFlying()) sfDodge();
                click(false, -1.);
                sleep(0.1, true);
                action(Op::CheckCombat);
            }
            stSw();
            return;
        }
        stNorm(1.);
        stRes(true, 0.);
        stSw();
        break;
    }
    case 10: {
        bool underOutro = false;
        if (state(st::kIntro) != 0.) {
            stNorm(1.2);
            underOutro = (state(st::kSubIntro) != 0. &&
                          observe(5, "char_roccia\0char_sanhua"sv, "") != 0.);
        }
        stLib(0.1);
        if (truth(Op::Forte, {0.}) || !stForteFull()) {
            stRes(true, 0.);
            if (underOutro && stFlying()) stDown();
            if (!stFlying() && truth(Op::Forte, {0.})) {
                if (sfHeavyForte()) stSet(0, now());
            } else {
                if (!stEchoRes()) stNorm(0.1);
                stSw();
                return;
            }
        }
        double forteDelay = now();
        double count = -0.1;
        bool earlyReturn = false;
        try {
            while (elapsed(stLocal(0)) < 8. && !truth(Op::Forte, {0.})) {
                const double tNow = now();
                if (skillAvailable(skill::kResonance)) {
                    stRes(false, 0.);
                    if (!underOutro) {
                        action(Op::Mouse, {0.});
                        stSw();
                        earlyReturn = true;
                        break;
                    }
                }
                if (!underOutro && needFastPerform() && elapsed(state(st::kLastPerform)) > 1.1) {
                    break;
                }
                if (tNow - forteDelay > count) {
                    action(Op::Mouse, {0.});
                    sleep(0.2, true);
                    action(Op::Mouse, {1.});
                    count += 1.;
                }
                if (stForteFull()) forteDelay = tNow;
                else if (tNow - forteDelay > 0.5) break;
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
        } catch (...) {
            try {
                action(Op::Mouse, {0.});
            } catch (...) {
            }
            throw;
        }
        if (earlyReturn) return;
        action(Op::Mouse, {0.});
        stEcho(1.);
        stSw();
        break;
    }
    default: othersLastPerform(kind); break;
    }
}

void RotationRunner::othersLastPerform(int32_t kind) const {
    auto stLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto stSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto stRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto stLib = [this](double w) {
        return virtualAction({virt::kLiberation, -1., 0., w, 0., 1.})[0] != 0.;
    };
    auto stEcho = [this](double to) { virtualAction({virt::kEcho, 0., 0., to}); };
    auto stEchoRes = [this]() { return virtualAction({virt::kEcho, 0., 0., 1.})[0] != 0.; };
    auto stNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto stSw = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto stFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto stDown = [this]() { run(Method::WaitDown, {1.}); };
    auto stForteFull = [this]() { return virtualAction({virt::kForte})[0] != 0.; };
    auto sfLong = [this](int32_t v) { return run(Method::LongAction, {double(v)})[0] != 0.; };
    auto sfRight = [this](double d) { run(Method::RightClicks, {d, 0.1, 0.}); };
    auto sfHeavyForte = [this]() { return run(Method::HeavyForteKind, {0.})[0] != 0.; };
    auto sfDodge = [this]() { action(Op::KeeperDodgeQuery); };
    auto sfBreak = [this]() { return truth(Op::BreakF, {0.}); };
    auto sfHeldWait = [&](bool mouse, double to, auto &&cond) -> bool {
        const Op op = mouse ? Op::Mouse : Op::Key;
        action(op, {1.});
        bool ok = false;
        try {
            ok = waitWith(cond, to, 0., []() {}, []() {});
        } catch (...) {
            try {
                action(op, {0.});
            } catch (...) {
            }
            throw;
        }
        action(op, {0.});
        sleep(0.01, true);
        return ok;
    };
    auto elbow = [this](bool detect) {
        return detect && run(Method::Available, {skill::kEcho, 1., 1.})[0] == 0.;
    };

    switch (kind) {
    case 11: {
        auto heavyLib = [&]() -> bool {
            if (!sfHeavyForte()) return false;
            waitWith([&]() { return stLib(0.); }, 3., 0., []() {}, []() {});
            return true;
        };
        auto resGone = [this]() {
            waitWith([this]() { return !skillAvailable(skill::kResonance); }, 0.3, 0.,
                     [this]() { click(false, -1.); }, []() {});
        };
        setState(st::kLastLiberation, -1.);
        bool underOutro = false;
        stSet(0, 0.);
        if (state(st::kIntro) != 0.) {
            stSet(1, 0.);
            underOutro = (observe(5, "char_cantarella", "") != 0.);
            stNorm(1.7);
            sfRight(0.1);
        }
        if (stFlying()) stDown();
        if ((skillAvailable(skill::kLiberation) && stLib(0.)) || heavyLib()) {
            stSw();
            return;
        }
        if (skillAvailable(skill::kResonance) || stLocal(1) != 0.) {
            stNorm(0.1);
            stRes(true, 0.);
            stNorm(0.1);
            resGone();
            if (!stEchoRes()) sfRight(0.1);
        }
        stSet(1, 0.);
        const double start = now();
        if (underOutro) stSet(0, 1.);
        while (underOutro ? (elapsed(state(st::kLastPerform)) < 16.) : (now() - start < 4.)) {
            if (skillAvailable(skill::kLiberation) && stLib(0.)) {
                stSw();
                return;
            }
            if (stFlying()) sfDodge();
            if (heavyLib()) {
                stSw();
                return;
            }
            if (skillAvailable(skill::kResonance) && now() - start > 1.) {
                if (underOutro) {
                    stNorm(0.3);
                    if (stRes(true, 0.)) {
                        stNorm(0.1);
                        resGone();
                        if (!stEchoRes()) sfRight(0.1);
                    }
                } else {
                    stSet(1, 1.);
                    break;
                }
            }
            click(false, -1.);
            action(Op::CheckCombat);
            action(Op::NextFrame);
        }
        stSw();
        break;
    }
    case 12: {
        auto mornyeAir = [&]() { return sfLong(2); };
        if (state(st::kIntro) != 0.) stNorm(1.33);
        setState(19., 1.);
        if (!mornyeAir()) {
            if (elapsed(stLocal(0)) < 23.) {
                if (stEchoRes()) {
                    stSw();
                    return;
                }
                if (stRes(true, 0.)) {
                    stSw();
                    return;
                }
                stNorm(0.1);
                stSw();
                return;
            }
            const double gs = now();
            bool dodge = true;
            while (now() - gs < 10. && !mornyeAir()) {
                click(false, -1.);
                stRes(true, 0.);
                action(Op::CheckCombat);
                sleep(0.1, true);
                if (truth(Op::Forte, {0.})) {
                    if (dodge) {
                        click(true, -1.);
                        dodge = false;
                    }
                    heavyAttack(0.6);
                    sleep(0.3, true);
                }
            }
        }
        if (mornyeAir()) {
            const bool detect = skillAvailable(skill::kEcho);
            bool elbowResolved = false;
            const double start = now();
            while (now() - start < 10. && mornyeAir()) {
                const bool elb = elbow(detect);
                if (!elb) {
                    elbowResolved = false;
                } else if (!elbowResolved) {
                    sleep(0.12, true);
                    if (mornyeAir() && elbow(detect)) {
                        click(true, -1.);
                        elbowResolved = true;
                    }
                }
                const bool detectElbow = detect && !elbowResolved;
                stLib(0.1);
                if (mornyeAir() && truth(Op::Forte, {0.}) &&
                    heavyForte([&]() { return truth(Op::Forte, {0.}) && !elbow(detectElbow); })) {
                    if (elbow(detectElbow)) continue;
                    if (!waitWith([this]() { return isConFull(); }, 1.5, 0., []() {}, []() {})) {
                        const double fill = now();
                        while (!isConFull() && now() - fill < 2. && mornyeAir()) {
                            stNorm(0.5);
                            if (elbow(detectElbow)) break;
                        }
                        if (!isConFull()) virtualAction({virt::kEcho, 0.2, 0., 1.});
                    }
                    stSet(0, now());
                    setState(19., 0.);
                    break;
                }
                stRes(true, 0.);
                click(false, -1.);
                sleep(0.01, true);
            }
        }
        stSw();
        break;
    }
    case 13: {
        if (state(st::kIntro) != 0.) stNorm(0.77);
        else stDown();
        double start = now();
        double lastNormalResAt = -1.;
        double timeout = (state(st::kSubIntro) != 0.) ? 15. : 0.5;
        const double deadline = start + 45.;
        auto xigHold = [&]() -> bool {
            const bool mouse = sfLong(1);
            if (!mouse && truth(Op::HasCd, {skill::kResonance, -1.})) {
                click(false, 0.1);
                sleep(0.05, true);
                return false;
            }
            if (!mouse) action(Op::CaptureKey, {skill::kResonance});
            return sfHeldWait(mouse, 1.2,
                              [&]() { return mouse ? !sfLong(1) : !stForteFull(); });
        };
        while (elapsed(start) < timeout) {
            if (now() >= deadline) {
                action(Op::Interrupted, {13.});
                throw RotError{kHostError};
            }
            stEcho(0.);
            if (stFlying()) sfDodge();
            bool xigHandled = false;
            const double xStart = now();
            while (stForteFull() && elapsed(xStart) < 3.) {
                xigHold();
                xigHandled = true;
            }
            if (xigHandled) break;
            if (state(st::kIntro) == 0. && stLib(0.)) {
                sfBreak();
                timeout = 15.;
                start = now();
            } else if (!stRes(false, 2.)) {
                click(false, 0.1);
            }
            sleep(0.05, true);
        }
        stSw();
        break;
    }
    case 14: {
        auto luhesiRes = [this]() {
            return truth(Op::InTeam) &&
                   observe(2, "has_target\0no_target"sv, "target_box_long2", {0.6}) != 0.;
        };
        auto luhesiLib = [&]() -> bool {
            if (observe(4, "box_luhesi_lib", "") > 0. &&
                !truth(Op::HasCd, {skill::kLiberation, -1.}) && stLib(0.)) {
                sfBreak();
                return true;
            }
            return false;
        };
        auto luhesiHeavy = [&](int32_t resCount) -> bool {
            const double start = now();
            bool kicked = false;
            while (feature("luhesi_kick", 0.7) && now() - start < 3.) {
                kicked = true;
                if (resCount < 3) sfBreak();
                click(false, -1.);
                sleep(0.1, true);
            }
            return kicked;
        };
        stNorm(1.1);
        if (state(st::kSubIntro) == 0.) {
            sendSkill(skill::kResonance, 0.1);
            stSw();
            return;
        }
        stSet(0, now());
        if (!stFlying()) {
            waitWith(stFlying, 0.2, 0.,
                     [this]() { action(Op::Tap, {3., 0.01, -1., 0.01}); }, []() {});
        }
        const bool detect = skillAvailable(skill::kEcho);
        const double start = now();
        int32_t resCount = 0;
        bool tryJump = false;
        while (elapsed(start) < 12.) {
            if (elbow(detect)) {
                waitWith([&]() { return !elbow(detect); }, 1.5, 0.,
                         [&]() { sfRight(0.05); }, []() {});
            } else if (luhesiHeavy(resCount) && resCount > 2) {
                luhesiLib();
                stSw();
                return;
            } else if (tryJump && !luhesiRes()) {
                waitWith([&]() { return feature("luhesi_kick", 0.7) || elbow(detect); }, 1., 0.,
                         [this]() { sendSkill(skill::kResonance, 0.); }, []() {});
                if (elbow(detect)) continue;
                tryJump = false;
                if (feature("luhesi_kick", 0.7)) {
                    ++resCount;
                } else {
                    if (resCount == 2) stDown();
                    luhesiLib();
                    stSw();
                    return;
                }
            } else if (luhesiRes()) {
                action(Op::Tap, {3., 0.01, -1., 0.01});
                tryJump = true;
            } else {
                click(false, -1.);
            }
            sleep(0.01, true);
        }
        stSw();
        break;
    }
    default: throw RotError{kInvalidAction};
    }
}

void RotationRunner::advancedPerform(int32_t kind) const {
    auto aLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto aSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto aRes = [this](bool c) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., 0., 1.})[0] != 0.;
    };
    auto aLib = [this](bool c, double w) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., w, 0., 1.})[0] != 0.;
    };
    auto aEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto aNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto aSw = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto aFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto aDown = [this]() { run(Method::WaitDown, {1.}); };
    auto aForte = [this]() { return virtualAction({virt::kForte})[0] != 0.; };
    auto aCycle = [this]() { setState(st::kCycleStart, now()); };
    auto aCycleEnd = [this]() { run(Method::CycleSleep, {0.1}); };
    auto aBreak = [this]() { return truth(Op::BreakF, {0.}); };
    auto aDodge = [this]() { action(Op::KeeperDodgeQuery); };

    switch (kind) {
    case 0: {
        auto majestyReady = [this]() {
            return value(Op::Highlighted, {skill::kLiberation}) > 0. && feature("Augusta_lib2", 0.5);
        };
        auto prowessReady = [this]() { return feature("target_enemy_long_inner", 0.8); };
        auto prowess = [&]() -> bool {
            if (!heavyForte(prowessReady)) return false;
            aNorm(0.3);
            return true;
        };
        auto majesty = [&]() -> bool {
            action(Op::CaptureKey, {skill::kLiberation});
            action(Op::Key, {1.});
            bool held = true;
            setFlag(field::kInLiberation, true);
            try {
                waitForTeam(0.6, false, false);
                const double start = now();
                held = false;
                action(Op::Key, {0.});
                if (truth(Op::InTeam)) {
                    setFlag(field::kInLiberation, false);
                    return false;
                }
                waitWith([this]() { return truth(Op::InTeam); }, 10., 0.,
                         [this]() { click(false, -1.); }, []() {});
                const double duration = now() - start;
                const double freezeNow = now();
                action(Op::FreezeAdd, {freezeNow, start, duration});
                return true;
            } catch (...) {
                try {
                    setFlag(field::kInLiberation, false);
                } catch (...) {
                }
                if (held) {
                    try {
                        action(Op::Key, {0.});
                    } catch (...) {
                    }
                }
                throw;
            }
        };
        double timeout = 3.;
        if (state(st::kIntro) != 0.) {
            aNorm(1.13);
            if (state(st::kSubIntro) != 0. && observe(5, "char_iuno", "") != 0.) timeout = 14.;
        }
        if (aFlying()) aDown();
        const double start = now();
        while (now() - start < timeout + 3.) {
            aCycle();
            if (majestyReady() && majesty()) {
                sendSkill(skill::kEcho, 0.);
                aSw();
                return;
            }
            if (aFlying()) aDodge();
            if (prowessReady() && prowess() && now() - start > timeout) {
                aSw();
                return;
            }
            if (skillAvailable(skill::kResonance)) {
                const double before = now();
                aRes(true);
                if (now() - before < 1.4) {
                    if (aFlying()) continue;
                    if (waitWith(prowessReady, 1., 0., []() {}, []() {}) && prowess() &&
                        now() - start > timeout && !aFlying()) {
                        aSw();
                        return;
                    }
                } else if (majestyReady()) {
                    aDown();
                    if (majesty()) sendSkill(skill::kEcho, 0.);
                    aSw();
                    return;
                }
            }
            if (skillAvailable(skill::kLiberation) &&
                waitWith([this]() { return !skillAvailable(skill::kLiberation); }, 2., 0.,
                         [this]() { sendSkill(skill::kLiberation, 0.); }, []() {})) {
                record(skill::kLiberation);
                if (timeout < 14.) {
                    aSw();
                    return;
                }
            }
            click(false, -1.);
            aCycleEnd();
        }
        sendSkill(skill::kEcho, 0.);
        aSw();
        break;
    }
    case 1: {
        auto linRes = [this]() -> bool {
            if (!truth(Op::InTeam)) return false;
            action(Op::CaptureTarget);
            const std::string_view noTarget =
                (observe(7, "has_target_169", "") != 0.) ? "no_target_169"sv : "no_target"sv;
            return observe(8, noTarget, "target_box_long2", {0.6}) != 0. ||
                   observe(8, noTarget, "box_target_enemy_long", {0.6}) != 0. ||
                   feature("target_box_short", 0.6);
        };
        auto linKickWait = [&]() {
            sleep(0.3, true);
            aDown();
        };
        auto linUnderIntro = [&]() {
            if (!linRes() &&
                !waitWith(linRes,
                          (state(st::kIntro) != 0. && observe(5, "char_aemeath", "") != 0.) ? 1.6
                                                                                            : 1.,
                          0., [this]() { click(false, 0.1); }, []() {})) {
                return;
            }
            waitWith([this]() {
                return observe(3, "", "",
                               {5120., 2880., 2846., 2602., 43., 88., 250., 246., 244., 1.}) > 0.06 ||
                       isConFull();
            },
                     1., 0., [this]() { click(false, -1.); }, []() {});
            if (waitWith([&]() { return !aForte(); }, 3., 0.,
                         [this]() { action(Op::Tap, {3., 0.01, -1., 0.01}); }, []() {}) &&
                waitWith([&]() { return aRes(true); }, 2., 0.,
                         [this]() { click(false, -1.); }, []() {})) {
                linKickWait();
                bool second = false;
                waitWith([&]() {
                    if (isConFull()) return true;
                    second = aRes(true);
                    return second;
                },
                         3., 0., [this]() { click(false, -1.); }, []() {});
                if (second) linKickWait();
            }
            if (!isConFull() && aLib(false, 0.1)) {
                waitWith([this]() { return isConFull(); }, 1.2, 0.,
                         [this]() { click(false, 0.1); }, []() {});
            }
        };
        if (state(st::kIntro) != 0. && linRes()) {
            aNorm(1.33);
        } else {
            aNorm(1.);
            aEcho(0.);
            if (!isConFull()) aLib(false, 0.1);
            if (!truth(Op::Forte, {0.})) aRes(true);
            waitWith([this]() { return truth(Op::Forte, {0.}); }, 2., 0.,
                     [this]() { click(false, -1.); }, []() {});
            action(Op::Mouse, {1.});
            bool success = false;
            try {
                success = waitWith([this]() { return !truth(Op::Forte, {0.}); }, 5., 0., []() {},
                                   []() {});
            } catch (...) {
                try {
                    action(Op::Mouse, {0.});
                } catch (...) {
                }
                throw;
            }
            action(Op::Mouse, {0.});
            if (success) {
                sleep(0.4, true);
                linUnderIntro();
            }
        }
        if (skillAvailable(skill::kLiberation) ||
            !truth(Op::HasCd, {skill::kLiberation, -1.})) {
            aLib(false, 0.6);
        }
        aSw();
        break;
    }
    case 2:
        if (aLocal(0) != 0.) {
            aSet(0, 0.);
            const double start = now();
            double animation = 0.;
            bool lastRes = true;
            setFlag(field::kInLiberation, true);
            try {
                while (now() - start <= 6.) {
                    if (truth(Op::InTeam)) {
                        if (lastRes) {
                            click(false, 0.1);
                            lastRes = false;
                        } else {
                            sendSkill(skill::kResonance, 0.);
                            lastRes = true;
                        }
                        if (animation != 0.) break;
                    } else {
                        if (animation == 0.) animation = now();
                        setFlag(field::kInLiberation, true);
                    }
                    action(Op::CheckCombat);
                    action(Op::NextFrame);
                }
            } catch (...) {
                try {
                    setFlag(field::kInLiberation, false);
                } catch (...) {
                }
                throw;
            }
            setFlag(field::kInLiberation, false);
            if (!aEcho(1.)) click(false, -1.);
            action(Op::FreezeAdd, {now(), animation, -1.});
        } else if (state(st::kIntro) != 0. || aLocal(1) != 0.) {
            const double start = now();
            bool early = false;
            for (;;) {
                const double since = now() - start;
                if (since > 15.) {
                    action(Op::Interrupted, {14.});
                    throw RotError{kHostError};
                }
                if (truth(Op::HasCd, {skill::kResonance, -1.})) {
                    if (since > 0.3 && since < 1.5) {
                        aSet(1, 1.);
                        if (!aEcho(1.)) click(false, -1.);
                        early = true;
                        break;
                    }
                    if (since > 1.5) break;
                } else {
                    action(Op::Send, {skill::kResonance, 0., 0.1, 0.01});
                }
                action(Op::NextFrame);
                action(Op::CheckCombat);
            }
            if (!early) {
                if (aLib(true, 0.1)) aNorm(0.3);
                else aNorm(1.4);
                aSet(0, 1.);
                aSet(1, 0.);
            }
        } else {
            aEcho(1.);
        }
        aSw();
        break;
    case 3: {
        if (truth(Op::CheckBreak)) aBreak();
        if (!aForte()) {
            const double start = now();
            while (!aForte() && now() - start <= 8.5) {
                if (skillAvailable(skill::kResonance)) aRes(true);
                heavyAttack(0.4);
                if (skillAvailable(skill::kResonance)) aRes(true);
            }
            aNorm(0.1);
        }
        if (skillAvailable(skill::kResonance)) aRes(true);
        aBreak();
        if (truth(Op::Forte, {0.})) {
            heavyAttack(0.4);
            sleep(0.2, false);
            heavyAttack(0.4);
        }
        if (!truth(Op::Forte, {0.})) {
            const double start = now();
            while (!truth(Op::Forte, {0.}) && now() - start < 6.) {
                click(false, -1.);
                sleep(0.1, true);
                action(Op::NextFrame);
            }
        }
        if (truth(Op::Forte, {0.})) {
            action(Op::Mouse, {1.});
            try {
                const double start = now();
                while (now() - start < 2.5) {
                    sleep(0.05, true);
                    action(Op::NextFrame);
                }
            } catch (...) {
                try {
                    action(Op::Mouse, {0.});
                } catch (...) {
                }
                throw;
            }
            action(Op::Mouse, {0.});
            sleep(0.1, true);
            const double wStart = now();
            bool avail = skillAvailable(skill::kLiberation);
            while (now() - wStart < 2. && !avail) {
                sleep(0.1, true);
                avail = skillAvailable(skill::kLiberation);
                action(Op::NextFrame);
            }
            if (skillAvailable(skill::kEcho)) aEcho(0.);
        } else if (skillAvailable(skill::kEcho)) {
            aEcho(0.);
        }
        if (skillAvailable(skill::kLiberation)) {
            aLib(true, 1.5);
            record(skill::kLiberation);
            for (int i = 0; i < 11; ++i) {
                click(false, -1.);
                sleep(0.1, false);
            }
        }
        aSw();
        break;
    }
    case 4: {
        auto brantStillLib = [this]() { return elapsed(state(st::kLastLiberation)) < 12.; };
        auto brantFlick = [&](double to, bool doClick) -> bool {
            if (doClick && skillAvailable(skill::kResonance)) {
                waitWith([this]() { return value(Op::Highlighted, {skill::kResonance}) > 0.; },
                         0.2, 0., [this]() { click(false, 0.1); }, []() {});
            }
            if (value(Op::Highlighted, {skill::kResonance}) > 0. &&
                skillAvailable(skill::kResonance)) {
                waitWith([this]() { return !skillAvailable(skill::kResonance); }, to, 0.,
                         [this]() { sendSkill(skill::kResonance, 0.); }, []() {});
                return true;
            }
            return false;
        };
        auto brantForteRes = [&]() {
            const double start = now();
            while (skillAvailable(skill::kResonance) && aForte()) {
                sendSkill(skill::kResonance, 0.);
                if (now() - start > 1.) break;
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
        };
        auto brantLanding = [&](double to, bool doClick) {
            waitWith([&]() { return !aFlying(); }, to, 0.,
                     [&]() {
                         if (doClick) click(false, 0.1);
                     },
                     []() {});
        };
        if (state(st::kIntro) != 0.) {
            aNorm(1.3);
            if (state(st::kSubIntro) != 0. && observe(5, "char_lupa", "") != 0.) {
                double start = now();
        double lastNormalResAt = -1.;
                double timeout = brantStillLib() ? 10. : 1.5;
                bool liberated = brantStillLib();
                const double deadline = start + 40.;
                for (;;) {
                    if (now() >= deadline) {
                        action(Op::Interrupted, {15.});
                        throw RotError{kHostError};
                    }
                    if (aForte() && skillAvailable(skill::kResonance)) {
                        brantForteRes();
                        setState(st::kLastLiberation, -1.);
                        brantLanding(4., true);
                        if (liberated) break;
                    }
                    if (skillAvailable(skill::kLiberation) && aLib(false, 0.1)) {
                        start = now();
                        timeout = 10.;
                        liberated = true;
                    }
                    if (now() - start > timeout) break;
                    if (flag(field::kLevitator) && !aFlying()) {
                        brantFlick(0.2, true);
                        sleep(0.2, true);
                    } else if (!flag(field::kLevitator)) {
                        action(Op::Tap, {3., 0.01, -1., 0.01});
                    }
                    click(false, -1.);
                    action(Op::CheckCombat);
                    action(Op::NextFrame);
                }
                aEcho(1.);
                aSw();
                return;
            }
        }
        aBreak();
        if (aForte() && skillAvailable(skill::kResonance)) {
            brantForteRes();
            setState(st::kLastLiberation, -1.);
            aSet(0, now());
            if (skillAvailable(skill::kEcho)) aEcho(1.);
        }
        if (!needFastPerform() && !aForte() && aLib(false, 0.1)) aNorm(0.8);
        {
            bool doClick = false;
            if (flag(field::kLevitator) && !aFlying()) {
                brantFlick(0.2, true);
                sleep(0.2, true);
                doClick = true;
            }
            const double js = now();
            while (now() - js <= 1.3) {
                if (doClick) click(false, -1.);
                else action(Op::Tap, {3., 0.01, -1., 0.01});
                doClick = !doClick;
                action(Op::NextFrame);
            }
        }
        if (aForte() && skillAvailable(skill::kResonance)) {
            brantForteRes();
            aSet(0, now());
            aSw();
            return;
        }
        if (!brantStillLib() && skillAvailable(skill::kEcho)) aEcho(1.);
        aSw();
        break;
    }
    case 5: {
        auto tryLucillaLib = [&]() -> bool {
            if (!skillAvailable(skill::kLiberation)) return false;
            if (skillAvailable(skill::kEcho)) aEcho(0.);
            if (flag(field::kUseLiberation)) {
                const double ls = now();
                while (skillAvailable(skill::kLiberation) && now() - ls < 1.5) {
                    sendSkill(skill::kLiberation, 0.);
                    sleep(0.1, false);
                }
                record(skill::kLiberation);
                sleep(3., false);
                const double end = now() + 15.;
                bool seen = false;
                while (now() < end) {
                    action(Op::Mouse, {1.});
                    try {
                        sleep(std::min(0.6, end - now()), false);
                    } catch (...) {
                        try {
                            action(Op::Mouse, {0.});
                        } catch (...) {
                        }
                        throw;
                    }
                    action(Op::Mouse, {0.});
                    const double con = value(Op::Concerto);
                    if (con > 0.1) seen = true;
                    else if (seen && con < 0.05) break;
                    sleep(0.02, false);
                }
            }
            aSw();
            return true;
        };
        const double start = now();
        waitForTeam(0.8, false, true);
        sleep(0.5, false);
        action(Op::NextFrame);
        if (tryLucillaLib()) return;
        while (now() - start < 7.2) {
            if (run(Method::Available, {skill::kLiberation, 1., 0.})[0] != 0. &&
                !skillAvailable(skill::kLiberation)) {
                break;
            }
            if (!skillAvailable(skill::kLiberation) &&
                value(Op::Cooldown, {skill::kLiberation, -1.}) > 1.5) {
                break;
            }
            if (tryLucillaLib()) return;
            if (skillAvailable(skill::kResonance)) {
                action(Op::CaptureKey, {skill::kResonance});
                action(Op::Key, {1.});
                try {
                    sleep(1.4, false);
                } catch (...) {
                    try {
                        action(Op::Key, {0.});
                    } catch (...) {
                    }
                    throw;
                }
                action(Op::Key, {0.});
                record(skill::kResonance);
            } else {
                heavyAttack(1.4);
            }
            action(Op::NextFrame);
        }
        aSw();
        break;
    }
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::advancedPriority(const double *args) const {
    auto aLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    switch (static_cast<int32_t>(args[0])) {
    case 1:
        if (args[2] != 0. && args[3] != 0.) return 400.;
        break;
    case 2:
        return (args[1] != 0. || aLocal(0) != 0. || aLocal(1) != 0.) ? 400. : 0.;
    case 3:
    case 5:
        if (args[1] != 0. && args[2] != 0. && args[3] != 0.) return 400.;
        break;
    case 4:
        if (value(Op::Elapsed, {aLocal(0), 1.}) < 4.) return 0.;
        if (elapsed(state(st::kLastLiberation)) < 12. ||
            (args[1] != 0. && args[2] != 0. && args[3] != 0.)) {
            return 400.;
        }
        break;
    default: throw RotError{kInvalidAction};
    }
    return truth(Op::HealerLocked) ? 0. : 200.;
}

double RotationRunner::advancedLifecycle(const double *args) const {
    auto aLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto aSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    const int32_t k0 = static_cast<int32_t>(args[0]);
    const int32_t k1 = static_cast<int32_t>(args[1]);
    if (k0 == 0 && k1 == 2) {
        return (value(Op::Highlighted, {skill::kLiberation}) > 0. &&
                feature("Augusta_lib1", 0.5))
                   ? 1.
                   : 0.;
    }
    if (k0 == 0 && k1 == 3) return !truth(Op::HasCd, {skill::kResonance, -1.}) ? 1. : 0.;
    if (k0 == 0 && k1 == 5) {
        const int64_t size = static_cast<int64_t>(value(Op::LoadParty));
        if (size != 0) {
            action(Op::TapSlot, {double((static_cast<int64_t>(state(st::kIndex)) + 1) % size)});
        }
        return 0.;
    }
    if (k0 == 1 && k1 == 5) {
        switchOther(false);
        return 0.;
    }
    if (k0 == 2 && k1 == 0) {
        run(Method::ResetState);
        aSet(0, 0.);
        aSet(1, 0.);
        aSet(2, 0.);
        return 0.;
    }
    if (k0 == 2 && k1 == 1) {
        action(Op::BaseSwitch, {aLocal(2), 1.});
        aSet(2, 0.);
        return 0.;
    }
    if (k0 == 4 && k1 == 0) {
        setState(19., 0.);
        return 0.;
    }
    if (k0 == 4 && k1 == 6) {
        waitWith([this]() { return !(virtualAction({virt::kFlying})[0] != 0.); }, 1.2, 0.,
                 [this, args]() {
                     if (args[2] != 0.) click(false, 0.1);
                 },
                 []() {});
        return 0.;
    }
    throw RotError{kInvalidAction};
}

} // namespace okww::rust::cpp_rot
