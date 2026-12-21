#pragma once
#include <array>
#include <cstdint>

namespace okww::runtime::raid {
// One instance per arena, not per combo attempt. Never use absent HUD
// as evidence of death. Failed swaps alone may only yield a short backoff.
struct Roster {
    struct Slot {
        bool dead = false;
        double greyAt = -1., blockedUntil = -1., firstTap = -1., lastTap = -1.;
        uint64_t greyFrame = 0, tapFrame = 0;
        int taps = 0, source = -1;
    };
    std::array<Slot,3> entries{};
    static bool valid(int i) { return i >= 0 && i < 3; }
    bool blocked(int i, double now) const {
        return valid(i) && (entries[i].dead || now < entries[i].blockedUntil);
    }
    void repeat(int i, int current, uint64_t frame, double now) {
        if (!valid(i) || !valid(current) || i == current || !frame || blocked(i,now)) return;
        auto &s = entries[i];
        if (s.tapFrame == frame) return;
        if (s.source != current || s.lastTap < 0. || now-s.lastTap > 1.2) {
            s.taps=0; s.firstTap=now; s.source=current;
        }
        ++s.taps; s.lastTap=now; s.tapFrame=frame;
    }
    void inspect(int i, int current, uint64_t frame, double now, bool grey) {
        if (!valid(i) || !valid(current) || !frame) return;
        auto &s = entries[i];
        if (current == i) {
            s.taps=0; s.greyAt=-1.; s.tapFrame=0; s.source=-1; s.blockedUntil=-1.;
            return;
        }
        if (grey) {
            if (s.greyAt < 0. || now-s.greyAt > 1.) {s.greyAt=now; s.greyFrame=frame;}
            else if (frame != s.greyFrame && now-s.greyAt >= .12) s.dead=true;
        } else s.greyAt=-1.;
        if (s.source == current && s.taps >= 3 && frame > s.tapFrame &&
            now-s.firstTap >= 1.8 && now-s.lastTap < 1.2) {
            s.blockedUntil=now+7.; s.taps=0;
        }
    }
};
}
