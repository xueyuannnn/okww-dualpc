#include "rotation_cpp_common.hpp"

#include <algorithm>
#include <cmath>

namespace okww::rust::cpp_rot {

namespace {
template <class Body> void holdKeyOrMouse(const RotationRunner &r, bool mouse, Body &&body) {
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

// spectro.rs + spectro/*.rs
void RotationRunner::spectroPerform(int32_t kind) const {
    switch (kind) {
    case 0: camellyaPerform(); break;
    case 1: phoebePerform(); break;
    case 2: zaniPerform(); break;
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::spectroPriority(const double *a) const {
    auto basePrio = [this]() { return truth(Op::HealerLocked) ? 0. : 200.; };
    switch (static_cast<int32_t>(a[0])) {
    case 0: return a[1] != 0. ? 400. : basePrio();
    case 1:
        if (a[1] == 0. && state(21.) > 0. && value(Op::Elapsed, {state(21.), 1.}) < 4.5) return 0.;
        return basePrio();
    case 2:
        if (value(Op::LocalAt, {8.}) != 0.) return 400.;
        if (a[1] != 0. && zaniCrisisLeft() > 0.) return 0.;
        return basePrio();
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::spectroLifecycle(const double *a) const {
    auto sLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto sSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    const int32_t k0 = static_cast<int32_t>(a[0]);
    const int32_t k1 = static_cast<int32_t>(a[1]);
    if (k0 == 0 && k1 == 0) {
        run(Method::ResetState);
        sSet(0, 0.);
    } else if (k0 == 0 && k1 == 1) {
        if (!skillAvailable(skill::kEcho)) return 0.;
        sendSkill(skill::kEcho, 0.);
        return 1.;
    } else if (k0 == 0 && k1 == 2) {
        run(Method::SwitchOther, {0.});
    } else if (k0 == 1 && k1 == 0) {
        run(Method::ResetState);
        sSet(0, 0.);
        sSet(6, 0.);
        action(Op::SetRelated, {0.});
        sSet(7, 0.);
    } else if (k0 == 1 && k1 == 1) {
        return (sLocal(6) != 0. ? truth(Op::Forte, {0.}) : truth(Op::Forte, {2.})) ? 1. : 0.;
    } else if (k0 == 1 && k1 == 2) {
        return sLocal(4);
    } else if (k0 == 1 && k1 == 3) {
        if (sLocal(0) == 2. && sLocal(5) == 0.) phoebeLibNow();
        if (sLocal(0) == 2. && isConFull()) {
            virtualAction({virt::kEcho, 0., 0., 1.});
            sSet(4, sLocal(4) + 1.);
        }
        action(Op::BaseSwitch, {a[2], a[3]});
    } else if (k0 == 2 && k1 == 0) {
        action(Op::SetRelated, {0.});
        sSet(2, -1.);
        sSet(5, -1.);
        run(Method::ResetState);
    } else if (k0 == 2 && k1 == 1) {
        return sLocal(1);
    } else if (k0 == 2 && k1 == 2) {
        return zaniTimeLeft();
    } else if (k0 == 2 && k1 == 3) {
        if (sLocal(9) == 1. && zaniTimeLeft() <= 0.) {
            sSet(1, -1.);
            sSet(9, 0.);
        }
        return sLocal(9);
    } else if (k0 == 2 && k1 == 4) {
        return zaniPartnerReady() ? 1. : 0.;
    } else if (k0 == 2 && k1 == 5) {
        return (state(st::kIntro) != 0. && zaniNightfallLeft() > 0. && zaniTimeLeft() >= 2.)
                   ? 1.
                   : 0.;
    } else if (k0 == 2 && k1 == 6) {
        setState(st::kIntroMotion, 1.42);
        setState(19., 0.);
    } else {
        throw RotError{kInvalidAction};
    }
    return 0.;
}

void RotationRunner::camellyaPerform() const {
    auto sLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto sSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto sRes = [this](bool c) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., 0., 1.})[0] != 0.;
    };
    auto sLib = [this](bool c) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., 0.1, 0., 1.})[0] != 0.;
    };
    auto sEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto sSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };

    auto camGauge = [&](bool budding) -> double {
        const double c[6] = {budding ? 168. : 127., budding ? 161. : 46.,
                             budding ? 220. : 193., budding ? 225. : 163.,
                             budding ? 213. : 93.,  255.};
        const double val = observe(15, "", "",
                                   {2., 3840., 2160., 1630., 2002., 546., 2., 1., c[0], c[1], c[2],
                                    c[3], c[4], c[5]});
        return std::copysign(std::floor(std::abs(val) * 1000. + 0.5) / 1000., val);
    };
    auto camEphemeral = [&]() {
        return observe(15, "", "",
                       {1., 2560., 1440., 2110., 1236., 107., 107., 1., 168., 71., 234., 179., 82.,
                        245., 0.395, 0.496, 1.}) > 0.1;
    };
    auto camTarget = [&](bool held) {
        if (!truth(Op::TargetLocked)) {
            if (held) action(Op::Mouse, {0.});
            action(Op::CheckCombat);
            action(Op::NextFrame);
            if (held) action(Op::Mouse, {1.});
        }
    };
    auto camRetry = [&](bool budding) -> int32_t {
        const double cur = camGauge(budding);
        if (cur < 0.) return -1;
        const double diff = sLocal(2) - cur;
        if (sLocal(0) == 0. && diff >= 0. && diff <= 0.01) {
            sSet(0, 1.);
            sSet(1, now());
            sSet(3, 0.);
        }
        if (sLocal(0) != 0.) {
            sSet(3, sLocal(3) + diff);
            if (sLocal(3) > 0.01) sSet(0, 0.);
        }
        if (sLocal(0) != 0. && elapsed(sLocal(1)) > 0.6) {
            sSet(0, 0.);
            action(Op::Mouse, {0.});
            sleep(0.1, false);
            action(Op::Mouse, {1.});
            sleep(0.1, false);
        }
        sSet(2, cur);
        return 0;
    };

    if (state(st::kIntro) != 0.) {
        normalAttacks(1.2, 0.1, 0., false, false);
        sleep(0.1, true);
        sSet(2, 0.);
        bool frozen = false;
        double frozenAt = 0.;
        holdKeyOrMouse(*this, true, [&]() {
            const double start = now();
            while (now() - start < 4.6) {
                if (isConFull()) break;
                const double forte = camGauge(false);
                if (forte >= 0. && forte <= 0.01) break;
                camTarget(true);
                action(Op::NextFrame);
                if (frozen && now() - frozenAt >= 0.2) frozen = false;
                if (!frozen && camRetry(false) < 0) {
                    frozen = true;
                    frozenAt = now();
                }
            }
            sleep(0.1, false);
        });
        sSet(0, 0.);
    }
    if (skillAvailable(skill::kLiberation)) virtualAction({virt::kLiberation, 0.82, 0., 0.1, 0., 1.});
    const double con = currentCon();
    double duration = (con < 0.82) ? 1.1 : 4.6;
    if (con < 0.82 && skillAvailable(skill::kResonance)) sRes(true);
    double start = now(), frozenAt = 0.;
    const double deadline = start + 30.;
    bool budding = false, frozen = false, held = false;
    sSet(2, 0.);
    try {
        while (now() - start < duration || feature("camellya_budding", 0.7)) {
            if (now() > deadline) {
                action(Op::Interrupted, {24.});
                throw RotError{kHostError};
            }
            if (!budding) {
                if (camEphemeral() && isConFull()) {
                    action(Op::CheckCombat);
                    const double cs = now();
                    while (camEphemeral()) {
                        if (now() - cs > 8.) {
                            action(Op::Interrupted, {23.});
                            throw RotError{kHostError};
                        }
                        sendSkill(skill::kResonance, 0.);
                        sleep(0.1, true);
                    }
                    sleep(1.1, true);
                    budding = true;
                } else {
                    click(false, 0.1);
                    if (currentCon() < 0.82) {
                        if (!isConFull()) {
                            sEcho(1.);
                            sSwitch();
                            return;
                        } else if (duration < 3.1) {
                            duration += 1.;
                        }
                    }
                }
                if (budding) {
                    camTarget(false);
                    start = now();
                    duration = 5.1;
                }
            }
            if (budding) {
                if (!held) {
                    action(Op::Mouse, {1.});
                    held = true;
                }
                if (now() - start < 1.5 && skillAvailable(skill::kLiberation) && sLib(false)) {
                    action(Op::Mouse, {0.});
                    sleep(0.2, false);
                    action(Op::Mouse, {1.});
                }
            }
            camTarget(held);
            action(Op::NextFrame);
            if (frozen && now() - frozenAt >= 0.2) frozen = false;
            if (!frozen && held && camRetry(budding) < 0) {
                frozen = true;
                frozenAt = now();
            }
        }
        sSet(0, 0.);
        if (held) {
            held = false;
            action(Op::Mouse, {0.});
            sleep(0.1, true);
        }
        if (budding) {
            sRes(true);
            sleep(0.1, true);
        }
        sEcho(1.);
        sSwitch();
    } catch (...) {
        if (held) {
            try {
                action(Op::Mouse, {0.});
            } catch (...) {
            }
        }
        throw;
    }
}

bool RotationRunner::phoebeLibNow() const {
    auto sLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto sSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    if (sLocal(6) != 0. && !(virtualAction({virt::kFlying})[0] != 0.) &&
        skillAvailable(skill::kLiberation) &&
        virtualAction({virt::kLiberation, -1., 1., 0.1, 0., 1.})[0] != 0.) {
        sSet(3, sLocal(3) + 1.);
        sSet(5, 1.);
        action(Op::CheckCombat);
        return true;
    }
    return false;
}

void RotationRunner::phoebePerform() const {
    auto sLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto sSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto sRes = [this](bool c) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., 0., 1.})[0] != 0.;
    };
    auto sLib = [this](bool c) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., 0.1, 0., 1.})[0] != 0.;
    };
    auto sEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto sNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto sSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto sFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto sForte = [this]() { return virtualAction({virt::kForte})[0] != 0.; };
    auto sRight = [this](double d) { run(Method::RightClicks, {d, 0.1, 0.}); };

    auto starRatio = [this](bool blue) {
        const double c[6] = {blue ? 240. : 160., blue ? 240. : 220., blue ? 240. : 235.,
                             blue ? 255. : 190., blue ? 255. : 250., 255.};
        return observe(15, "", "",
                       {0., 3840., 2160., 1890., 2010., 25., 20., 1., c[0], c[1], c[2], c[3], c[4],
                        c[5]});
    };
    auto phoebeMiddle = [&]() -> bool {
        if (sLocal(6) != 0.) return true;
        if (sLocal(0) > 0. && starRatio(sLocal(0) == 2.) > 0.25) {
            sSet(6, 1.);
            return true;
        }
        return false;
    };
    auto confession = [this]() {
        return observe(15, "", "",
                       {1., 2560., 1440., 2110., 1236., 107., 107., 0., 250., 176., 124., 255.,
                        186., 134., 0.425, 0.490, 0.}) > 0.15;
    };
    auto getCond = [&]() { return !phoebeMiddle() ? 0 : (confession() ? 1 : 2); };
    auto checkCond = [&](int32_t c) { return c == 0 ? sForte() : (c == 1 ? confession() : false); };
    auto phoebeLand = [&]() {
        waitWith([&]() { return !sFlying(); }, 2., 0.,
                 [this]() {
                     click(false, 0.1);
                     action(Op::Sleep, {0.1});
                 },
                 []() {});
    };
    enum class Prayer { Success, Unavailable, Timeout };
    auto phoebePrayer = [&]() -> Prayer {
        waitForTeam(3., false, true);
        const int32_t cond = getCond();
        if (!checkCond(cond)) return Prayer::Unavailable;
        double start = now();
        const double deadline = start + 10.;
        while (checkCond(cond)) {
            if (now() - start > 2. || now() > deadline) return Prayer::Timeout;
            const bool mouse = (sLocal(0) != 2.);
            if (!mouse) action(Op::CaptureKey, {skill::kResonance});
            holdKeyOrMouse(*this, mouse, [&]() {
                const double down = now();
                while (checkCond(cond) || now() - down < 0.4) {
                    if (now() - down > 1.) break;
                    action(Op::NextFrame);
                }
            });
            if (sFlying()) {
                phoebeLand();
                start = now();
            }
            action(Op::NextFrame);
        }
        sRight(0.05);
        sSet(6, 1.);
        if (sLocal(0) == 2.) {
            for (size_t i = 1; i <= 5; ++i) sSet(i, 0.);
        }
        sSet(1, sLocal(1) + 1.);
        return Prayer::Success;
    };
    auto phoebeHeavy = [&]() -> bool {
        if (phoebePrayer() != Prayer::Unavailable) return false;
        double start = now();
        const double deadline = start + 10.;
        while (sForte()) {
            if (now() - start > 2. || now() > deadline) return false;
            bool flew = false, consumed = false;
            holdKeyOrMouse(*this, true, [&]() {
                const double down = now();
                while (now() - down < 0.5) {
                    if (!sForte()) {
                        consumed = true;
                        return;
                    }
                    flew = sFlying();
                    if (flew) break;
                    action(Op::NextFrame);
                }
            });
            if (consumed) return true;
            if (flew) {
                phoebeLand();
                start = now();
            }
            action(Op::CheckCombat);
            action(Op::NextFrame);
        }
        return true;
    };
    auto phoebeGauge = [&]() {
        const bool one = (sLocal(0) == 1.);
        return observe(15, "", "",
                       {3., 3840., 2160., 1633., 2004., 527., 10., 1., one ? 165. : 190.,
                        one ? 240. : 225., one ? 240. : 225., one ? 195. : 225., 255., 255.,
                        one ? 4. : 2., one ? 9. : 18., one ? 11. : 20., one ? 25. : 50.});
    };
    auto phoebeStarflash = [&]() {
        const double start = now();
        double check = start;
        const int32_t cond = getCond();
        if (!checkCond(cond) && !sForte()) {
            while (!sForte()) {
                if (sFlying()) action(Op::KeeperDodgeQuery);
                click(false, -1.);
                if (now() - start > 5.) return;
                if (now() - check > 1.) {
                    if (checkCond(cond) || phoebeGauge() == 0.) return;
                } else {
                    check = now();
                }
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
            sRight(0.05);
        }
        if (phoebeHeavy()) sSet(2, sLocal(2) + 1.);
    };
    auto phoebeRemaining = [&](bool liber) {
        const double attr = sLocal(0);
        if (attr != 1. && attr != 2.) return;
        const int n = (attr == 1.) ? 4 : 2;
        for (int i = 0; i < n; ++i) {
            if (liber && sLocal(3) < 1. && skillAvailable(skill::kLiberation) && sLib(false)) {
                sSet(3, sLocal(3) + 1.);
            }
            if (phoebeGauge() > 0.) {
                phoebeStarflash();
                action(Op::NextFrame);
            }
        }
    };
    auto phoebeMismatch = [&]() -> bool {
        const double light = starRatio(false);
        const double blue = starRatio(true);
        if (light <= 0.25 && blue <= 0.25) {
            sSet(6, 0.);
            return false;
        }
        const double attr = (light > blue) ? 1. : 2.;
        if (attr != sLocal(0)) {
            const double previous = sLocal(0);
            sSet(0, attr);
            try {
                phoebeRemaining(false);
            } catch (...) {
                try {
                    sSet(0, previous);
                } catch (...) {
                }
                throw;
            }
            sSet(0, previous);
            return true;
        }
        return false;
    };
    auto zaniPhase = [&]() {
        return (sLocal(0) == 2. && truth(Op::Related, {0.})) ? value(Op::Related, {5.}) : -1.;
    };
    auto firstCon = [&]() {
        if (sLocal(7) == 0.) {
            sSet(7, 1.);
            if (!isConFull()) normalAttacks(5., 0.1, 0., false, true);
        }
    };

    setState(21., -1.);
    const double start = now();
    if (sLocal(0) == 0.) {
        const bool found = observe(12, "Zani", "") != 0.;
        action(Op::SetRelated, {1.});
        const bool blue =
            found || (observe(6, "Cartethyia", "") != 0. && observe(6, "Rover", "") != 0.);
        sSet(0, blue ? 2. : 1.);
    }
    if (state(st::kIntro) != 0.) sNorm(1.5);
    else sleep(0.01, true);
    phoebeLibNow();
    if (sLocal(0) == 1.) sEcho(0.);
    if (sFlying()) {
        sNorm(0.1);
        sSwitch();
        return;
    }
    const bool wrong = phoebeMismatch();
    if (sLocal(0) == 2. && truth(Op::Related, {0.})) {
        if (sLocal(6) == 0.) phoebePrayer();
        const double phase = zaniPhase();
        if (value(Op::Related, {6.}) >= 0.9) {
            if (!skillAvailable(skill::kResonance)) {
                if (phase == 0. || value(Op::Related, {7.}) > 3.) {
                    normalAttacks(1., 0.15, 0., false, false);
                }
            } else if (sLocal(7) != 0. && !confession()) {
                sRes(false);
            }
            sSwitch();
            return;
        }
        if (phase == 1.) {
            phoebeRemaining(true);
            sSwitch();
            return;
        }
    }
    const double uiWait = 0.35 - (now() - start);
    if (uiWait > 0. && sLocal(6) != 0. && phoebeGauge() == 0.) sNorm(uiWait);
    const Prayer entered = phoebePrayer();
    action(Op::CheckCombat);
    if ((!wrong || entered == Prayer::Success) && sLocal(6) != 0. && sLib(true)) {
        sSet(3, sLocal(3) + 1.);
        sSet(5, 1.);
        action(Op::CheckCombat);
    }
    if (entered == Prayer::Success || phoebeGauge() > 0.) {
        phoebeStarflash();
        phoebeLibNow();
        if (sLocal(0) == 2. && sLocal(2) < 2. && zaniPhase() != 1.) phoebeStarflash();
    }
    phoebeLibNow();
    if (skillAvailable(skill::kResonance)) {
        if (sLocal(0) == 2.) {
            if (!confession() && sLocal(7) != 0.) {
                const double os = now();
                while (skillAvailable(skill::kResonance)) {
                    action(Op::CheckCombat);
                    if (now() - os > 0.5) break;
                    sendSkill(skill::kResonance, 0.);
                    action(Op::NextFrame);
                }
            }
        } else {
            sRes(true);
        }
        firstCon();
        sSwitch();
        return;
    }
    sNorm(0.1);
    firstCon();
    sSwitch();
}

double RotationRunner::zaniCrisisLeft() const {
    const double t = value(Op::LocalAt, {3.});
    return (t <= 0.) ? 0. : (1.6 - value(Op::Elapsed, {t, 1.}));
}

double RotationRunner::zaniNightfallLeft() const {
    const double t = value(Op::LocalAt, {4.});
    return (t <= 0.) ? 0. : (2.2 - value(Op::Elapsed, {t, 1.}));
}

double RotationRunner::zaniTimeLeft() const {
    if (value(Op::LocalAt, {8.}) == 0. || value(Op::LocalAt, {0.}) <= 0.) return 0.;
    return 20. - elapsed(value(Op::LocalAt, {0.}));
}

bool RotationRunner::zaniPartnerReady() const {
    auto sLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    if (state(st::kCurrent) != 0.) {
        const double ratio =
            observe(15, "", "",
                    {0., 3840., 2160., 1627., 2014., 549., 3., 1., 171., 239., 231., 201., 255., 257.});
        action(Op::SetLocalAt, {1., std::ceil(ratio * 100.) / 100.});
    }
    return sLocal(1) >= sLocal(2) ||
           (truth(Op::Related, {0.}) && value(Op::Related, {8.}) >= 1. && sLocal(1) >= 0.4);
}

void RotationRunner::zaniPerform() const {
    auto sLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto sSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto sRes = [this](bool c) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., 0., 1.})[0] != 0.;
    };
    auto sLib = [this](bool c) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., 0.1, 0., 1.})[0] != 0.;
    };
    auto sEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto sNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto sSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto sFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto sRight = [this](double d) { run(Method::RightClicks, {d, 0.1, 0.}); };

    enum class Outcome { Done, ForteFull, Failed, Interrupted };
    enum class WaitResult { False, True, Interrupted };

    auto notLib = [this]() {
        return observe(16, "target_enemy_long_inner", "", {2560., 1440., 1909., 1274., 48., 48., 0.75}) !=
               0.;
    };
    auto checkLib = [&]() -> bool {
        if (!truth(Op::InTeam)) return sLocal(8) != 0.;
        if (notLib()) sSet(8, 0.);
        else if (observe(16, "target_enemy_long_inner", "",
                         {2560., 1440., 1779., 1273., 51., 49., 0.75}) != 0.)
            sSet(8, 1.);
        return sLocal(8) != 0.;
    };
    auto blazes = [&]() {
        const double ratio = observe(
            15, "", "",
            {0., 3840., 2160., 1627., 2014., 549., 3., 1., 171., 239., 231., 201., 255., 257.});
        sSet(1, std::ceil(ratio * 100.) / 100.);
    };
    auto zGauge = [this]() {
        const double val = observe(
            15, "", "",
            {0., 3840., 2160., 1628., 1997., 555., 6., 1., 156., 222., 239., 196., 255., 255.});
        return std::copysign(std::floor(std::abs(val) * 1000. + 0.5) / 1000., val);
    };
    auto nightfallReady = [this](double th) {
        return observe(15, "", "",
                       {1., 2560., 1440., 1853., 1233., 111., 111., 1., 205., 245., 245., 225.,
                        255., 255., 0.425, 0.490, 0.}) > th;
    };
    auto zWait = [&](auto &&cond, double timeout, auto &&post, auto &&intr, double settle) -> WaitResult {
        if (timeout <= 0.) return WaitResult::False;
        const double start = now();
        double stable = -1.;
        bool once = true;
        while (now() - start < timeout) {
            if (cond()) {
                if (settle == 0.) return WaitResult::True;
                if (stable < 0.) stable = now();
                else if (now() - stable >= settle) return WaitResult::True;
            } else {
                stable = -1.;
            }
            if (intr()) return WaitResult::Interrupted;
            if (once) {
                action(Op::CheckCombat);
                once = false;
            }
            post();
            action(Op::NextFrame);
        }
        return WaitResult::False;
    };
    auto waitForte = [&](double to, bool doClick, bool check, double settle) -> Outcome {
        if (to <= 0.) return Outcome::Done;
        const double start = now();
        double lastCheck = 0., lastVal = -1.;
        const WaitResult wr = zWait(
            [this]() { return truth(Op::Forte, {1.}); }, to,
            [&]() {
                if (doClick) click(false, 0.1);
            },
            [&]() -> bool {
                if (sFlying()) return true;
                const double tNow = now();
                if (check && tNow - start > 0.8 && tNow - lastCheck >= 0.2) {
                    const double val = zGauge();
                    if (lastVal > 0. && val - lastVal < 0.01 && !truth(Op::Forte, {1.})) {
                        sRight(0.05);
                        sSet(7, now());
                        return true;
                    }
                    lastVal = val;
                    lastCheck = tNow;
                }
                return false;
            },
            settle);
        return wr == WaitResult::Interrupted ? Outcome::Interrupted
                                             : (wr == WaitResult::True ? Outcome::ForteFull : Outcome::Done);
    };
    auto waitRes = [&](bool doClick, bool checkTime) {
        zWait([this]() { return value(Op::Highlighted, {skill::kResonance}) != 0.; }, 2.5,
              [&]() {
                  if (doClick) click(false, 0.1);
              },
              [&]() { return checkTime && zaniTimeLeft() < 1.7; }, 0.1);
    };
    auto waitCrisis = [&]() {
        if (zaniCrisisLeft() <= 0.) return;
        if (state(st::kLastResonance) > 0. && elapsed(state(st::kLastResonance)) < 5.) {
            zWait([this]() { return zaniCrisisLeft() <= 0.; }, 2., []() {}, []() { return false; }, 0.);
        } else {
            waitRes(false, false);
        }
    };
    auto defense = [&]() -> Outcome {
        if (truth(Op::Forte, {1.})) return Outcome::ForteFull;
        if (skillAvailable(skill::kResonance)) {
            sRes(false);
            sleep(0.2, true);
            sNorm(0.2);
            return Outcome::Done;
        }
        return Outcome::Failed;
    };
    auto breakthrough = [&]() -> Outcome {
        double chair = 1.2;
        if (sLocal(5) == -1.) {
            Outcome res = defense();
            if (res == Outcome::Failed) {
                res = waitForte(0.3 - (now() - sLocal(7)), false, false, 0.);
                if (res != Outcome::Done) return res;
                holdKeyOrMouse(*this, true, [&]() { res = waitForte(0.6, false, false, 0.); });
                if (res != Outcome::Done) return res;
                chair = 1.15;
                res = waitForte(0.85, true, false, 0.);
                if (res != Outcome::Done) return res;
            } else if (res == Outcome::ForteFull) {
                return res;
            }
        } else {
            chair -= now() - sLocal(5);
            sSet(5, -1.);
        }
        const Outcome res = waitForte(chair, false, false, 0.);
        if (res != Outcome::Done) return res;
        sNorm(0.2);
        return res;
    };
    auto crisisCombo = [&]() -> bool {
        action(Op::CheckCombat);
        if (!truth(Op::Forte, {1.})) {
            Outcome res = breakthrough();
            if (res == Outcome::Done) {
                res = waitForte(2.2, false, true, 0.);
                if (res == Outcome::Done) {
                    sRight(0.05);
                    sSet(7, now());
                }
            }
            if (res != Outcome::ForteFull && !truth(Op::Forte, {1.})) return false;
        }
        const double start = now();
        zWait([this]() { return !truth(Op::Forte, {1.}); }, 1.,
              [this]() { sendSkill(skill::kResonance, 0.); }, []() { return false; }, 0.);
        if (now() - start < 0.35) return false;
        sSet(3, now());
        return true;
    };
    auto lib2 = [&]() {
        double start = now();
        const double deadline = start + 12.;
        bool sendKey = true;
        setFlag(field::kInLiberation, true);
        try {
            while (!notLib()) {
                if (now() > deadline) {
                    action(Op::Interrupted, {25.});
                    throw RotError{kHostError};
                }
                if (now() - start > 6.) {
                    setFlag(field::kInLiberation, false);
                    if (!checkLib()) blazes();
                    return;
                }
                if (value(Op::Highlighted, {skill::kResonance}) == 0.) start = now();
                else if (now() - start > 1.5) sendKey = false;
                if (sendKey) sendSkill(skill::kLiberation, 0.);
                action(Op::NextFrame);
            }
            setFlag(field::kInLiberation, false);
            const double tNow = now();
            if (tNow - start >= 2.25) {
                sSet(6, tNow);
                action(Op::FreezeThreshold, {tNow, tNow - 2.25, 2.25, 0.});
            }
            sSet(8, 0.);
            sSet(1, -1.);
            sSet(0, -1.);
            sSet(9, 0.);
        } catch (...) {
            try {
                setFlag(field::kInLiberation, false);
            } catch (...) {
            }
            throw;
        }
    };
    auto shouldEnd = [&](bool timeOnly) -> bool {
        if (zaniTimeLeft() < 1.7) return true;
        if (timeOnly || nightfallReady(0.15)) return false;
        waitRes(true, true);
        return !truth(Op::Forte, {0.});
    };
    auto nightfall = [&](bool cancel) {
        double start = now();
        if (!nightfallReady(0.15)) {
            while (!nightfallReady(0.15) || now() - start < 1.6) {
                click(false, -1.);
                if (now() - start > 3.5 || sLocal(8) == 0.) return;
                if (shouldEnd(true)) lib2();
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
        }
        sNorm(0.5);
        if (cancel) {
            start = now();
            while (nightfallReady(0.035)) {
                if (now() - start > 2.5) break;
                click(false, -1.);
                action(Op::NextFrame);
            }
            sleep(0.25, false);
            sRight(0.1);
        } else {
            sSet(4, now());
        }
    };
    auto tryLib = [&](bool crisis) -> bool {
        if (crisis) {
            waitCrisis();
            blazes();
        }
        if (skillAvailable(skill::kEcho)) sEcho(0.);
        if (!sLib(true)) return false;
        sSet(3, -1.);
        sSet(9, 1.);
        sSet(8, 1.);
        sSet(0, now());
        checkLib();
        sRight(0.05);
        sNorm(0.15);
        nightfall(true);
        sleep(0.1, true);
        if (truth(Op::Forte, {0.})) nightfall(false);
        return true;
    };

    if (sLocal(2) == -1.) {
        const bool found = observe(12, "Phoebe", "") != 0.;
        action(Op::SetRelated, {1.});
        sSet(2, found ? 0.6 : 0.4);
    }
    run(Method::WaitDown, {1.});
    checkLib();
    if (sLocal(8) != 0.) {
        sSet(9, 1.);
        if (shouldEnd(false)) lib2();
        else nightfall(false);
        sSwitch();
        return;
    }
    sSet(9, 0.);
    action(Op::BreakF, {0.});
    sSet(3, -1.);
    blazes();
    const bool full = truth(Op::Forte, {1.});
    double avail = value(Op::Highlighted, {skill::kResonance}) > 0.05 ? 1. : 0.;
    bool lib = skillAvailable(skill::kLiberation);
    if (state(st::kIntro) != 0. && sLocal(1) >= 1. && !lib) {
        sleep(0.2, false);
        lib = skillAvailable(skill::kLiberation);
        avail = value(Op::Highlighted, {skill::kResonance}) > 0.05 ? 1. : 0.;
    }
    const double predicted = sLocal(1) + 0.1;
    if (sLocal(1) >= 1. && lib) {
        if (!tryLib(false)) {
            sleep(0.1, true);
            tryLib(false);
        }
        sSwitch();
        return;
    }
    if (full) {
        if (crisisCombo() && predicted >= sLocal(2) && skillAvailable(skill::kLiberation)) {
            tryLib(true);
        }
        sSwitch();
        return;
    }
    if (avail != 0.) {
        if (crisisCombo() && sLocal(1) >= sLocal(2) && skillAvailable(skill::kLiberation)) {
            tryLib(true);
        }
        sSwitch();
        return;
    }
    run(Method::NormalUntilSwitch);
    sSwitch();
}

// gauges.rs
void RotationRunner::gaugePerform(int32_t kind) const {
    auto gLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto gSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto gRes = [this](bool c) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., 0., 1.})[0] != 0.;
    };
    auto gLib = [this](double w) {
        return virtualAction({virt::kLiberation, -1., 0., w, 0., 1.})[0] != 0.;
    };
    auto gEcho = [this](double to) { return virtualAction({virt::kEcho, 0., 0., to})[0] != 0.; };
    auto gNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto gSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto gFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto gForte = [this]() { return virtualAction({virt::kForte})[0] != 0.; };
    auto gRelated = [this](double f) { return truth(Op::Related, {f}); };
    auto gLong = [this](int32_t v) { return run(Method::LongAction, {double(v)})[0] != 0.; };

    switch (kind) {
    case 0: {
        auto zhezhiBlue = [this]() {
            return observe(3, "", "",
                           {5120., 2880., 2242., 2664., 58., 26., 244., 244., 244., 1.}) > 0.3;
        };
        auto zhezhiGauge = [&]() {
            const double g = observe(10, "", "",
                                     {5120., 2880., 2164., 2675., 736., 10., 235., 240., 185., 255.,
                                      255., 215., 3., 12., 14., 100.});
            gSet(1, g);
            return g;
        };
        auto zhezhiConLock = [&]() {
            return gRelated(1.) || currentCon() < 0.6 || (isConFull() && !gRelated(1.));
        };
        auto untilNotBlue = [&]() {
            const double start = now();
            while (!zhezhiBlue()) {
                if (now() - start > 0.3) break;
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
            double jump = now() + 0.4;
            action(Op::Mouse, {1.});
            try {
                while (skillAvailable(skill::kResonance) && zhezhiBlue()) {
                    sendSkill(skill::kResonance, 0.);
                    if (needFastPerform() && now() - start > 1.1) break;
                    if (isConFull() && (!gRelated(0.) || zhezhiConLock())) break;
                    if (now() - start > 4.) break;
                    if (now() > jump) {
                        action(Op::Tap, {3., 0.01, -1., 0.01});
                        jump += 0.4;
                    }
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
            action(Op::Mouse, {0.});
        };
        if (gRelated(0.)) {
            if (state(st::kIntro) != 0.) gNorm(1.3);
            if (gFlying()) {
                waitWith([&]() { return !gFlying(); }, 1.2, 0.,
                         [this]() { click(false, 0.1); }, []() {});
                run(Method::RightClicks, {0.05, 0.1, 0.});
            }
            if (!zhezhiBlue() && zhezhiGauge() < 3. && !(isConFull() && gRelated(1.))) {
                gNorm(1.4);
                if (!gRelated(1.)) {
                    gSwitch();
                    return;
                }
            }
            if (!zhezhiBlue() && skillAvailable(skill::kResonance) && zhezhiGauge() > 1. &&
                !(isConFull() && gRelated(1.))) {
                if (zhezhiConLock() && gLib(0.1)) sleep(0.2, true);
                gRes(true);
                gNorm(0.8);
            }
            if (zhezhiConLock() && zhezhiBlue() && skillAvailable(skill::kResonance)) {
                untilNotBlue();
                if (zhezhiConLock() && gLib(0.5)) sleep(0.2, true);
                else if (skillAvailable(skill::kEcho)) run(Method::RightClicks, {0.05, 0.1, 0.});
            }
            gEcho(2.);
            gSwitch();
            return;
        }
        if (state(st::kIntro) != 0.) gNorm(1.5);
        gLib(0.1);
        if ((gLocal(0) != 0. || zhezhiBlue()) && skillAvailable(skill::kResonance)) {
            gSet(0, 0.);
            untilNotBlue();
            gSwitch();
            return;
        }
        if (skillAvailable(skill::kResonance) && gForte()) {
            gRes(true);
            gNorm(0.8);
            gSet(0, 1.);
            gSwitch();
            return;
        }
        if (!gEcho(1.)) gNorm(0.1);
        gSwitch();
        break;
    }
    case 1: {
        auto lupaGauge = [&]() -> double {
            if (!gForte()) return 0.;
            return observe(10, "", "",
                           {3840., 2160., 1633., 2004., 527., 12., 75., 75., 235., 105., 105.,
                            255., 2., 19., 21., 400.});
        };
        auto wolfRes = [&](double to) -> bool {
            const double start = now();
            bool clicked = false;
            for (;;) {
                if (!(gLocal(0) != 0. && now() - start < 0.2) &&
                    !feature("lupa_wolf_icon2", 0.85)) {
                    break;
                }
                sendSkill(skill::kResonance, 0.);
                clicked = true;
                if (now() - start > to) break;
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
            if (clicked) {
                setState(st::kLastLiberation, -1.);
                gSet(0, 0.);
                sleep(1.2, true);
            }
            return clicked;
        };
        auto lupaConsume = [&](bool outro) {
            if (gFlying()) {
                waitWith([&]() { return !gForte(); }, 2., 0.,
                         [this]() { click(false, 0.1); }, []() {});
            } else {
                heavyAttack(0.6);
                waitWith([&]() { return !gForte(); }, 1.4, 0.,
                         [this]() { click(false, 0.1); }, []() {});
            }
            if (!gForte()) gSet(0, 1.);
            if (outro) {
                waitWith([this]() { return feature("lupa_wolf_icon2", 0.85); }, 0.5, 0., []() {},
                         []() {});
                wolfRes(1.);
            }
        };
        bool outro = false;
        if (state(st::kIntro) != 0.) {
            gNorm(1.);
            outro = observe(5, "chang_changli", "") != 0.;
        }
        gEcho(0.);
        if (wolfRes(1.) && !outro) {
            gSwitch();
            return;
        }
        if (lupaGauge() == 2. && !feature("lupa_wolf_icon2", 0.85)) {
            lupaConsume(outro);
            if (!outro) {
                gSwitch();
                return;
            }
        }
        if (value(Op::Highlighted, {skill::kResonance}) > 0.05 && gRes(true)) {
            setState(st::kLastLiberation, -1.);
            if (skillAvailable(skill::kLiberation)) {
                run(Method::WaitDown, {1.});
            } else {
                gSwitch();
                return;
            }
        }
        action(Op::BreakF, {0.});
        if ((outro || !needFastPerform()) && gLib(0.1)) {
            gNorm(0.3);
            if (outro) gNorm(1.);
            else {
                gSwitch();
                return;
            }
        }
        if (elapsed(state(st::kLastLiberation)) < 12.) {
            const double start = now();
            bool doClick = false;
            while (now() - start <= 4.) {
                if (doClick) click(false, -1.);
                else action(Op::Tap, {3., 0.01, -1., 0.01});
                doClick = !doClick;
                if (lupaGauge() == 2.) break;
                action(Op::CheckCombat);
                action(Op::NextFrame);
            }
            lupaConsume(outro);
            gSwitch();
            return;
        }
        gNorm(0.1);
        gSwitch();
        break;
    }
    case 2: ciacconaPerform(); break;
    case 3:
        if (state(st::kIntro) != 0.) gNorm(1.);
        if (gLong(1) && value(Op::Cooldown, {skill::kLiberation, -1.}) <= 3.5) hiyukiStandard();
        if (gLong(2) &&
            (hiyukiPerformLib() || (skillAvailable(skill::kLiberation) && hiyukiHoldLib()))) {
            sleep(0.5, true);
        }
        gSwitch();
        break;
    default: throw RotError{kInvalidAction};
    }
}

double RotationRunner::gaugePriority(const double *args) const {
    auto gLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto gRelated = [this](double f) { return truth(Op::Related, {f}); };
    switch (static_cast<int32_t>(args[0])) {
    case 0:
        if (gRelated(0.) && gRelated(1.)) return 400.;
        break;
    case 1:
        if (elapsed(state(st::kLastLiberation)) < 12. ||
            (args[1] != 0. && args[2] != 0. && args[3] != 0.)) {
            return 400.;
        }
        break;
    case 2:
        if (gLocal(0) == 2. && gLocal(1) != 0. && elapsed(state(st::kLastLiberation)) < 20.) return 0.;
        if (gLocal(0) == 3. && gLocal(1) != 0. &&
            (elapsed(state(st::kLastLiberation)) < 8. || !gRelated(2.))) {
            return 0.;
        }
        break;
    case 3:
        if (args[1] != 0. && args[2] != 0. && args[3] != 0.) return 400.;
        break;
    default: throw RotError{kInvalidAction};
    }
    return truth(Op::HealerLocked) ? 0. : 200.;
}

double RotationRunner::gaugeLifecycle(const double *args) const {
    auto gLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto gSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    const int32_t k0 = static_cast<int32_t>(args[0]);
    const int32_t k1 = static_cast<int32_t>(args[1]);
    if (k0 == 0 && k1 == 0) {
        run(Method::ResetState);
        gSet(0, 0.);
        action(Op::SetRelated, {0.});
        gSet(1, 0.);
    } else if (k0 == 0 && k1 == 1) {
        gSet(1, 0.);
    } else if (k0 == 0 && k1 == 2) {
        const bool blue = state(st::kCurrent) != 0. &&
                          observe(3, "", "",
                                  {5120., 2880., 2242., 2664., 58., 26., 244., 244., 244., 1.}) >
                              0.3;
        return (blue || run(Method::Available, {skill::kResonance, 0., 1.})[0] != 0.) ? 1. : 0.;
    } else if (k0 == 1 && k1 == 0) {
        run(Method::ResetState);
        gSet(0, 0.);
    } else if (k0 == 1 && k1 == 4) {
        setState(19., 0.);
    } else if (k0 == 2 && k1 == 0) {
        run(Method::ResetState);
        gSet(0, 0.);
        action(Op::SetRelated, {0.});
        gSet(2, 0.);
    } else if (k0 == 2 && k1 == 1) {
        gSet(2, 0.);
        action(Op::BaseSwitchOut, {args[2]});
    } else if (k0 == 2 && k1 == 2) {
        return (elapsed(state(st::kLastLiberation)) < 2.) ? 1. : 0.;
    } else if (k0 == 2 && k1 == 3) {
        return 0.;
    } else if (k0 == 2 && k1 == 4) {
        setState(st::kIntroMotion, 0.73);
    } else if (k0 == 2 && k1 == 5) {
        if (gLocal(2) != 0.) {
            gSet(2, 0.);
            switchOther(false);
        }
    } else if (k0 == 2 && k1 == 6) {
        if (isConFull()) gSet(3, now());
        action(Op::BaseSwitch, {args[2], args[3]});
    } else if (k0 == 2 && k1 == 7) {
        return (elapsed(gLocal(3)) < 30.) ? 1. : 0.;
    } else if (k0 == 3 && k1 == 1) {
        action(Op::BaseSwitchOut, {args[2]});
        gSet(0, 0.);
    } else {
        throw RotError{kInvalidAction};
    }
    return 0.;
}

void RotationRunner::gaugeSend(const double *args) const {
    if (args[0] == skill::kLiberation) action(Op::SetLocalAt, {2., 1.});
    run(Method::Send, {args[0], args[1], args[2], args[3]});
}

void RotationRunner::ciacconaPerform() const {
    auto gLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto gSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto gFlying = [this]() { return virtualAction({virt::kFlying})[0] != 0.; };
    auto ciacconaGauge = [this]() -> double {
        if (truth(Op::Forte, {0.})) return 3.;
        return observe(10, "", "",
                       {3840., 2160., 1612., 1987., 576., 21., 180., 240., 70., 210., 255., 100., 3.,
                        0., 0., 0.2});
    };

    gSet(1, 0.);
    bool wait = false, jump = true;
    if (gLocal(0) == 0.) {
        const size_t size = static_cast<size_t>(value(Op::LoadParty));
        bool decided = false;
        for (size_t i = 0; i < size; ++i) {
            if (partyField(i, 0.) != 0.) {
                if (observe(9, "Cartethyia", "", {double(i)}) != 0.) {
                    action(Op::SelectParty, {double(i)});
                    action(Op::SetRelated, {1.});
                    gSet(0, 3.);
                    decided = true;
                    break;
                }
                if (observe(9, "Phoebe", "", {double(i)}) != 0. ||
                    observe(9, "Zani", "", {double(i)}) != 0.) {
                    gSet(0, 2.);
                    decided = true;
                    break;
                }
            }
        }
        if (!decided) gSet(0, 1.);
    }
    if (state(st::kIntro) != 0.) {
        normalAttacks(0.8, 0.1, 0., false, false);
        normalAttacks(0.7, 0.1, 0., false, false);
    }
    if (value(Op::Highlighted, {skill::kEcho}) < 0.22) virtualAction({virt::kEcho, 0., 0., 0.});
    if (state(st::kIntro) == 0. && !truth(Op::Forte, {0.})) {
        const double start = now();
        bool doClick = true;
        while (now() - start <= 0.4) {
            if (doClick) click(false, -1.);
            else action(Op::Tap, {3., 0.01, -1., 0.01});
            doClick = !doClick;
            action(Op::CheckCombat);
            action(Op::NextFrame);
        }
        waitWith([&]() { return !gFlying(); }, 1.2, 0., [this]() { click(false, 0.1); }, []() {});
        normalAttacks(0.2, 0.1, 0., false, false);
    }
    if (virtualAction({virt::kResonance, 0., 0., 1., 0., 0., 1.})[0] != 0.) {
        jump = false;
        wait = true;
    }
    if (ciacconaGauge() >= 3.) {
        if (jump) {
            const double start = now();
            while (!gFlying()) {
                action(Op::Tap, {3., 0.01, -1., 0.01});
                if (now() - start > 0.3) break;
                action(Op::NextFrame);
            }
        }
        run(Method::HeavyForteKind, {0.});
        wait = true;
    }
    if (skillAvailable(skill::kLiberation)) {
        if (wait) sleep(0.4, true);
        if (virtualAction({virt::kLiberation, -1., 0., 0.1, 0., 1.})[0] != 0.) {
            gSet(1, 1.);
            if (gLocal(0) == 2.) {
                const double start = now();
                while (now() - start < 0.6) action(Op::Tap, {0., 0., -1., 0.01});
            }
        }
    }
    if (gLocal(1) == 0. && value(Op::Highlighted, {skill::kEcho}) > 0.25) {
        virtualAction({virt::kEcho, 0., 0., 1.});
    }
    virtualAction({virt::kSwitch, 0., 0.});
}

bool RotationRunner::hiyukiHoldLib() const {
    if (!flag(field::kUseLiberation)) return false;
    const double start = now();
    double last = 0.;
    auto hiyukiKey = [this](bool down) {
        action(Op::CaptureKey, {skill::kLiberation});
        action(Op::Key, {down ? 1. : 0.});
    };
    try {
        while (truth(Op::InTeam) &&
               (skillAvailable(skill::kLiberation) ||
                value(Op::Cooldown, {skill::kLiberation, -1.}) <= 1.5) &&
               now() - start < 8.) {
            if (now() - start > last) {
                hiyukiKey(true);
                last += 0.2;
            }
            sleep(0.05, true);
        }
        setFlag(field::kInLiberation, true);
        hiyukiKey(false);
        waitForTeam(3., false, true);
        setFlag(field::kInLiberation, false);
    } catch (...) {
        try {
            setFlag(field::kInLiberation, false);
        } catch (...) {
        }
        try {
            hiyukiKey(false);
        } catch (...) {
        }
        throw;
    }
    const double duration = now() - start;
    const double freezeNow = now();
    action(Op::FreezeAdd, {freezeNow, start, duration});
    return true;
}

void RotationRunner::hiyukiStandard() const {
    const double timeout =
        (state(st::kIntro) != 0. && observe(5, "char_linnai", "") != 0.) ? 18. : 16.;
    while (run(Method::LongAction, {1.})[0] != 0. && elapsed(state(st::kLastPerform)) < timeout) {
        virtualAction({virt::kEcho, 0., 0., 0.});
        virtualAction({virt::kResonance, 0., 0., 0., 0., 0., 1.});
        if (skillAvailable(skill::kLiberation) &&
            virtualAction({virt::kLiberation, -1., 0., 0.1, 0., 1.})[0] != 0.) {
            return;
        }
        if (truth(Op::Forte, {0.})) {
            click(true, -1.);
            run(Method::HeavyForteKind, {0.});
            waitWith([this]() { return skillAvailable(skill::kLiberation); }, 16., 0.,
                     [this]() { click(false, 0.1); }, []() {});
            if (virtualAction({virt::kLiberation, -1., 0., 0.1, 0., 1.})[0] != 0.) return;
        } else {
            click(false, 0.1);
        }
        sleep(0.05, true);
    }
}

bool RotationRunner::hiyukiPerformLib() const {
    auto gLocal = [this](size_t i) { return value(Op::LocalAt, {double(i)}); };
    auto gSet = [this](size_t i, double v) { action(Op::SetLocalAt, {double(i), v}); };
    auto gLong2 = [this]() { return run(Method::LongAction, {2.})[0] != 0.; };
    auto heavyReady = [this]() { return feature("hiyuki_lib_forte", 0.7); };
    auto hiyukiLocked = [&]() {
        return waitWith(gLong2, 2., 0., [this]() { click(false, -1.); }, []() {});
    };

    const double start = now();
    const double timeout =
        (state(st::kIntro) != 0. && observe(5, "char_linnai", "") != 0.) ? 18. : 16.;
    while (gLong2() && elapsed(start) < timeout) {
        action(Op::BreakF, {0.});
        virtualAction({virt::kEcho, 0., 0., 0.});
        heavyReady();
        const bool timed = (elapsed(start) >= timeout - 0.5);
        if (skillAvailable(skill::kLiberation) && (gLocal(0) >= 4. || timed) && hiyukiHoldLib()) {
            gSet(0, 0.);
            return true;
        }
        if (virtualAction({virt::kResonance, 0., 0., 0., 0., 0., 1.})[0] != 0.) {
            if (timed) break;
            normalAttacks(0.3, 0.1, 0., false, false);
        } else if (heavyReady()) {
            if (timed) break;
            if (hiyukiLocked()) heavyForte(heavyReady);
            if (waitWith([this]() { return skillAvailable(skill::kLiberation); }, 0.5, 0.,
                         [this]() { click(false, -1.); }, []() {}) &&
                hiyukiLocked() && hiyukiHoldLib()) {
                gSet(0, 0.);
                return true;
            }
            gSet(0, gLocal(0) + 1.);
            sleep(0.1, true);
        } else if (feature("hiyuki_left", 0.5)) {
            waitWith([this]() { return !feature("hiyuki_left", 0.5); }, 3., 0.,
                     [this]() { click(false, -1.); }, []() {});
            if (timed) break;
            sleep(0.1, true);
        } else if (feature("hiyuki_right", 0.5)) {
            click(true, 1.);
            sleep(0.1, true);
        } else {
            click(false, -1.);
        }
        sleep(0.05, true);
    }
    if (skillAvailable(skill::kLiberation) && hiyukiHoldLib()) {
        gSet(0, 0.);
        return true;
    }
    return false;
}

} // namespace okww::rust::cpp_rot
