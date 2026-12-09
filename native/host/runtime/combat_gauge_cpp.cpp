#include "rust_core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

namespace okww::rust {

struct Timeline {
    std::vector<Freeze> entries;
};

namespace {

const Timeline kEmptyTimeline{};

double rustMax(double a, double b) {
    if (std::isnan(a)) return b;
    if (std::isnan(b)) return a;
    return a > b ? a : b;
}

double timelineElapsed(const Timeline &t, double now, double start, bool introMotion) {
    if (start < 0.0) return 10000.0;
    double frozen = 0.0;
    for (const auto &f : t.entries) {
        if (start >= f.start || (f.threshold == -100.0 && !introMotion)) continue;
        frozen += f.duration - (f.threshold == -100.0 ? 0.0 : f.threshold);
    }
    return now - start - frozen;
}

bool charHasBuff(const Character &c, const Timeline &t, double now) {
    return c.buffTime > 0.0 && c.lastBuff > 0.0 && timelineElapsed(t, now, c.lastBuff, false) < c.buffTime;
}

double charBuffRemaining(const Character &c, const Timeline &t, double now) {
    if (!charHasBuff(c, t, now)) return 0.0;
    const double rem = c.buffTime - timelineElapsed(t, now, c.lastBuff, false);
    return rem > 0.0 ? rem : 0.0;
}

bool charHealerLocked(const Character &c, const Timeline &t, double now) {
    return c.role == 2 && c.lastFullConSwitch >= 0.0 &&
           timelineElapsed(t, now, c.lastFullConSwitch, false) < 16.0;
}

bool charSwitchCoolingDown(const Character &c, const Timeline &t, double now) {
    return timelineElapsed(t, now, c.lastSwitch, false) <= 1.0;
}

bool charOlder(const Character &a, const Character &b) {
    return a.lastSwitchIn < b.lastSwitchIn || (!(b.lastSwitchIn < a.lastSwitchIn) && a.index < b.index);
}

struct MaskView {
    const uint8_t *bytes;
    size_t width;
    size_t height;
    size_t stride;

    uint8_t at(size_t x, size_t y) const { return bytes[y * stride + x]; }

    size_t count(size_t left, size_t w, uint8_t value) const {
        size_t total = 0;
        for (size_t y = 0; y < height; ++y) {
            const uint8_t *row = bytes + y * stride + left;
            for (size_t x = 0; x < w; ++x) {
                if (row[x] == value) ++total;
            }
        }
        return total;
    }
};

bool computeSpectrum(const MaskView &mask, size_t left, size_t width, const SpectrumHost &host,
                     std::vector<double> &out) {
    if (!host.transform) return false;
    std::vector<float> profile(width, 0.f);
    float sum = 0.f;
    for (size_t x = 0; x < width; ++x) {
        size_t nonzero = 0;
        for (size_t y = 0; y < mask.height; ++y) {
            if (mask.at(left + x, y) != 0) ++nonzero;
        }
        profile[x] = float(nonzero);
        sum += profile[x];
    }
    const float mean = sum / float(width);
    std::vector<double> input(width, 0.);
    for (size_t x = 0; x < width; ++x) {
        input[x] = double(profile[x] - mean);
    }
    out.assign(width, 0.);
    return host.transform(host.context, input.data(), width, out.data()) == 1;
}

bool gaugePhoebe(const MaskView &mask, int32_t segments, int32_t minFreq, int32_t maxFreq,
                 double minAmp, const SpectrumHost &host, int32_t &outCount) {
    if (mask.width == 0 || mask.height == 0 || segments < 1) {
        outCount = 0;
        return true;
    }
    const size_t step = mask.width / size_t(segments);
    if (step < 64) {
        outCount = 0;
        return true;
    }
    int32_t count = 0;
    bool failed = false;
    std::vector<double> amplitudes;
    for (size_t left = 0; left < mask.width - step; left += step) {
        const size_t white = mask.count(left, step, 255);
        bool score = false;
        if (white > 0 && white < step * mask.height) {
            if (!computeSpectrum(mask, left, step, host, amplitudes)) return false;
            double peak = -std::numeric_limits<double>::infinity();
            for (size_t i = 1; i < amplitudes.size(); ++i) peak = rustMax(peak, amplitudes[i]);
            score = (minFreq <= int32_t(step) && int32_t(step) <= maxFreq) || peak >= minAmp;
        }
        if (!failed && score) ++count;
        if (!score) failed = true;
    }
    outCount = count;
    return true;
}

bool gaugeNativeSegments(const MaskView &mask, int32_t segments, int32_t minFreq, int32_t maxFreq,
                         double minAmp, const SpectrumHost &host, int32_t &outCount) {
    if (mask.width == 0 || mask.height == 0 || segments < 1) {
        outCount = 0;
        return true;
    }
    const size_t step = mask.width / size_t(segments);
    if (step < 64) {
        outCount = 0;
        return true;
    }
    std::vector<double> values;
    for (int32_t count = segments; count >= 1; --count) {
        const size_t left = step * size_t(count - 1);
        const size_t white = mask.count(left, step, 255);
        if (white == 0 || white == mask.height * step) continue;
        if (!computeSpectrum(mask, left, step, host, values)) return false;
        double peak = 0.;
        int32_t frequency = 0;
        for (size_t index = 1; index < values.size(); ++index) {
            if (values[index] > peak) {
                peak = values[index];
                frequency = int32_t(index);
            }
        }
        if ((frequency >= minFreq && frequency <= maxFreq) || peak >= minAmp) {
            outCount = count;
            return true;
        }
    }
    outCount = 0;
    return true;
}

bool gaugeStripes(const MaskView &mask, const SpectrumHost &host, int32_t &outFirst,
                  int32_t &outSecond) {
    if (mask.width < 64 || mask.height == 0) {
        outFirst = -1;
        outSecond = -1;
        return true;
    }
    const size_t white = mask.count(0, mask.width, 255);
    const size_t black = mask.count(0, mask.width, 0);
    if (white + black == 0) {
        outFirst = -1;
        outSecond = -1;
        return true;
    }
    if (white == 0) {
        outFirst = 0;
        outSecond = 0;
        return true;
    }
    const size_t width = mask.width;
    const size_t threshold = size_t(double(width) * 0.009);
    std::vector<uint8_t> cleanBuf(width * mask.height, 0);
    for (size_t y = 0; y < mask.height; ++y) {
        const uint8_t *row = mask.bytes + y * mask.stride;
        uint8_t *target = cleanBuf.data() + y * width;
        std::memcpy(target, row, width);
        if (threshold >= 1) {
            size_t x = 0;
            while (x < width) {
                if (row[x] != 255) {
                    ++x;
                    continue;
                }
                const size_t start = x;
                while (x < width && row[x] == 255) ++x;
                if (x - start < threshold) std::memset(target + start, 0, x - start);
            }
        }
    }
    const size_t window = std::max<size_t>(8, size_t(double(width) * 0.045));
    const size_t step = std::max<size_t>(1, size_t(double(width) * 0.012));
    const MaskView clean{cleanBuf.data(), width, mask.height, width};
    const size_t slots = (window <= width) ? ((width - window) / step + 1) : 0;
    if (slots == 0) {
        outFirst = -1;
        outSecond = -1;
        return true;
    }
    std::vector<double> scores(slots, 0.);
    std::vector<double> ratios(slots, 0.);
    std::vector<size_t> positions(slots, 0);
    std::vector<uint8_t> binary(window * mask.height, 0);
    std::vector<double> spec;
    size_t i = 0;
    for (size_t x = 0; x <= width - window; x += step, ++i) {
        const double ratio = double(clean.count(x, window, 255)) / double(window * mask.height);
        double score = 0.;
        if (ratio >= 0.05 && ratio <= 0.75) {
            for (size_t y = 0; y < mask.height; ++y) {
                for (size_t col = 0; col < window; ++col) {
                    binary[y * window + col] = (clean.at(x + col, y) == 255) ? 255 : 0;
                }
            }
            const MaskView part{binary.data(), window, mask.height, window};
            if (!computeSpectrum(part, 0, window, host, spec)) return false;
            score = -std::numeric_limits<double>::infinity();
            for (size_t k = 1; k < window / 2; ++k) score = rustMax(score, spec[k]);
        }
        scores[i] = score;
        ratios[i] = ratio;
        positions[i] = x;
    }
    double maximum = -std::numeric_limits<double>::infinity();
    for (double s : scores) maximum = rustMax(maximum, s);
    const double cutoff = rustMax(1.5, maximum * 0.45);
    if (maximum < 0.001) {
        outFirst = 0;
        outSecond = 0;
        return true;
    }
    size_t end = 0;
    for (size_t idx = 0; idx < scores.size(); ++idx) {
        if (scores[idx] >= cutoff) {
            end = idx;
        } else if (ratios[idx] < 0.375) {
            for (size_t j = idx + 1; j < scores.size(); ++j) {
                if (scores[j] > cutoff) {
                    outFirst = -2;
                    outSecond = -2;
                    return true;
                }
            }
            break;
        }
    }
    outFirst = 0;
    if (end == 0) {
        outSecond = 0;
    } else if (positions[end] + window + step >= width) {
        outSecond = int32_t(width);
    } else {
        outSecond = int32_t(positions[end]);
    }
    return true;
}

} // namespace

extern "C" {

uint32_t okww_rs_abi_version() { return 2; }

Timeline *okww_rs_freeze_new() { return new (std::nothrow) Timeline(); }

void okww_rs_freeze_free(Timeline *ptr) { delete ptr; }

Timeline *okww_rs_freeze_clone(const Timeline *ptr) {
    const Timeline &v = ptr ? *ptr : kEmptyTimeline;
    auto *copy = new (std::nothrow) Timeline();
    if (!copy) return nullptr;
    try {
        copy->entries = v.entries;
        return copy;
    } catch (const std::bad_alloc &) {
        delete copy;
        return nullptr;
    }
}

int32_t okww_rs_freeze_add(Timeline *ptr, double now, double start, double duration,
                           double threshold) {
    if (!ptr) return 0;
    if (duration < 0.0) duration = now - start;
    if (start > 0.0 && duration > threshold) {
        try {
            auto &entries = ptr->entries;
            entries.erase(
                std::remove_if(entries.begin(), entries.end(),
                               [now](const Freeze &f) { return !(f.start <= now - 60.0); }),
                entries.end());
            entries.push_back(Freeze{start, duration, threshold});
        } catch (const std::bad_alloc &) {
            return 2;
        }
    }
    return 1;
}

double okww_rs_freeze_elapsed(const Timeline *ptr, double now, double start, int32_t intro) {
    const Timeline &t = ptr ? *ptr : kEmptyTimeline;
    return timelineElapsed(t, now, start, intro != 0);
}

void okww_rs_freeze_clear(Timeline *ptr) {
    if (ptr) ptr->entries.clear();
}

size_t okww_rs_freeze_count(const Timeline *ptr) { return ptr ? ptr->entries.size() : 0; }

int32_t okww_rs_freeze_entries(const Timeline *ptr, Freeze *out, size_t capacity) {
    const Timeline &t = ptr ? *ptr : kEmptyTimeline;
    if (capacity < t.entries.size()) return 0;
    if (!t.entries.empty()) {
        if (!out) return 0;
        std::memcpy(out, t.entries.data(), t.entries.size() * sizeof(Freeze));
    }
    return 1;
}

double okww_rs_character_status(const Timeline *time, const Character *state, double now,
                                 int32_t kind) {
    const Timeline &t = time ? *time : kEmptyTimeline;
    if (!state) return std::numeric_limits<double>::quiet_NaN();
    switch (kind) {
    case 0: return charHasBuff(*state, t, now) ? 1.0 : 0.0;
    case 1: return charBuffRemaining(*state, t, now);
    case 2: return charHealerLocked(*state, t, now) ? 1.0 : 0.0;
    case 3: return charSwitchCoolingDown(*state, t, now) ? 1.0 : 0.0;
    default: return std::numeric_limits<double>::quiet_NaN();
    }
}

void okww_rs_switch_out(Character *state, int32_t full, double now) {
    if (!state) return;
    state->lastSwitch = now;
    state->flags &= ~7u;
    if (full != 0 || state->currentCon == 1.0) {
        if (state->buffTime > 0.0) state->lastBuff = now;
        if (state->role == 2) state->lastFullConSwitch = now;
        state->currentCon = 0.0;
    }
}

void okww_rs_apply_intro(int32_t previousRole, Character *next, int32_t intro) {
    if (!next) return;
    next->flags = (next->flags & ~6u) |
                  (intro != 0 ? (2u | (previousRole == 1 ? 4u : 0u)) : 0u);
}

int32_t okww_rs_choose_switch(const Character *current, const Candidate *candidates, size_t count,
                              int32_t introFlag, const Timeline *time, double now, Decision *out) {
    if (!current || (count > 0 && !candidates) || !out) return 0;
    const Timeline &t = time ? *time : kEmptyTimeline;
    const bool intro = (introFlag != 0);

    auto valid = [&](const Candidate &c) {
        return c.valid != 0 && c.character.index != current->index &&
               !charHealerLocked(c.character, t, now) && c.priority > 0;
    };

    int32_t highest = 0;
    for (size_t i = 0; i < count; ++i) {
        if (valid(candidates[i]) && candidates[i].priority > highest) {
            highest = candidates[i].priority;
        }
    }
    if (highest == 0) {
        *out = Decision{current->index, 0, 0, 0};
        return 1;
    }

    bool available = false;
    if (!intro) {
        for (size_t i = 0; i < count; ++i) {
            if (valid(candidates[i]) && candidates[i].priority == highest &&
                !charSwitchCoolingDown(candidates[i].character, t, now)) {
                available = true;
                break;
            }
        }
    }

    auto eligible = [&](const Candidate &c) {
        return valid(c) && c.priority == highest &&
               (!available || !charSwitchCoolingDown(c.character, t, now));
    };

    auto pick = [&](auto &&pred) -> const Character * {
        const Character *best = nullptr;
        for (size_t i = 0; i < count; ++i) {
            if (!eligible(candidates[i])) continue;
            const Character *c = &candidates[i].character;
            if (!pred(*c)) continue;
            if (!best || charOlder(*c, *best)) best = c;
        }
        return best;
    };

    auto support = [&]() -> const Character * {
        if (const Character *c =
                pick([&](const Character &ch) { return ch.role == 2 && ch.buffTime > 0.0 && !charHasBuff(ch, t, now); })) {
            return c;
        }
        return pick([&](const Character &ch) { return ch.role == 1 && ch.buffTime > 0.0 && !charHasBuff(ch, t, now); });
    };

    if (intro && highest >= 400) {
        const Character *best = pick([](const Character &) { return true; });
        *out = Decision{best->index, 1, highest, 0};
        return 1;
    }

    const Character *target = nullptr;
    if (intro) {
        target = support();
        for (int32_t role : {0, 1, 2}) {
            if (!target) target = pick([role](const Character &c) { return c.role == role; });
        }
    } else {
        if (current->role == 0) {
            for (size_t i = 0; i < count; ++i) {
                if (!eligible(candidates[i])) continue;
                const Character &c = candidates[i].character;
                if (c.role == 0 || !(c.buffTime > 0.0)) continue;
                bool better = true;
                if (target) {
                    const double aRem = charBuffRemaining(c, t, now);
                    const double bRem = charBuffRemaining(*target, t, now);
                    better = aRem < bRem || (!(bRem < aRem) && charOlder(c, *target));
                }
                if (better) target = &c;
            }
        }
        if (!target && current->role != 0 && current->buffTime > 0.0) {
            target = pick([&](const Character &c) {
                return c.role != 0 && c.buffTime > 0.0 && !charHasBuff(c, t, now);
            });
        }
        if (!target && current->role != 0) {
            target = pick([](const Character &c) { return c.role == 0; });
        }
        if (!target) target = support();
        if (!target) target = pick([](const Character &c) { return c.role == 0; });
    }
    if (!target) target = pick([](const Character &) { return true; });

    int32_t reason = 9;
    if (target->index != current->index && target->role != 0 && !charHasBuff(*target, t, now)) {
        if (intro) {
            reason = (target->role == 2) ? 2 : 3;
        } else {
            reason = (target->role == 2) ? 4 : 5;
        }
    } else if (intro) {
        reason = 6;
    } else if (current->role == 0 && target->role != 0) {
        reason = 7;
    } else if (current->role != 0 && target->role == 0) {
        reason = 8;
    }

    *out = Decision{target->index, reason, highest, 0};
    return 1;
}

int32_t okww_rs_gauge_segments(const SpectrumHost *host, const uint8_t *bytes, size_t width,
                               size_t height, size_t stride, int32_t kind, int32_t segments,
                               int32_t minFrequency, int32_t maxFrequency, double minAmplitude,
                               int32_t *out2) {
    if (!host || !out2) return 0;
    if (width > size_t(std::numeric_limits<int32_t>::max()) ||
        height > size_t(std::numeric_limits<int32_t>::max()) || stride < width) {
        return 0;
    }
    if (height > 0 && width > std::numeric_limits<size_t>::max() / height) return 0;
    if (height > 1 && (height - 1) > (std::numeric_limits<size_t>::max() - width) / stride) {
        return 0;
    }
    const size_t length = (height == 0) ? 0 : ((height - 1) * stride + width);
    if (length > 0 && !bytes) return 0;
    const MaskView mask{bytes, width, height, stride};
    try {
        int32_t first = 0, second = 0;
        bool ok = false;
        if (kind == 0) {
            ok = gaugeStripes(mask, *host, first, second);
        } else if (kind == 1) {
            ok = gaugePhoebe(mask, segments, minFrequency, maxFrequency, minAmplitude, *host, first);
        } else if (kind == 2) {
            ok = gaugeNativeSegments(mask, segments, minFrequency, maxFrequency, minAmplitude, *host,
                                     first);
        } else {
            return 0;
        }
        if (!ok) return 0;
        out2[0] = first;
        out2[1] = second;
        return 1;
    } catch (const std::bad_alloc &) {
        return 0;
    }
}

int32_t okww_rs_spectrum_magnitudes(const double *complex, size_t count, double *out,
                                    size_t capacity) {
    if (capacity < count) return 0;
    if (count > 0 && (!complex || !out)) return 0;
    for (size_t i = 0; i < count; ++i) {
        out[i] = std::hypot(complex[i * 2], complex[i * 2 + 1]);
    }
    return 1;
}

double okww_rs_gauge_ratio(uint64_t colored, uint64_t total) {
    return (total == 0) ? 0. : double(colored) / double(total);
}

double okww_rs_stripe_ratio(int32_t start, int32_t end, int32_t width, uint64_t colored,
                            uint64_t total) {
    if (start == -2) return -1.;
    if (start == -1) return std::min(okww_rs_gauge_ratio(colored, total) * 2., 1.);
    return double(end - start) / double(width);
}

double okww_rs_gauge_round(double value, int32_t decimals) {
    const double scale = std::pow(10.0, double(decimals));
    return std::copysign(std::floor(std::abs(value) * scale + 0.5) / scale, value);
}

int32_t okww_rs_ring_bounds(int32_t height, double inner, double outer, int32_t nonzero,
                            int32_t *out2) {
    if (!out2) return 0;
    const int32_t first = static_cast<int32_t>(std::floor(double(height) * inner));
    const int32_t second = static_cast<int32_t>(std::ceil(double(height) * outer));
    out2[0] = first;
    out2[1] = second;
    return (nonzero != 0 || second > first) ? 1 : 0;
}

} // extern "C"

} // namespace okww::rust
