#include "rotation_cpp_common.hpp"

#include <cmath>

namespace okww::rust::cpp_rot {

// extended.rs
double RotationRunner::extendedPriority(const double *args) const {
    auto extLocal = [this](size_t idx) { return value(Op::LocalAt, {double(idx)}); };
    auto extSet = [this](size_t idx, double v) { action(Op::SetLocalAt, {double(idx), v}); };
    const int32_t kind = static_cast<int32_t>(args[0]);
    if (kind == 0) {
        if (extLocal(2) == 0.) {
            extSet(2, 1.);
            const size_t size = static_cast<size_t>(value(Op::LoadParty));
            for (size_t i = 0; i < size; ++i) {
                if (partyField(i, 0.) != 0. && partyField(i, 10.) != 0.) extSet(2, 2.);
            }
        }
        if (extLocal(2) == 2. && args[1] != 0. && args[2] != 0. && args[3] != 0.) return 400.;
    } else if (kind == 1) {
        if (value(Op::Elapsed, {extLocal(0), 1.}) < 4.6) return 0.;
        const bool inLib = elapsed(extLocal(1)) < 9.5;
        const bool resStep2 = value(Op::Elapsed, {extLocal(2), 1.}) < 2.;
        if (inLib || resStep2) return 400.;
    } else {
        throw RotError{kInvalidAction};
    }
    return truth(Op::HealerLocked) ? 0. : 200.;
}

void RotationRunner::extendedSwitchNext(const double *args) const {
    if (args[0] == 0.) {
        if (isConFull()) {
            extendedSet(0, now());
            extendedSet(1, 5.);
        }
        action(Op::BaseSwitch, {args[1], args[2]});
    } else if (args[0] == 2.) {
        action(Op::RocciaSwitch, {args[1], args[2]});
    } else {
        throw RotError{kInvalidAction};
    }
}

bool RotationRunner::keeperDodge() const {
    auto extLocal = [this](size_t idx) { return value(Op::LocalAt, {double(idx)}); };
    bool clicked = false;
    if (elapsed(extLocal(0)) < 30. && extLocal(1) > 0.) {
        const double start = now();
        while (now() - start < 1.5) {
            if (!truth(Op::Condition)) break;
            run(Method::RightClicks, {0.05, 0.1, 0.});
            sleep(0.05, true);
            clicked = true;
            action(Op::NextFrame);
        }
    }
    if (clicked) extendedSet(1, extLocal(1) - 1.);
    return clicked;
}

void RotationRunner::extendedPerform(int32_t kind) const {
    auto extLocal = [this](size_t idx) { return value(Op::LocalAt, {double(idx)}); };
    auto extRes = [this](double post, bool c, double to) {
        return virtualAction({virt::kResonance, post, 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto extEcho = [this](double to) { virtualAction({virt::kEcho, 0., 0., to}); };
    auto extLib = [this](double w) {
        return virtualAction({virt::kLiberation, -1., 0., w, 0., 1.})[0] != 0.;
    };
    auto extNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto extSw = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto extDown = [this]() { run(Method::WaitDown, {1.}); };
    auto extMouseForte = [this]() { return truth(Op::Forte, {0.}); };
    auto extBarForte = [this]() { return truth(Op::Forte, {2.}); };
    auto encoreInLib = [&]() { return elapsed(extLocal(1)) < 9.5; };
    auto encoreResStep2 = [&](double delay) {
        return value(Op::Elapsed, {extLocal(2), 1.}) < delay;
    };
    auto encoreN4 = [&]() {
        const double dur = extRes(0., true, 0.) ? 2.7 : 2.4;
        if (elapsed(extLocal(1)) < 6.) extNorm(dur);
        else if (extMouseForte()) {
            heavyAttack(0.6);
            extendedSet(0, now());
        } else {
            extRes(0., true, 0.);
        }
    };
    auto rocciaPlunge = [&]() {
        if (needFastPerform()) {
            run(Method::NormalUntilSwitch);
            return;
        }
        double start = now();
        const double deadline = start + 20.;
        action(Op::Key, {1.});
        try {
            while (extMouseForte() && now() - start < 6.) {
                if (now() >= deadline) {
                    action(Op::Interrupted, {2.});
                    throw RotError{kHostError};
                }
                if (now() - start > 2. && !truth(Op::HasCd, {skill::kResonance, -1.}) &&
                    !truth(Op::HasCd, {skill::kLiberation, -1.}) && extLib(0.1)) {
                    extRes(0., true, 0.);
                    start = now();
                    continue;
                }
                click(false, 0.1);
            }
        } catch (...) {
            try {
                action(Op::Key, {0.});
            } catch (...) {
            }
            throw;
        }
        action(Op::Key, {0.});
    };

    switch (kind) {
    case 0:
        if (state(st::kIntro) != 0.) {
            setFlag(field::kSkipCombat, true);
            try {
                sleep(0.1, false);
                if (!truth(Op::InTeam)) waitForTeam(4., false, true);
                else extNorm(1.2);
            } catch (...) {
                try {
                    setFlag(field::kSkipCombat, false);
                } catch (...) {
                }
                throw;
            }
            setFlag(field::kSkipCombat, false);
        }
        extEcho(0.);
        extLib(0.1);
        if (!extRes(0., true, 0.)) run(Method::HeavyForteKind, {0.});
        extSw();
        break;
    case 1:
        if (state(st::kIntro) != 0.) {
            const double sinceLib = elapsed(extLocal(1));
            if (sinceLib > 6. && sinceLib < 10. && extMouseForte()) {
                heavyAttack(1.2);
                sleep(0.1, true);
                extendedSet(0, now());
                extSw();
                return;
            }
            extDown();
        }
        if (encoreInLib()) {
            encoreN4();
            extSw();
            return;
        }
        if (extRes(0., true, 0.) && !encoreResStep2(4.)) {
            extendedSet(2, now());
            extSw();
            return;
        }
        if (!needFastPerform() && !flag(field::kOpenWorld) && extLib(0.4)) {
            extendedSet(1, now());
            encoreN4();
            extSw();
            return;
        }
        if (skillAvailable(skill::kEcho)) extEcho(1.);
        extSw();
        break;
    case 2:
        if (state(st::kIntro) != 0.) {
            heavyAttack(1.6);
            sleep(0.1, true);
            rocciaPlunge();
            if (!skillAvailable(skill::kLiberation) && !skillAvailable(skill::kResonance)) {
                extSw();
                return;
            }
        }
        {
            const bool liberated = extLib(0.1);
            if (extRes(0., true, 0.) || !liberated) {
                rocciaPlunge();
                extSw();
                return;
            }
        }
        extEcho(1.);
        extSw();
        break;
    case 3: {
        if (state(st::kIntro) != 0.) extNorm(2.);
        if (extLib(0.1)) {
            const double start = now();
            while (now() - start < 12.) {
                if (extRes(0., true, 0.)) action(Op::Click, {2., -1.});
                run(Method::NormalAttack);
            }
            extSw();
            return;
        }
        int i = 0;
        const double start = now();
        while (!extBarForte() && !isConFull()) {
            if (now() - start >= 15.) {
                action(Op::Interrupted, {3.});
                throw RotError{kHostError};
            }
            if (i % 4 == 0) {
                heavyAttack(0.6);
                if (skillAvailable(skill::kResonance) || skillAvailable(skill::kEcho)) {
                    action(Op::Click, {2., -1.});
                    break;
                }
                i = 0;
            }
            run(Method::NormalAttack);
            ++i;
        }
        if (!extBarForte() && skillAvailable(skill::kResonance)) extRes(1., true, 0.);
        if (skillAvailable(skill::kEcho)) extEcho(1.);
        extSw();
        break;
    }
    case 4:
        extDown();
        if (extLib(0.1)) extendedSet(0, now());
        if (elapsed(extLocal(0)) < 25.) {
            const double deadline = now() + 30.;
            while (!extRes(0., true, 0.)) {
                if (now() >= deadline) {
                    action(Op::Interrupted, {4.});
                    throw RotError{kHostError};
                }
                extNorm(1.);
            }
        } else if (skillAvailable(skill::kEcho)) {
            extEcho(1.);
        } else {
            extRes(0., true, 0.);
        }
        extSw();
        break;
    case 5: {
        if (state(st::kIntro) != 0.) extNorm(1.17);
        if (extendedFlying()) extDown();
        double start = now();
        const double duration = (state(st::kSubIntro) != 0.) ? 4. : 1.2;
        const double deadline = start + 20.;
        while (now() - start < duration) {
            if (now() >= deadline) {
                action(Op::Interrupted, {5.});
                throw RotError{kHostError};
            }
            extEcho(0.);
            if (now() - start < 0.5 && extLib(0.1)) start = now();
            if (run(Method::HeavyForteKind, {0.})[0] != 0.) {
                extSw();
                return;
            }
            if (extendedFlying() && !extMouseForte()) {
                const size_t size = static_cast<size_t>(value(Op::LoadParty));
                for (size_t i = 0; i < size; ++i) {
                    if (partyField(i, 11.) != 0.) {
                        action(Op::PartyDodge, {double(i)});
                        break;
                    }
                }
            }
            click(false, -1.);
            action(Op::CheckCombat);
            action(Op::NextFrame);
        }
        extRes(0., true, 0.);
        extSw();
        break;
    }
    case 6: {
        run(Method::WaitIntro, {1.2, 1.});
        extEcho(0.);
        const double start = now();
        bool hasLibStart = false;
        double libStart = 0.;
        while (elapsed(start) < 23.) {
            if (hasLibStart ? (elapsed(libStart) >= 15.) : (elapsed(start) >= 8.)) break;
            setState(st::kCycleStart, now());
            if (extBarForte()) {
                run(Method::HeavyForteKind, {2.});
            } else if (!hasLibStart && extLib(0.)) {
                libStart = now();
                hasLibStart = true;
            } else if (extRes(0., false, 1.)) {
                extNorm(0.8);
            } else {
                click(false, 0.1);
            }
            run(Method::CycleSleep, {0.1});
        }
        extSw();
        break;
    }
    case 7: {
        double duration = (state(st::kIntro) != 0.) ? 8. : 3.2;
        const double start = now();
        double resonanceSince = 0.;
        bool echoUsed = false;
        action(Op::Mouse, {1.});
        try {
            while (elapsed(start) < duration) {
                if (now() - start > 60.) {
                    action(Op::Interrupted, {6.});
                    throw RotError{kHostError};
                }
                if (skillAvailable(skill::kLiberation)) {
                    if (extLib(0.)) duration += 2.;
                } else if (skillAvailable(skill::kResonance)) {
                    if (resonanceSince == 0.) resonanceSince = now();
                    if (resonanceSince != 0. && now() - resonanceSince > 0.2) extRes(0., false, 1.);
                } else if (!echoUsed) {
                    resonanceSince = 0.;
                    echoUsed = virtualAction({virt::kEcho, 0., 0., 0.})[0] != 0.;
                } else {
                    resonanceSince = 0.;
                }
                sleep(0.05, true);
            }
        } catch (...) {
            try {
                action(Op::Mouse, {0.});
            } catch (...) {
            }
            throw;
        }
        action(Op::Mouse, {0.});
        sleep(0.1, false);
        extSw();
        break;
    }
    default: throw RotError{kInvalidAction};
    }
}

// forms.rs + forms/*.rs
namespace {
template <class Body> void holdInput(const RotationRunner &r, bool mouse, Body &&body) {
    const Op op = mouse ? Op::Mouse : Op::Key;
    r.action(op, {1.});
    try {
        body();
    } catch (...) {
        try {
            r.action(op, {0.});
        } catch (...) {
        }
        throw;
    }
    r.action(op, {0.});
}
} // namespace

void RotationRunner::formsPerform(int32_t kind) const {
    switch (kind) {
    case 0: changliPerform(); break;
    case 1: roverPerform(); break;
    case 2: cartPerform(); break;
    case 3: carlottaPerform(); break;
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::formsPriority(const double *a) const {
    auto fLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto basePrio = [this]() { return truth(Op::HealerLocked) ? 0. : 200.; };
    switch (static_cast<int32_t>(a[0])) {
    case 0:
    case 3:
        if (a[0] == 3. && fLocal(1) == -1.) carlottaDecide();
        if (a[1] != 0. && a[2] != 0. && a[3] != 0.) return 400.;
        return basePrio();
    case 2:
        return (fLocal(0) != 0.) ? basePrio() : 400.;
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::formsLifecycle(const double *a) const {
    auto fLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto fSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    const int32_t k0 = static_cast<int32_t>(a[0]);
    const int32_t k1 = static_cast<int32_t>(a[1]);
    if (k0 == 0 && k1 == 0) {
        run(Method::ResetState);
        fSet(0, 0.);
    } else if (k0 == 1 && k1 == 0) {
        const double form = state(st::kElement);
        if (form >= 0.) fSet(0, form);
        setState(st::kElement, -1.);
        run(Method::ResetState);
        roverRole();
    } else if (k0 == 1 && k1 == 1) {
        fSet(1, state(st::kRole));
        roverRole();
    } else if (k0 == 2 && k1 == 1) {
        return fLocal(0);
    } else if (k0 == 2 && k1 == 2) {
        fSet(0, a[2]);
    } else if (k0 == 2 && k1 == 3) {
        return fLocal(0) != 0. ? 0.6 : 0.78;
    } else if (k0 == 2 && k1 == 4) {
        cartCombatEnd();
    } else if (k0 == 3 && k1 == 0) {
        run(Method::ResetState);
        const double initVals[5] = {-1., -1., 0., 0., 0.};
        for (size_t i = 0; i < 5; ++i) fSet(i, initVals[i]);
        action(Op::SetRelated, {0.});
    } else if (k0 == 3 && k1 == 1) {
        return carlottaPartnerReady() ? 1. : 0.;
    } else if (k0 == 3 && k1 == 2) {
        return !truth(Op::HasCd, {skill::kEcho, state(st::kCurrent) != 0. ? -1. : state(st::kIndex)})
                   ? 1.
                   : 0.;
    } else if (k0 == 3 && k1 == 3) {
        return (state(st::kIntro) != 0. && value(Op::Elapsed, {fLocal(0), 1.}) < 2.5) ? 1. : 0.;
    } else {
        throw RotError{kInvalidAction};
    }
    return 0.;
}

void RotationRunner::changliPerform() const {
    auto fLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto fSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto fMouseForte = [this]() { return truth(Op::Forte, {0.}); };
    auto fHeavyForte = [this]() { return run(Method::HeavyForteKind, {0.})[0] != 0.; };
    auto fFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto fEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto fSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto changliGauge = [&]() -> double {
        if (fMouseForte()) return 4.;
        return observe(10, "", "",
                       {3840., 2160., 1633., 2004., 527., 12., 95., 85., 240., 115., 105., 255., 4.,
                        9., 11., 400.});
    };
    auto changliFlick = [&](double to, bool doClick) -> bool {
        if (doClick && skillAvailable(skill::kResonance)) {
            waitWith([this]() { return value(Op::Highlighted, {skill::kResonance}) > 0.; }, 0.2,
                     0., [this]() { click(false, 0.1); }, []() {});
        }
        if (value(Op::Highlighted, {skill::kResonance}) > 0. &&
            skillAvailable(skill::kResonance)) {
            waitWith([this]() { return !skillAvailable(skill::kResonance); }, to, 0.,
                     [this]() { sendSkill(skill::kResonance, 0.); }, []() {});
            return true;
        }
        return false;
    };
    auto changliLibHeavy = [&]() -> bool {
        double start = now(), last = 0.;
        bool clicked = false, held = false;
        try {
            while (skillAvailable(skill::kLiberation) && truth(Op::InTeam)) {
                const double tNow = now();
                if (tNow - last > 0.1) {
                    sendSkill(skill::kLiberation, 0.);
                    if (!clicked) {
                        clicked = true;
                        record(skill::kLiberation);
                    }
                    last = tNow;
                }
                if (now() - start > 5.) {
                    action(Op::Interrupted, {16.});
                    throw RotError{kHostError};
                }
                action(Op::NextFrame);
            }
            if (clicked) {
                if (waitForTeam(0.4, false, false)) setFlag(field::kInLiberation, true);
                else {
                    setFlag(field::kInLiberation, false);
                    return false;
                }
            }
            start = now();
            while (!truth(Op::InTeam)) {
                setFlag(field::kInLiberation, true);
                if (!clicked) {
                    clicked = true;
                    record(skill::kLiberation);
                }
                if (now() - start > 1.5 && !held) {
                    action(Op::Mouse, {1.});
                    held = true;
                }
                if (now() - start > 7.) {
                    action(Op::Interrupted, {17.});
                    throw RotError{kHostError};
                }
                action(Op::NextFrame);
            }
            const double duration = now() - start;
            const double freezeNow = now();
            action(Op::FreezeAdd, {freezeNow, start, duration});
            setFlag(field::kInLiberation, false);
            if (clicked) {
                waitWith([&]() { return truth(Op::InTeam) && fMouseForte(); }, 0.6, 0., []() {},
                         []() {});
                waitWith([&]() { return truth(Op::InTeam) && !fMouseForte(); }, 0.6, 0., []() {},
                         []() {});
            }
            action(Op::Mouse, {0.});
            held = false;
            action(Op::CheckCombat);
            return clicked;
        } catch (...) {
            try {
                setFlag(field::kInLiberation, false);
            } catch (...) {
            }
            if (held) {
                try {
                    action(Op::Mouse, {0.});
                } catch (...) {
                }
            }
            throw;
        }
    };
    auto changliOutro = [&](double forte) {
        if (forte == 3.) {
            const double start = now();
            double full = start;
            bool res = true;
            while (now() - start < 5.) {
                if (res && changliFlick(0.2, false)) {
                    res = false;
                    continue;
                }
                click(false, 0.1);
                if (fMouseForte()) {
                    if (now() - full > 0.2) break;
                } else {
                    full = now();
                }
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
            if (fMouseForte()) {
                fHeavyForte();
                sleep(1., true);
            }
        } else if (forte >= 4. || fMouseForte()) {
            if (fFlying()) heavyAttack(0.6);
            fHeavyForte();
            forte = 0.;
            sleep(1., true);
        }
        if (skillAvailable(skill::kLiberation) && changliLibHeavy()) {
            sleep(0.6, true);
            forte = 0.;
        }
        if (forte < 3. && changliFlick(0.2, false)) {
            fSet(0, 1.);
            return;
        }
        fEcho(1.);
    };

    setState(19., 1.);
    if (state(st::kIntro) != 0.) {
        normalAttacks(0.3, 0.1, 0., false, false);
        fSet(0, 1.);
    }
    double forte = changliGauge();
    if (fLocal(0) != 0.) {
        normalAttacks(0.2, 0.1, 0., false, false);
        sleep(0.2, true);
        if (observe(5, "char_brant", "") != 0.) {
            sleep(0.2, true);
            changliOutro(changliGauge());
            fSwitch();
            return;
        }
        if (forte == 3.) {
            sleep(0.2, true);
            forte = changliGauge();
        }
    }
    fSet(0, 0.);
    if (forte == 4. || fMouseForte()) {
        if (fFlying()) heavyAttack(0.6);
        fHeavyForte();
        setState(19., 0.);
        action(Op::CheckCombat);
        fSwitch();
        return;
    }
    if (!(forte >= 3. && skillAvailable(skill::kResonance)) &&
        skillAvailable(skill::kLiberation) && changliLibHeavy()) {
        setState(19., 0.);
        fSwitch();
        return;
    }
    if (changliFlick(0.2, false)) {
        fSet(0, 1.);
        fSwitch();
        return;
    }
    if (fEcho(1.)) {
        fSwitch();
        return;
    }
    normalAttacks(0.1, 0.1, 0., false, false);
    fSwitch();
}

void RotationRunner::roverRole() const {
    const double element = state(st::kElement);
    const double form = (element >= 0.) ? element : value(Op::LocalAt, {0.});
    setState(st::kRole, (form == -1. || form == 1.) ? 1. : value(Op::LocalAt, {1.}));
}

void RotationRunner::roverPerform() const {
    auto fLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto fSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto fRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto fLib = [this](bool c) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., 0.1, 0., 1.})[0] != 0.;
    };
    auto fEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto fNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto fDown = [this](bool c) { run(Method::WaitDown, {c ? 1. : 0.}); };
    auto fForte = [this]() { return virtualAction({virt::kForte})[0] != 0.; };
    auto fFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto fHeavyForte = [this]() { return run(Method::HeavyForteKind, {0.})[0] != 0.; };

    auto elecReady = [&]() { return fForte() && truth(Op::Forte, {1.}); };
    auto elecShort = [&]() -> bool {
        for (int i = 0; i < 2; ++i) {
            if (!elecReady()) return false;
            const double start = now();
            action(Op::Send, {skill::kResonance, 0., -1., 0.05});
            if (waitWith([&]() {
                    return value(Op::Elapsed, {start, 0.}) >= 1.5 && !fForte() &&
                           !truth(Op::Forte, {1.});
                },
                         2.6, 0.2, []() {}, [this]() { action(Op::CheckCombat); })) {
                record(skill::kResonance);
                return true;
            }
        }
        return false;
    };
    auto elecLib = [this]() {
        return virtualAction({virt::kLiberation, -1., 0., 0.1, 0., 0.})[0] != 0.;
    };
    auto windFlying = [&]() {
        return flag(field::kLevitator) ? fFlying()
                                       : (value(Op::Highlighted, {skill::kResonance}) > 0.15);
    };
    auto windClick = [&](double dur) -> bool {
        const double start = now();
        while (now() - start < dur) {
            if (!windFlying()) return false;
            click(false, 0.1);
            sleep(0.1, true);
        }
        return true;
    };
    auto windDown = [&](bool checkForte) {
        if (windFlying()) {
            if (flag(field::kLevitator)) {
                fDown(true);
            } else {
                waitWith([this]() { return value(Op::Highlighted, {skill::kResonance}) < 0.15; },
                         2.5, 0.,
                         [this]() {
                             click(false, 0.1);
                             action(Op::Sleep, {0.01});
                         },
                         []() {});
            }
        }
        if (checkForte) {
            sleep(0.03, true);
            if (fForte()) sendSkill(skill::kResonance, 0.);
        } else {
            sleep(0.01, true);
        }
    };

    action(Op::EnsureElement);
    roverRole();
    if (state(st::kElement) == 4.) {
        fSet(2, (observe(6, "Cartethyia", "") != 0. && observe(6, "Phoebe", "") != 0.) ? 1. : 0.);
    }
    if (state(st::kIntro) == 0.) sleep(0.01, true);
    switch (static_cast<int32_t>(state(st::kElement))) {
    case 5:
        setState(st::kIntroMotion, 0.64);
        fDown(true);
        fHeavyForte();
        fLib(true);
        if (!fRes(true, 0.)) {
            if (!fEcho(1.)) click(false, -1.);
            fNorm(1.1 - elapsed(state(20.)));
        }
        break;
    case 0:
        setState(st::kIntroMotion, 0.92);
        if (state(st::kIntro) != 0.) fNorm(1.);
        fDown(true);
        heavyAttack(0.6);
        sleep(0.4, true);
        fNorm(0.7);
        fEcho(0.);
        if (fForte()) {
            action(Op::CheckCombat);
            if (skillAvailable(skill::kResonance) && fRes(true, 0.)) {
                fNorm(1.4);
                sleep(0.1, true);
            }
        }
        action(Op::CheckCombat);
        if (!fLib(true)) fRes(true, 0.);
        break;
    case 4:
        setState(st::kIntroMotion, 0.52);
        if (!(state(st::kIntro) != 0. && windClick(2.))) {
            windDown(false);
            if (skillAvailable(skill::kResonance) && !fForte()) {
                fEcho(0.);
                const double start = now();
                bool flew = false;
                while (now() - start < 1.) {
                    action(Op::Send, {skill::kResonance, 0., 0.1, 0.01});
                    action(Op::NextFrame);
                    click(false, 0.1);
                    flew = windFlying();
                    if (flew) break;
                }
                if (flew) windClick(fLocal(2) != 0. ? 1.6 : 1.74);
                if (fLocal(2) != 0. && fRes(false, 0.)) windClick(1.);
            }
        }
        fLib(true);
        windDown(true);
        break;
    case 1: {
        fDown(false);
        fEcho(1.);
        elecLib();
        if (!elecReady() && skillAvailable(skill::kResonance) && fRes(false, 1.)) sleep(0.1, true);
        const double start = now();
        const double dur = (state(st::kIntro) != 0.) ? 8. : 12.;
        while (!elecReady() && elapsed(start) < dur) {
            click(false, -1.);
            sleep(0.1, true);
        }
        if (elecReady() && elecShort()) {
            if (!isConFull()) elecLib();
            if (!isConFull()) normalAttacks(2., 0.1, 0., false, true);
        }
        break;
    }
    default: {
        if (state(st::kIntro) != 0.) fNorm(state(st::kIntroMotion) + 0.2);
        fDown(true);
        fEcho(1.);
        const bool lib = fLib(true);
        const bool res = fRes(true, 0.);
        if (!lib && !res) fNorm(1.);
        break;
    }
    }
    virtualAction({virt::kSwitch, 0., 0.});
}

void RotationRunner::cartPerform() const {
    auto fLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto fSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto fRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto fLib = [this](bool c) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., 0.1, 0., 1.})[0] != 0.;
    };
    auto fEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto fFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto fSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };

    auto cartSmall = [&]() -> bool {
        const bool small = observe(13, "forte_cartethyia_sword3", "", {0.5, 0.6, 0.5}) != 0.;
        fSet(0, small ? 1. : 0.);
        return small;
    };
    auto cartBuffs = [&]() {
        static constexpr std::string_view kSwords[3] = {
            "forte_cartethyia_sword1", "forte_cartethyia_sword2", "forte_cartethyia_sword3"};
        for (size_t i = 0; i < 3; ++i) fSet(3 + i, feature(kSwords[i], 0.9) ? 1. : 0.);
    };
    auto cartFirst = [this]() {
        const double gap = state(st::kLastPerform) - value(Op::CombatStart);
        return gap >= 0. && gap < 0.4;
    };
    auto cartN4 = [&]() -> double {
        double dur = 0.;
        if (fLocal(2) == 0. && state(st::kIntro) != 0.) {
            dur = 3.9 - (now() - state(st::kLastPerform));
        } else if (fLocal(2) != 0. || cartFirst() ||
                   value(Op::Elapsed, {fLocal(7), 1.}) < 1.5) {
            dur = 3.25;
        } else {
            const double backswing = value(Op::Elapsed, {fLocal(6), 1.});
            dur = (backswing < 2.5) ? (2. + cppMaxZero(1.6 - backswing))
                                    : (1.9 - (now() - state(st::kLastPerform)));
        }
        fSet(7, -1.);
        fSet(6, -1.);
        return dur;
    };
    auto cartBigLib = [&]() -> bool {
        if (!feature("lib_cartethyia_big", 0.8)) return false;
        setState(st::kLiberationReady, 1.);
        if (fLib(false)) {
            fSet(0, 1.);
            fRes(true, 0.);
            return true;
        }
        return false;
    };
    auto cartBigRes = [&]() -> bool {
        if (truth(Op::HasCd, {skill::kResonance, -1.})) return false;
        double last = 0., clickedAt = 0.;
        const double start = now();
        bool clicked = false;
        for (;;) {
            if (clickedAt != 0. && now() - clickedAt > 8.) {
                setFlag(field::kInLiberation, false);
                break;
            }
            if (now() - start > 15.) {
                action(Op::Interrupted, {18.});
                throw RotError{kHostError};
            }
            action(Op::CheckCombat);
            const double tNow = now();
            const double white = value(Op::Highlighted, {skill::kResonance});
            if (!skillAvailable(skill::kResonance)) break;
            if (tNow - last > 0.1) {
                if (white > 0. && skillAvailable(skill::kResonance)) {
                    if (white < 0.17 && now() - clickedAt < 2.5) {
                        click(false, -1.);
                        continue;
                    }
                    if (clickedAt == 0.) {
                        clicked = true;
                        clickedAt = tNow;
                    }
                    sendSkill(skill::kResonance, 0.);
                }
                last = tNow;
            }
            if (cartBigLib()) break;
            action(Op::NextFrame);
        }
        if (clicked) {
            record(skill::kResonance);
            fSet(6, now());
        }
        return clicked;
    };
    auto cartMidAvail = [&]() -> bool {
        if (fLocal(0) == 0. ||
            observe(3, "", "", {3840., 2160., 2298., 1997., 63., 25., 250., 246., 244., 1.}) <=
                0.15) {
            return false;
        }
        const auto gray = observeValues(14, "", "", {3840., 2160., 2298., 1997., 63., 25., 1.});
        return gray[2] != 0. && gray[0] > 190. && gray[1] < 45.;
    };
    auto cartMidAction = [&]() {
        action(Op::Tap, {3., 0.1, -1., 0.01});
        if (skillAvailable(skill::kEcho)) fEcho(0.);
        click(false, -1.);
        action(Op::Sleep, {0.1});
    };
    auto cartMidAir = [&]() {
        cartBuffs();
        if (!skillAvailable(skill::kLiberation) &&
            !(fLocal(3) != 0. && fLocal(4) != 0. && fLocal(5) != 0.) && fLocal(1) == 0.) {
            return;
        }
        const double start = now();
        if (cartMidAvail()) {
            for (;;) {
                cartMidAction();
                if (!cartMidAvail()) {
                    sleep(0.4, true);
                    break;
                }
                if (now() - start > 2.) break;
                sleep(0.1, true);
            }
        } else if (fLocal(1) != 0.) {
            while (now() - start < 0.8) cartMidAction();
        }
        fSet(1, 0.);
    };
    auto cartAcquire = [&]() -> bool {
        cartBuffs();
        if (fLocal(3) != 0. && fLocal(4) != 0. && fLocal(5) != 0.) return false;
        const bool doAct = !(fLocal(4) != 0. && fLocal(5) != 0.);
        if (fLocal(4) == 0.) {
            const bool once =
                observe(13, "forte_cartethyia_sword2", "", {0.5, 0.6, 0.85}) != 0.;
            double timeout = once ? (cartFirst() ? 2.5 : 2.) : 3.5;
            double start = now();
            bool interrupted = false;
            while (now() - start < timeout) {
                if (!once && observe(13, "forte_cartethyia_sword2", "", {0.5, 0.6, 0.85}) != 0.)
                    break;
                if (!interrupted && fFlying()) {
                    if (timeout == 2.) timeout = 2.5;
                    interrupted = true;
                    waitWith([&]() { return !fFlying(); }, 3., 0., []() {}, []() {});
                    start = now();
                }
                click(false, 0.1);
                action(Op::Sleep, {0.01});
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
        }
        bool res = false;
        if (fLocal(5) == 0.) {
            res = fRes(true, 0.);
            action(Op::CheckCombat);
        }
        if (skillAvailable(skill::kLiberation)) {
            if (res) sleep(0.2, true);
        } else if (doAct) {
            return true;
        }
        if (fLocal(3) == 0.) {
            holdInput(*this, true, [&]() {
                const double start = now();
                while (now() - start < 1.5) {
                    if (feature("forte_cartethyia_sword1", 0.9)) break;
                    action(Op::NextFrame);
                }
            });
            action(Op::CheckCombat);
        }
        if (fLocal(3) == 0. && fLocal(4) == 0. && fLocal(5) == 0.) fSet(1, 1.);
        return !skillAvailable(skill::kLiberation);
    };

    fSet(2, 0.);
    if (state(st::kIntro) != 0.) normalAttacks(1.2, 0.1, 0., false, false);
    else fEcho(0.);
    if (cartSmall()) {
        setState(st::kIntroMotion, fLocal(0) != 0. ? 0.6 : 0.78);
        run(Method::WaitDown, {1.});
        if (cartAcquire()) {
            fSwitch();
            return;
        }
        action(Op::CheckCombat);
        cartMidAir();
        action(Op::CheckCombat);
        if (fLib(false)) {
            fSet(0, 0.);
            setState(st::kLastResonance, -1.);
            fSet(2, 1.);
        } else if (!cartSmall()) {
            fSet(2, 1.);
        }
    }
    if (!cartBigRes()) {
        const double timeout = cartSmall() ? 1.1 : cartN4();
        const double start = now();
        while (now() - start < timeout) {
            if (cartBigLib()) {
                fSwitch();
                return;
            }
            click(false, 0.1);
            action(Op::CheckCombat);
            action(Op::NextFrame);
        }
        fSet(7, now());
    }
    cartBigLib();
    fSwitch();
}

void RotationRunner::cartCombatEnd() const {
    if (value(Op::LocalAt, {0.}) != 0.) return;
    const double count = value(Op::LoadParty);
    if (count < 2.) return;
    const double index = state(st::kIndex);
    const int32_t next = (static_cast<int32_t>(index) + 1) % static_cast<int32_t>(count);
    const double start = now();
    while (now() - start < 6.) {
        const double cur = value(Op::PartyIndex);
        if (cur >= 0. && cur != index) break;
        action(Op::TapSlot, {double(next)});
        sleep(0.2, false);
    }
}

void RotationRunner::carlottaDecide() const {
    action(Op::SetLocalAt, {1., 0.});
    if (observe(11, "FarmEchoTask", "") != 0.) {
        action(Op::SetLocalAt, {1., 1.});
    } else {
        const bool found = observe(12, "Zhezhi", "") != 0.;
        action(Op::SetRelated, {1.});
        if (found) action(Op::Related, {4.});
    }
}

bool RotationRunner::carlottaPartnerReady() const {
    auto fLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    return fLocal(2) > 2. || (skillAvailable(skill::kResonance) && fLocal(2) > 0.) ||
           fLocal(4) != 0.;
}

void RotationRunner::carlottaPerform() const {
    auto fLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto fSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto fRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto fLib = [this](bool c) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., 0.1, 0., 1.})[0] != 0.;
    };
    auto fEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto fNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto fSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto fMouseForte = [this]() { return truth(Op::Forte, {0.}); };
    auto fHeavyForte = [this]() { return run(Method::HeavyForteKind, {0.})[0] != 0.; };
    auto fFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };

    auto gauge = [&]() -> double {
        if (fMouseForte()) return 4.;
        const double g = observe(10, "", "",
                                 {5120., 2880., 2164., 2670., 736., 10., 235., 195., 70., 255., 225.,
                                  100., 4., 9., 11., 100.});
        fSet(2, g);
        return g;
    };
    auto libOne = [&]() -> bool {
        if (fLocal(1) == 1.) {
            bool res = false;
            holdInput(*this, false, [&]() { res = fLib(false); });
            return res;
        }
        return fLib(false);
    };
    auto libLoop = [&](bool pressW) -> bool {
        double dodge = -1.;
        const double start = now();
        bool cast = false;
        while (skillAvailable(skill::kLiberation)) {
            if (now() - start > 20.) {
                action(Op::Interrupted, {19.});
                throw RotError{kHostError};
            }
            if (dodge != -1. && now() - dodge > 0.5 && fFlying()) action(Op::KeeperDodgeQuery);
            if (pressW ? libOne() : fLib(false)) {
                dodge = now();
                cast = true;
                if (!pressW) {
                    fSet(3, 0.);
                    fSet(4, 0.);
                }
            }
            action(Op::CheckCombat);
        }
        return cast;
    };

    if (fLocal(1) == -1.) carlottaDecide();
    if (truth(Op::Related, {0.})) {
        if (state(st::kIntro) != 0.) {
            fNorm(1.3);
            if (observe(5, "char_zhezhi", "") != 0.) {
                action(Op::Related, {3.});
                gauge();
                const double deadline = now() + 40.;
                if (fLocal(4) == 0.) {
                    while (!fMouseForte()) {
                        if (skillAvailable(skill::kResonance)) fRes(true, 0.);
                        else click(false, 0.1);
                        if (elapsed(state(st::kLastPerform)) > 6.) break;
                        if (now() > deadline) {
                            action(Op::Interrupted, {20.});
                            throw RotError{kHostError};
                        }
                        action(Op::CheckCombat);
                    }
                }
                if (fHeavyForte()) {
                    fSet(4, 1.);
                    fSet(2, 0.);
                }
                action(Op::CheckCombat);
                bool clicked = false, liberated = false;
                if (fLocal(4) != 0.) {
                    while (elapsed(state(st::kLastPerform)) < 14.) {
                        if (now() > deadline) {
                            action(Op::Interrupted, {21.});
                            throw RotError{kHostError};
                        }
                        if (skillAvailable(skill::kLiberation) && !liberated && libLoop(false)) {
                            liberated = true;
                            fSet(2, 0.);
                            sleep(0.2, true);
                        }
                        if (fRes(true, 0.)) {
                            fNorm(0.8);
                            fSet(2, fLocal(2) + 1.);
                            clicked = true;
                        }
                        click(false, 0.1);
                        if (!skillAvailable(skill::kLiberation) &&
                            !skillAvailable(skill::kResonance) && clicked) {
                            break;
                        }
                        action(Op::CheckCombat);
                    }
                }
                if (fEcho(2.)) fSet(0, now());
                fSet(3, !liberated ? 1. : 0.);
                fSwitch();
                return;
            }
        }
        if (gauge() < 4. && skillAvailable(skill::kResonance) && fLocal(4) == 0.) {
            if (state(st::kIntro) == 0.) heavyAttack(0.6);
            if (fRes(true, 0.)) {
                fSet(2, fLocal(2) + 2.);
                fSet(0, now());
                fSwitch();
                return;
            }
        }
        if (carlottaPartnerReady()) fSet(3, 0.);
        if (fHeavyForte()) {
            fSet(4, 1.);
            fSwitch();
            return;
        }
        if (skillAvailable(skill::kLiberation) && fLocal(3) != 0.) libLoop(false);
        if (skillAvailable(skill::kEcho)) fEcho(1.);
        fNorm(0.31);
        fSwitch();
        return;
    }

    if (state(st::kIntro) != 0.) fNorm(1.3);
    if (fHeavyForte()) {
        fSwitch();
        return;
    }
    if (skillAvailable(skill::kLiberation) && !needFastPerform()) {
        libLoop(true);
        fEcho(1.);
        fSet(0, now());
        fSwitch();
        return;
    }
    if (skillAvailable(skill::kResonance)) {
        if (state(st::kIntro) == 0.) heavyAttack(0.6);
        if (fRes(true, 0.)) {
            fSwitch();
            return;
        }
    }
    if (fEcho(1.)) {
        fSwitch();
        return;
    }
    fNorm(0.31);
    fSwitch();
}

bool RotationRunner::carlottaLiberation(const double *a) const {
    double start = now(), last = 0.;
    bool clicked = false;
    try {
        while (skillAvailable(skill::kLiberation)) {
            const double tNow = now();
            if (tNow - last > 0.1) {
                sendSkill(skill::kLiberation, 0.);
                clicked = true;
                last = tNow;
            }
            if (now() - start > 0.4) return false;
            action(Op::NextFrame);
        }
        if (!clicked) return false;
        if (!waitForTeam(0.4, true, false)) {
            setFlag(field::kInLiberation, false);
            return false;
        }
        setFlag(field::kInLiberation, true);
        start = now();
        double lastF = 0.;
        while (!truth(Op::InTeam)) {
            const double tNow = now();
            if (a[4] != 0. && tNow - start >= a[3] && tNow - lastF >= 0.1) {
                action(Op::Tap, {1., 0., -1., 0.01});
                lastF = tNow;
            }
            if (tNow - start > 7.) {
                action(Op::Interrupted, {22.});
                throw RotError{kHostError};
            }
            action(Op::NextFrame);
        }
        const double duration = now() - start;
        const double freezeNow = now();
        action(Op::FreezeAdd, {freezeNow, start, duration});
        record(skill::kLiberation);
        setFlag(field::kInLiberation, false);
        setState(st::kLiberationReady, 0.);
        return clicked;
    } catch (...) {
        try {
            setFlag(field::kInLiberation, false);
        } catch (...) {
        }
        throw;
    }
}

std::array<double, 3> RotationRunner::carlottaResonance(const double *a) const {
    double last = 0., clickedAt = 0.;
    const double start = now();
    bool clicked = false, lastRes = false;
    const double timeout = (a[4] == 0.) ? 10. : a[4];
    for (;;) {
        if (now() - start > timeout) {
            setFlag(field::kInLiberation, false);
            action(Op::SkillFailed);
            break;
        }
        action(Op::CheckCombat);
        const double tNow = now();
        const double white = value(Op::Highlighted, {skill::kResonance});
        if (truth(Op::HasCd, {skill::kResonance, -1.})) break;
        if (tNow - last > 0.1) {
            if (a[2] != 0. && (white == 0. || lastRes)) {
                click(false, -1.);
                lastRes = false;
                continue;
            }
            if (white > 0. && skillAvailable(skill::kResonance)) {
                if (clickedAt == 0.) {
                    clicked = true;
                    clickedAt = tNow;
                    record(skill::kResonance);
                }
                lastRes = true;
                sendSkill(skill::kResonance, 0.);
                if (a[1] != 0.) sleep(0.2, false);
            }
            last = tNow;
        }
        action(Op::NextFrame);
    }
    setFlag(field::kInLiberation, false);
    if (clicked) sleep(a[0], true);
    return {clicked ? 1. : 0., clickedAt != 0. ? (now() - clickedAt) : 0., 0.};
}

} // namespace okww::rust::cpp_rot
