#include "rotation_cpp_common.hpp"

#include <algorithm>
#include <cmath>

namespace okww::rust::cpp_rot {

namespace {

size_t expectedArgCount(Method m) {
    switch (m) {
    case Method::Wait: return 2;
    case Method::DefaultPerform: return 0;
    case Method::Sleep: return 2;
    case Method::Available: return 3;
    case Method::Resonance: return 6;
    case Method::Liberation: return 5;
    case Method::CurrentCon: return 0;
    case Method::Flying: return 0;
    case Method::Echo: return 2;
    case Method::HeavyAttack: return 1;
    case Method::CycleSleep: return 1;
    case Method::NormalAttack: return 0;
    case Method::NormalUntilSwitch: return 0;
    case Method::WaitDown: return 1;
    case Method::WaitIntro: return 2;
    case Method::Down: return 0;
    case Method::HeavyForte: return 0;
    case Method::SwitchNext: return 2;
    case Method::ResetState: return 0;
    case Method::RepeatedKey: return 2;
    case Method::Record: return 1;
    case Method::NormalAttacks: return 5;
    case Method::RightClicks: return 3;
    case Method::Perform: return 0;
    case Method::Send: return 4;
    case Method::SwitchPriority: return 0;
    case Method::AllBuffs: return 0;
    case Method::NeedFastPerform: return 0;
    case Method::SwitchOther: return 1;
    case Method::FindCharacter: return 0;
    case Method::OutroSource: return 0;
    case Method::LongAction: return 1;
    case Method::ShoreKeeperDodge: return 0;
    case Method::HeavyForteKind: return 1;
    case Method::Initialize: return 0;
    case Method::BasicPerform: return 1;
    case Method::VerinaPriority: return 3;
    case Method::AdditionalPerform: return 1;
    case Method::SuomingUpdateRole: return 0;
    case Method::ExtendedPerform: return 1;
    case Method::ExtendedPriority: return 4;
    case Method::ExtendedSwitchNext: return 3;
    case Method::KeeperDodge: return 0;
    case Method::KeeperSkipCheck: return 0;
    case Method::EncoreSwitchOut: return 1;
    case Method::StatefulPerform: return 1;
    case Method::StatefulPriority: return 4;
    case Method::StatefulInitialize: return 1;
    case Method::DeniaPhase: return 1;
    case Method::DeniaReset: return 0;
    case Method::StatefulLifecycle: return 3;
    case Method::AdvancedPerform: return 1;
    case Method::AdvancedPriority: return 4;
    case Method::AdvancedLifecycle: return 3;
    case Method::GaugePerform: return 1;
    case Method::GaugePriority: return 4;
    case Method::GaugeLifecycle: return 4;
    case Method::GaugeSend: return 4;
    case Method::FormsPerform: return 1;
    case Method::FormsPriority: return 4;
    case Method::FormsLifecycle: return 4;
    case Method::FormsResonance: return 6;
    case Method::FormsLiberation: return 5;
    case Method::SpectroPerform: return 1;
    case Method::SpectroPriority: return 4;
    case Method::SpectroLifecycle: return 4;
    case Method::LilyPerform: return 0;
    case Method::LilySkipCheck: return 0;
    case Method::LilyLiberationReady: return 0;
    default: throw RotError{kInvalidAction};
    }
}

} // namespace

bool RotationRunner::allBuffs() const {
    if (state(st::kIntro) == 0.) return false;
    const size_t size = static_cast<size_t>(value(Op::LoadParty));
    int count = 0;
    for (size_t i = 0; i < size; ++i) {
        if (partyField(i, 0.) != 0. && partyField(i, 1.) == 0.) {
            ++count;
            if (partyField(i, 5.) <= 0. || partyField(i, 6.) == 0.) return false;
        }
    }
    return count == 2;
}

bool RotationRunner::needFastPerform() const {
    const size_t size = static_cast<size_t>(value(Op::LoadParty));
    for (size_t i = 0; i < size; ++i) {
        if (partyField(i, 0.) != 0. && partyField(i, 7.) != 0.) {
            action(Op::SelectParty, {double(i)});
            break;
        }
    }
    for (size_t i = 0; i < size; ++i) {
        if (partyField(i, 0.) != 0. && partyField(i, 9.) == 0. &&
            value(Op::PartyPriority, {double(i)}) >= 400.) {
            return true;
        }
    }
    return false;
}

void RotationRunner::switchOther(bool allowAutoCombat) const {
    const size_t size = static_cast<size_t>(value(Op::LoadParty));
    if (size == 0 || (flag(5.) && !allowAutoCombat)) return;
    int64_t target = (static_cast<int64_t>(state(st::kIndex)) + 1) % static_cast<int64_t>(size);
    for (size_t i = 0; i < size; ++i) {
        if (partyField(i, 0.) != 0. && partyField(i, 1.) == 0. && partyField(i, 2.) == 2.) {
            target = static_cast<int64_t>(partyField(i, 3.));
            break;
        }
    }
    const double start = now();
    while (now() - start < 6.) {
        const double index = value(Op::PartyIndex);
        if (truth(Op::InTeam) && index != state(st::kIndex)) {
            for (size_t i = 0; i < size; ++i) {
                if (partyField(i, 0.) != 0.) {
                    const bool current = (partyField(i, 3.) == index);
                    action(Op::PartySetCurrent, {double(i), current ? 1. : 0.});
                }
            }
            break;
        }
        action(Op::TapSlot, {double(target)});
        sleep(0.2, false);
    }
}

bool RotationRunner::findCharacter() const {
    const size_t size = static_cast<size_t>(value(Op::LoadParty));
    for (size_t i = 0; i < size; ++i) {
        if (partyField(i, 0.) != 0. && partyField(i, 8.) != 0.) {
            action(Op::SelectParty, {double(i)});
            return true;
        }
    }
    return false;
}

void RotationRunner::outroSource() const {
    if (state(st::kIntro) == 0.) return;
    const size_t size = static_cast<size_t>(value(Op::LoadParty));
    double latest = 0.;
    for (size_t i = 0; i < size; ++i) {
        if (partyField(i, 0.) != 0. && partyField(i, 1.) == 0. && partyField(i, 4.) > latest) {
            latest = partyField(i, 4.);
            action(Op::SelectParty, {double(i)});
        }
    }
}

std::array<double, 3> RotationRunner::resonance(const double *o) const {
    const double postSleep = o[0];
    const bool animation = (o[1] != 0.);
    const bool sendClick = (o[2] != 0.);
    const double minimum = o[3];
    const bool clickF = (o[5] != 0.);
    double timeout = (o[4] == 0.) ? 15. : o[4];
    double lastClick = 0., clickTime = 0., animationStart = 0., lastF = 0.;
    bool lastWasSkill = false, clicked = false;
    const double start = now();
    try {
        for (;;) {
            if (now() - start > timeout || (flag(field::kInLiberation) && now() - start > 6.)) break;
            if (animation) {
                if (!truth(Op::InTeam)) {
                    setFlag(field::kInLiberation, true);
                    const double tNow = now();
                    if (animationStart == 0.) animationStart = tNow;
                    timeout = 15.;
                    if (tNow - clickTime > 6.) setFlag(field::kInLiberation, false);
                    if (clickF && tNow - animationStart >= minimum && tNow - lastF >= 0.1) {
                        action(Op::Tap, {1., 0., -1., 0.01});
                        lastF = tNow;
                    }
                    action(Op::NextFrame);
                    action(Op::CheckCombat);
                    continue;
                } else if (flag(field::kInLiberation)) {
                    break;
                }
            }
            action(Op::CheckCombat);
            const double tNow = now();
            if (!skillAvailable(skill::kResonance) && (!animation || tNow - start > minimum)) break;
            if (o[4] == 0. && !animation && clicked && tNow - clickTime >= 0.8) break;
            const double clickInterval = (!animation && clicked) ? 0.35 : 0.1;
            if (tNow - lastClick > clickInterval) {
                if (sendClick && lastWasSkill) {
                    click(false, -1.);
                    lastWasSkill = false;
                    lastClick = tNow;
                    continue;
                }
                if (skillAvailable(skill::kResonance)) {
                    if (clickTime == 0.) {
                        clicked = true;
                        clickTime = tNow;
                        record(skill::kResonance);
                    }
                    lastWasSkill = true;
                    sendSkill(skill::kResonance, 0.);
                    if (animation) sleep(0.2, false);
                }
                lastClick = tNow;
            }
            action(Op::NextFrame);
        }
        setFlag(field::kInLiberation, false);
        if (clicked) sleep(postSleep, true);
        const double duration = (clickTime != 0.) ? (now() - clickTime) : 0.;
        const bool animated = (animationStart > 0.);
        if (animated) {
            const double animDur = now() - animationStart;
            const double freezeNow = now();
            action(Op::FreezeAdd, {freezeNow, clickTime, animDur});
        }
        return {clicked ? 1. : 0., duration, animated ? 1. : 0.};
    } catch (...) {
        try {
            setFlag(field::kInLiberation, false);
        } catch (...) {
        }
        throw;
    }
}

bool RotationRunner::echo(const double *o) const {
    const double duration = o[0];
    const double timeout = o[2];
    if (timeout == 0. && skillAvailable(skill::kEcho)) {
        sendSkill(skill::kEcho, 0.);
        record(skill::kEcho);
        return true;
    }
    if (flag(field::kOpenWorld) && state(st::kElement) == 2.) return false;
    if (truth(Op::HasCd, {skill::kEcho, -1.})) return false;
    bool clicked = false;
    const double start = now();
    double lastClick = 0.;
    for (;;) {
        const double tNow = now();
        if (tNow - start > timeout + duration) return false;
        if (!skillAvailable(skill::kEcho) && (duration == 0. || !clicked)) break;
        if (duration > 0. && start != 0. && tNow - start > duration) break;
        if (tNow - lastClick > 0.1) {
            if (!clicked) {
                record(skill::kEcho);
                clicked = true;
            }
            sendSkill(skill::kEcho, 0.);
            lastClick = tNow;
        }
        if (tNow - start > 15.) {
            action(Op::SkillFailed);
            break;
        }
        action(Op::NextFrame);
    }
    return clicked;
}

bool RotationRunner::liberation(const double *o) const {
    const double conLess = o[0];
    const bool sendClick = (o[1] != 0.);
    const double waitReady = o[2];
    const double minimum = o[3];
    const bool clickF = (o[4] != 0.);
    if (!flag(field::kUseLiberation) || (conLess > 0. && currentCon() > conLess)) return false;
    double start = now();
    double lastClick = 0.;
    bool clicked = false;
    try {
        if (!flag(field::kInLiberation)) {
            while (skillAvailable(skill::kLiberation)) {
                if (clicked && !truth(Op::InTeam)) break;
                if (sendClick) click(false, 0.1);
                const double tNow = now();
                if (tNow - lastClick > 0.1) {
                    sendSkill(skill::kLiberation, 0.);
                    clicked = true;
                    lastClick = tNow;
                }
                if (now() - start > 15.) {
                    action(Op::SkillFailed);
                    action(Op::Interrupted, {0.});
                    throw RotError{kHostError};
                }
                action(Op::NextFrame);
            }
            if (clicked) {
                const bool value = waitForTeam(0.4, sendClick, false);
                setFlag(field::kInLiberation, value);
                if (!value) return false;
            } else {
                start = now();
                while (!truth(Op::HasCd, {skill::kLiberation, -1.}) && now() - start < waitReady) {
                    sendSkill(skill::kLiberation, 0.05);
                    if (waitForTeam(0.1, false, false)) setFlag(field::kInLiberation, true);
                }
                if (!flag(field::kInLiberation)) return false;
            }
        }
        start = now();
        double lastF = 0.;
        while (!truth(Op::InTeam)) {
            setFlag(field::kInLiberation, true);
            clicked = true;
            if (sendClick) click(false, 0.1);
            const double tNow = now();
            if (clickF && tNow - start >= minimum && tNow - lastF >= 0.1) {
                action(Op::Tap, {1., 0., -1., 0.01});
                lastF = tNow;
            }
            if (tNow - start > 7.) {
                action(Op::Interrupted, {1.});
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

std::array<double, 3> RotationRunner::run(int32_t methodId, const double *args,
                                          size_t argCount) const {
    const Method method = static_cast<Method>(methodId);
    if (argCount != expectedArgCount(method)) throw RotError{kInvalidAction};
    double v = 0.;
    switch (method) {
    case Method::Wait: v = wait(args[0], args[1]) ? 1. : 0.; break;
    case Method::DefaultPerform:
        virtualAction({virt::kIntro, 1.2, 1.});
        virtualAction({virt::kEcho, 0., 0., 0.});
        virtualAction({virt::kLiberation, -1., 0., 0.1, 0., 1.});
        if (virtualAction({virt::kResonance, 0., 0., 1., 0., 0., 1.})[0] == 0.) {
            virtualAction({virt::kHeavyForte, 0.});
        }
        virtualAction({virt::kSwitch, 0., 0.});
        break;
    case Method::Sleep: sleep(args[0], args[1] != 0.); break;
    case Method::Available:
        if (state(st::kCurrent) != 0.) {
            v = value(Op::Available, {args[0], -1., args[1], args[2]});
        } else {
            v = !truth(Op::HasCd, {args[0], -2.}) ? 1. : 0.;
        }
        break;
    case Method::Resonance: return resonance(args);
    case Method::Liberation: v = liberation(args) ? 1. : 0.; break;
    case Method::CurrentCon: v = currentCon(); break;
    case Method::Flying:
        v = (flag(field::kLevitator) && value(Op::LevitatorWhite) < 0.1) ? 1. : 0.;
        break;
    case Method::Echo: {
        const double echoArgs[3] = {args[0], 0., args[1]};
        v = echo(echoArgs) ? 1. : 0.;
        break;
    }
    case Method::HeavyAttack: heavyAttack(args[0]); break;
    case Method::CycleSleep: {
        const double remaining = args[0] - (now() - state(st::kCycleStart));
        action(Op::CheckBreak);
        sleep(remaining, true);
        break;
    }
    case Method::NormalAttack:
        action(Op::CheckCombat);
        click(false, -1.);
        break;
    case Method::NormalUntilSwitch:
        click(false, -1.);
        while (elapsed(state(st::kLastPerform)) < 1.1) click(false, 0.1);
        break;
    case Method::WaitDown: {
        const bool doClick = (args[0] != 0.);
        if (!flag(field::kLevitator) && state(st::kIntro) != 0.) {
            const double motion = state(st::kIntroMotion);
            if (doClick) {
                virtualAction({virt::kNormalAttacks, motion, 0.1, 0., 0., 0.});
            } else {
                sleep(motion, true);
            }
        } else {
            const double start = now();
            while (virtualAction({virt::kFlying})[0] != 0. && now() - start < 2.5) {
                if (doClick) click(false, 0.2);
                else sleep(0.2, true);
                action(Op::NextFrame);
            }
        }
        break;
    }
    case Method::WaitIntro:
        if (state(st::kIntro) != 0.) {
            if (args[0] < 0. || !std::isfinite(args[0])) throw RotError{kInvalidWait};
            const double deadline = now() + (args[0] == 0. ? 10. : args[0]);
            for (;;) {
                action(Op::NextFrame);
                if (virtualAction({virt::kDown})[0] != 0.) break;
                if (args[1] != 0.) click(false, 0.1);
                if (now() > deadline) break;
            }
        }
        break;
    case Method::Down:
        v = ((value(Op::Highlighted, {skill::kResonance}) > 0. &&
              !truth(Op::HasCd, {skill::kResonance, -1.})) ||
             (value(Op::Highlighted, {skill::kLiberation}) > 0. &&
              !truth(Op::HasCd, {skill::kLiberation, -1.})))
                ? 1.
                : 0.;
        break;
    case Method::HeavyForte:
        v = heavyForte([this]() { return truth(Op::Condition); }) ? 1. : 0.;
        break;
    case Method::SwitchNext: {
        virtualAction({virt::kForte});
        setState(st::kIntro, 0.);
        setState(st::kSubIntro, 0.);
        const bool ready = skillAvailable(skill::kLiberation);
        setState(st::kLiberationReady, ready ? 1. : 0.);
        if (state(st::kToolbox) != 0.) {
            action(Op::Tap, {2., 0., -1., 0.01});
            setState(st::kToolbox, 0.);
        }
        action(Op::Switch, {args[0], args[1]});
        break;
    }
    case Method::ResetState:
        setState(st::kIntro, 0.);
        setState(st::kSubIntro, 0.);
        setState(st::kCon, 0.);
        setState(st::kLastFullConSwitch, -1.);
        setState(st::kToolbox, 0.);
        setState(st::kLiberationReady, 0.);
        setState(st::kEchoReady, 0.);
        setState(st::kResonanceReady, 0.);
        break;
    case Method::RepeatedKey: {
        const double start = now();
        while (now() - start < args[0]) action(Op::Tap, {0., 0., args[1], 0.01});
        break;
    }
    case Method::Record: record(args[0]); break;
    case Method::NormalAttacks:
        normalAttacks(args[0], args[1], args[2], args[3] != 0., args[4] != 0.);
        break;
    case Method::RightClicks: {
        const bool direction = (args[2] != 0.);
        if (direction) {
            action(Op::Key, {1.});
            action(Op::NextFrame);
        }
        try {
            const double start = now();
            while (now() - start < args[0]) click(true, args[1]);
        } catch (...) {
            if (direction) {
                try {
                    action(Op::Key, {0.});
                } catch (...) {
                }
            }
            throw;
        }
        if (direction) action(Op::Key, {0.});
        break;
    }
    case Method::Perform:
        setState(st::kLastPerform, now());
        virtualAction({10.});
        break;
    case Method::Send: {
        const int32_t s = static_cast<int32_t>(args[0]);
        if (s == 0) setState(st::kResonanceReady, 0.);
        else if (s == 1) setState(st::kEchoReady, 0.);
        else if (s == 2) setState(st::kLiberationReady, 0.);
        action(Op::TapSkill, {args[0], args[1], args[2], args[3]});
        break;
    }
    case Method::SwitchPriority: v = truth(Op::HealerLocked) ? 0. : 200.; break;
    case Method::AllBuffs: v = allBuffs() ? 1. : 0.; break;
    case Method::NeedFastPerform: v = needFastPerform() ? 1. : 0.; break;
    case Method::SwitchOther: switchOther(args[0] != 0.); break;
    case Method::FindCharacter: v = findCharacter() ? 1. : 0.; break;
    case Method::OutroSource: outroSource(); break;
    case Method::LongAction:
        v = value(Op::LongFeature, {args[0] == 1. ? 0. : (args[0] == 2. ? 1. : 2.)});
        break;
    case Method::ShoreKeeperDodge:
        v = (findCharacter() && truth(Op::DodgeSelected)) ? 1. : 0.;
        break;
    case Method::HeavyForteKind: {
        const double kind = args[0];
        v = heavyForte([this, kind]() {
            if (kind == 2.) return virtualAction({virt::kForte})[0] != 0.;
            return truth(Op::Forte, {kind});
        })
                ? 1.
                : 0.;
        break;
    }
    case Method::Initialize: v = (state(st::kRole) != 2.) ? 1. : 0.; break;
    case Method::BasicPerform: basicPerform(static_cast<int32_t>(args[0])); break;
    case Method::VerinaPriority:
        if (args[0] != 0. && args[1] != 0. && args[2] != 0.) v = 400.;
        else if (truth(Op::HealerLocked)) v = 0.;
        else v = 200.;
        break;
    case Method::LilyPerform: lilyPerform(); break;
    case Method::LilySkipCheck: v = feature("lily_slumberland", 0.8) ? 1. : 0.; break;
    case Method::LilyLiberationReady: v = lilyLiberationReady() ? 1. : 0.; break;
    case Method::AdditionalPerform: additionalPerform(static_cast<int32_t>(args[0])); break;
    case Method::SuomingUpdateRole: suomingUpdateRole(); break;
    case Method::ExtendedPerform: extendedPerform(static_cast<int32_t>(args[0])); break;
    case Method::ExtendedPriority: v = extendedPriority(args); break;
    case Method::ExtendedSwitchNext: extendedSwitchNext(args); break;
    case Method::KeeperDodge: v = keeperDodge() ? 1. : 0.; break;
    case Method::KeeperSkipCheck:
        v = (state(st::kIntro) != 0. || extendedFlying()) ? 1. : 0.;
        break;
    case Method::EncoreSwitchOut:
        action(Op::BaseSwitchOut, {args[0]});
        extendedSet(2, 0.);
        break;
    case Method::StatefulPerform: statefulPerform(static_cast<int32_t>(args[0])); break;
    case Method::StatefulPriority: v = statefulPriority(args); break;
    case Method::StatefulInitialize: statefulInitialize(static_cast<int32_t>(args[0])); break;
    case Method::DeniaPhase: deniaPhase(static_cast<int32_t>(args[0])); break;
    case Method::DeniaReset: deniaReset(); break;
    case Method::StatefulLifecycle: v = statefulLifecycle(args); break;
    case Method::AdvancedPerform: advancedPerform(static_cast<int32_t>(args[0])); break;
    case Method::AdvancedPriority: v = advancedPriority(args); break;
    case Method::AdvancedLifecycle: v = advancedLifecycle(args); break;
    case Method::GaugePerform: gaugePerform(static_cast<int32_t>(args[0])); break;
    case Method::GaugePriority: v = gaugePriority(args); break;
    case Method::GaugeLifecycle: v = gaugeLifecycle(args); break;
    case Method::GaugeSend: gaugeSend(args); break;
    case Method::FormsPerform: formsPerform(static_cast<int32_t>(args[0])); break;
    case Method::FormsPriority: v = formsPriority(args); break;
    case Method::FormsLifecycle: v = formsLifecycle(args); break;
    case Method::FormsResonance: return carlottaResonance(args);
    case Method::FormsLiberation: v = carlottaLiberation(args) ? 1. : 0.; break;
    case Method::SpectroPerform: spectroPerform(static_cast<int32_t>(args[0])); break;
    case Method::SpectroPriority: v = spectroPriority(args); break;
    case Method::SpectroLifecycle: v = spectroLifecycle(args); break;
    }
    return {v, 0., 0.};
}

// basic.rs
void RotationRunner::basicPerform(int32_t kind) const {
    auto basicNormal = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto basicRes = [this](bool sc) {
        return virtualAction({virt::kResonance, 0., 0., sc ? 1. : 0., 0., 0., 1.})[0] != 0.;
    };
    auto basicLib = [this](double cl, double w) {
        return virtualAction({virt::kLiberation, cl, 0., w, 0., 1.})[0] != 0.;
    };
    auto basicEcho = [this](double to, double sl) { virtualAction({virt::kEcho, 0., sl, to}); };
    auto basicSwitch = [this]() { virtualAction({virt::kSwitch, 0., 0.}); };
    auto basicWaitDown = [this](bool c) { run(Method::WaitDown, {c ? 1. : 0.}); };

    switch (kind) {
    case 0: {
        const double start = now();
        basicNormal(0.6);
        auto stop = [&]() { return isConFull() || elapsed(start) >= 6.5; };
        if (!stop()) {
            if (skillAvailable(skill::kLiberation)) basicLib(-1., 0.1);
            if (!stop()) {
                if (skillAvailable(skill::kResonance)) basicRes(true);
                if (!stop()) {
                    if (skillAvailable(skill::kEcho)) basicEcho(0., 0.);
                    if (!stop()) {
                        waitForTeam(2., false, true);
                        sleep(0.8, true);
                        if (truth(Op::Forte, {0.}) && elapsed(value(Op::Local)) >= 8.) {
                            heavyAttack(0.7);
                            action(Op::SetLocal, {now()});
                        }
                        action(Op::Tap, {3., 0.01, -1., 0.01});
                        basicNormal(0.5);
                    }
                }
            }
        }
        basicSwitch();
        break;
    }
    case 1: {
        basicWaitDown(true);
        const bool liberated = basicLib(-1., 0.1);
        basicRes(true);
        basicEcho(1., 0.);
        if (!liberated) basicLib(-1., 1.);
        basicSwitch();
        break;
    }
    case 2: {
        bool liberated = false;
        double sleepTime = 0.85;
        sleep(0.02, true);
        double start = now();
        action(Op::Mouse, {1.});
        try {
            basicWaitDown(false);
            if (basicLib(-1., 0.1)) {
                liberated = true;
                sleepTime += 0.1;
                sleep(0.15, false);
            } else if (skillAvailable(skill::kResonance)) {
                action(Op::Mouse, {0.});
                basicRes(false);
                start = now();
                action(Op::Mouse, {1.});
                sleep(0.1, false);
            }
            sleepTime -= elapsed(start);
            if (sleepTime > 0.) sleep(sleepTime, false);
            action(Op::Mouse, {0.});
        } catch (...) {
            try {
                action(Op::Mouse, {0.});
            } catch (...) {
            }
            throw;
        }
        sleep(0.8, true);
        if (liberated) {
            basicRes(false);
            sleep(0.3, true);
        }
        if (isConFull()) basicEcho(1., 0.);
        basicSwitch();
        break;
    }
    case 3:
        if (state(st::kIntro) != 0.) normalAttacks(1.2, 0.1, 0., true, false);
        basicLib(1., 0.1);
        basicRes(true);
        basicEcho(1., 0.);
        basicSwitch();
        break;
    case 4:
        if (basicLib(1., 0.1)) {
            basicRes(true);
            basicSwitch();
            return;
        }
        if (state(st::kIntro) != 0.) {
            basicNormal(1.2);
            basicSwitch();
            return;
        }
        basicRes(true);
        basicEcho(1., 0.);
        basicSwitch();
        break;
    case 5:
        if (state(st::kIntro) != 0.) {
            basicWaitDown(true);
            basicNormal(2.5);
        } else {
            basicLib(-1., 0.1);
            basicRes(true);
            basicEcho(1., 0.1);
        }
        basicSwitch();
        break;
    case 6:
        if (state(st::kIntro) != 0.) {
            sleep(1., true);
            waitForTeam(3., false, true);
            action(Op::CheckCombat);
        }
        run(Method::DefaultPerform);
        break;
    case 7:
        if (state(st::kIntro) != 0.) basicNormal(1.);
        basicLib(-1., 0.1);
        if (skillAvailable(skill::kResonance)) basicRes(true);
        if (skillAvailable(skill::kEcho)) basicEcho(1., 0.);
        basicSwitch();
        break;
    case 8: {
        if (state(st::kIntro) != 0.) sleep(0.4, true);
        const bool liberated = basicLib(-1., 0.1);
        if (truth(Op::Forte, {0.})) {
            if (state(st::kIntro) == 0. && !liberated) run(Method::NormalAttack);
            heavyAttack(0.6);
            sleep(0.4, true);
        } else if (basicRes(false)) {
            sleep(0.1, true);
        } else if (skillAvailable(skill::kEcho)) {
            basicEcho(1., 0.);
        } else {
            heavyAttack(0.6);
        }
        basicSwitch();
        break;
    }
    case 9:
        if (basicLib(-1., 0.1)) {
            sleep(1.2, true);
            basicEcho(2., 0.);
            basicSwitch();
            return;
        }
        if (truth(Op::Forte, {2.}) && state(st::kIntro) != 0.) {
            heavyAttack(0.8);
            sleep(0.2, true);
            run(Method::NormalAttack);
            sleep(0.1, true);
            basicSwitch();
            return;
        }
        if (state(st::kIntro) != 0.) {
            basicNormal(1.1);
        } else {
            basicWaitDown(true);
            basicNormal(0.4);
        }
        virtualAction({11., skill::kResonance, 1.1, 0.2});
        basicSwitch();
        break;
    default: throw RotError{kInvalidAction};
    }
}

// lily.rs
bool RotationRunner::lilyLiberationReady() const {
    return !feature("lily_slumberland", 0.8) && feature("lily_liberation", 0.8) &&
           truth(Op::Available, {skill::kLiberation, 1., 1.});
}

bool RotationRunner::lilyBuild(bool hasConcerto, double target) const {
    const double start = now();
    const double timeout = hasConcerto ? 3. : 10.;
    while (elapsed(start) < timeout) {
        setState(st::kCycleStart, now());
        const bool ready = hasConcerto ? (value(Op::Concerto) >= target)
                                       : (truth(Op::Forte, {0.}) || truth(Op::Forte, {2.}));
        if (ready) return true;
        if (virtualAction({virt::kResonance, 0., 0., 0., 0., 0.8, 1.})[0] == 0.) {
            click(false, 0.1);
        }
        run(Method::CycleSleep, {0.1});
    }
    action(Op::LilyNotice, {hasConcerto ? 1. : 0.});
    return false;
}

bool RotationRunner::lilyHeavyChannel() const {
    return !truth(Op::Forte, {0.}) && feature("lily_heavy", 0.8);
}

bool RotationRunner::lilyHeavy() const {
    action(Op::CheckCombat);
    action(Op::Mouse, {1.});
    bool finished = false;
    try {
        if (!waitWith([this]() { return lilyHeavyChannel(); }, 2., 0., []() {},
                      [this]() { action(Op::CheckCombat); })) {
            action(Op::LilyNotice, {2.});
            action(Op::Mouse, {0.});
            return false;
        }
        finished = waitWith([this]() { return !lilyHeavyChannel(); }, 6., 0.15, []() {},
                            [this]() { action(Op::CheckCombat); });
    } catch (...) {
        try {
            action(Op::Mouse, {0.});
        } catch (...) {
        }
        throw;
    }
    action(Op::Mouse, {0.});
    if (finished) sleep(0.7, true);
    else action(Op::LilyNotice, {3.});
    return finished;
}

void RotationRunner::lilyPerform() const {
    if (state(st::kIntro) != 0.) normalAttacks(0.8, 0.1, 0., false, false);
    if (!feature("lily_slumberland", 0.8)) {
        virtualAction({virt::kEcho, 0., 0., 0.});
        lilyBuild(false, 0.);
        if (truth(Op::Forte, {0.}) || truth(Op::Forte, {2.})) lilyHeavy();
        const bool canLib = flag(field::kUseLiberation) && lilyLiberationReady();
        lilyBuild(true, canLib ? 0.8 : 1.);
        const bool liberated = virtualAction({virt::kLiberation, -1., 0., 0., 0., 1.})[0] != 0.;
        if (canLib && !liberated) lilyBuild(true, 1.);
    }
    virtualAction({virt::kSwitch, 0., 0.});
}

// additional.rs
void RotationRunner::suomingUpdateRole() const {
    const bool dps = suomingDps();
    setState(st::kRole, dps ? 0. : 1.);
    setState(18., dps ? 14. : 8.);
}

void RotationRunner::suomingWait(bool forte, double timeout, bool poke) const {
    const double deadline = now() + timeout;
    for (;;) {
        action(Op::CheckCombat);
        action(Op::NextFrame);
        const bool ready = forte ? truth(Op::SuomingForte) : skillAvailable(skill::kResonance);
        if (ready) return;
        if (poke) click(false, 0.1);
        if (now() > deadline) return;
    }
}

void RotationRunner::suomingHoldForte() const {
    action(Op::CaptureKey, {skill::kResonance});
    const double start = now();
    bool held = false;
    try {
        action(Op::CheckCombat);
        while (elapsed(start) < 6. && truth(Op::SuomingForte)) {
            if (held) {
                held = false;
                action(Op::Key, {0.});
                sleep(0.1, true);
            }
            action(Op::Key, {1.});
            held = true;
            sleep(2., true);
        }
        sleep(3., true);
        suomingWait(false, 8., false);
        if (held) {
            held = false;
            action(Op::Key, {0.});
        }
        virtualAction({virt::kEcho, 0., 0., 1.});
        sleep(0.01, true);
    } catch (...) {
        if (held) {
            try {
                action(Op::Key, {0.});
            } catch (...) {
            }
        }
        throw;
    }
}

void RotationRunner::additionalPerform(int32_t kind) const {
    auto addRes = [this](bool c, double to) {
        return virtualAction({virt::kResonance, 0., 0., c ? 1. : 0., 0., to, 1.})[0] != 0.;
    };
    auto addLib = [this](bool c, double w) {
        return virtualAction({virt::kLiberation, -1., c ? 1. : 0., w, 0., 1.})[0] != 0.;
    };
    auto addNorm = [this](double d) { normalAttacks(d, 0.1, 0., false, false); };
    auto addEcho = [this](double to) { virtualAction({virt::kEcho, 0., 0., to}); };
    auto addSw = [this](bool intro) { virtualAction({virt::kSwitch, intro ? 1. : 0., 0.}); };
    auto addDown = [this]() { run(Method::WaitDown, {1.}); };
    auto mouseForte = [this]() { return truth(Op::Forte, {0.}); };
    auto addHeavyForte = [this]() { return run(Method::HeavyForteKind, {0.})[0] != 0.; };

    switch (kind) {
    case 0: {
        if (state(st::kIntro) != 0.) addNorm(0.4);
        addDown();
        const double start = now();
        bool skillUsed = addRes(true, 1.);
        addEcho(0.);
        bool liberated = addLib(true, 0.);
        while (elapsed(start) < 4.5) {
            if (isConFull()) break;
            if (!skillUsed && skillAvailable(skill::kResonance)) {
                skillUsed = addRes(true, 1.);
                continue;
            }
            if (!liberated && skillAvailable(skill::kLiberation)) {
                liberated = addLib(true, 0.);
                continue;
            }
            click(false, 0.1);
            sleep(0.05, true);
        }
        addSw(false);
        break;
    }
    case 1: {
        if (state(st::kIntro) != 0.) addNorm(0.8);
        addDown();
        addEcho(0.);
        if (skillAvailable(skill::kLiberation) && addLib(true, 0.1)) addNorm(1.);
        const double start = now();
        while (elapsed(start) < 8.) {
            if (isConFull() && elapsed(start) > 2.) break;
            if (mouseForte()) {
                if (addHeavyForte()) addNorm(0.4);
                continue;
            }
            if (skillAvailable(skill::kResonance) && addRes(true, 1.)) {
                addNorm(0.35);
                continue;
            }
            if (skillAvailable(skill::kLiberation)) {
                addLib(true, 0.);
                continue;
            }
            click(false, 0.1);
            sleep(0.05, true);
        }
        addSw(false);
        break;
    }
    case 2: {
        if (state(st::kIntro) != 0.) addNorm(0.5);
        addDown();
        const double start = now();
        addEcho(0.);
        addLib(true, 0.);
        while (elapsed(start) < 5.) {
            if (isConFull() && elapsed(start) > 1.5) break;
            if (skillAvailable(skill::kResonance) && addRes(true, 1.)) {
                addNorm(0.4);
                continue;
            }
            if (mouseForte()) {
                addHeavyForte();
                continue;
            }
            if (skillAvailable(skill::kLiberation)) {
                addLib(true, 0.);
                continue;
            }
            click(false, 0.1);
            sleep(0.05, true);
        }
        addSw(false);
        break;
    }
    case 3:
        if (state(st::kIntro) != 0.) addNorm(0.6);
        addDown();
        addRes(true, 1.);
        if (mouseForte()) addHeavyForte();
        addEcho(0.);
        if (addLib(true, 0.)) {
            addNorm(0.5);
        } else {
            normalAttacks(0.8, 0.1, 0., true, false);
        }
        addSw(false);
        break;
    case 4: {
        suomingUpdateRole();
        if (state(st::kIntro) != 0.) addNorm(1.6);
        const bool liberated = addLib(false, 1.);
        const bool dps = suomingDps();
        if (liberated && !dps) {
            addEcho(0.);
            addSw(true);
            return;
        }
        if (liberated || state(st::kIntro) != 0.) {
            if (!liberated) addEcho(0.);
            if (dps) addRes(false, 1.);
            suomingWait(true, 15., true);
            suomingHoldForte();
        } else {
            addNorm(1.1);
        }
        addSw(false);
        break;
    }
    default: throw RotError{kInvalidAction};
    }
}

} // namespace okww::rust::cpp_rot

extern "C" int32_t okww_rs_rotation_run(const okww::rust::RotationHost *host, int32_t method,
                                        const double *args, size_t count, double *out) {
    if (!host || !host->invoke || !out) return okww::rust::cpp_rot::kHostError;
    if (count > 0 && !args) return okww::rust::cpp_rot::kHostError;
    try {
        const auto val = okww::rust::cpp_rot::RotationRunner(*host).run(method, args, count);
        out[0] = val[0];
        out[1] = val[1];
        out[2] = val[2];
        return 1;
    } catch (const okww::rust::cpp_rot::RotError &e) {
        return e.code;
    }
}
