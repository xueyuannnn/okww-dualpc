#include "rust_core.hpp"
#include "backend_pixels_abi.hpp"
#include "backend_state_abi.hpp"
#include "capture_math_abi.hpp"
#include "common_pixels_abi.hpp"
#include "controller_math_abi.hpp"
#include "desktop_input_abi.hpp"
#include "diagnostic_abi.hpp"
#include "update_version_abi.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>

namespace okww::rust {

struct Gate {
    std::atomic<uint64_t> epoch{0};
    std::atomic<bool> running{false};

    uint64_t start() {
        running.store(false, std::memory_order_seq_cst);
        const uint64_t next = epoch.fetch_add(1, std::memory_order_seq_cst) + 1;
        running.store(true, std::memory_order_seq_cst);
        return next;
    }

    void stop() {
        running.store(false, std::memory_order_seq_cst);
        epoch.fetch_add(1, std::memory_order_seq_cst);
    }

    bool active(uint64_t expected) const {
        return running.load(std::memory_order_seq_cst) &&
               epoch.load(std::memory_order_seq_cst) == expected;
    }
};

namespace {

constexpr int32_t kHostError = -1;
constexpr int32_t kInvalidWait = -2;
constexpr int32_t kInvalidCondition = -3;
constexpr int32_t kCancelled = -4;

bool pixelRoundImpl(double value, int32_t &out) {
    if (!std::isfinite(value) || value < double(INT32_MIN) || value > double(INT32_MAX)) {
        return false;
    }
    const double fl = std::floor(value);
    const double frac = value - fl;
    double res = 0.;
    if (frac < 0.5) {
        res = fl;
    } else if (frac > 0.5) {
        res = fl + 1.0;
    } else if (std::fmod(fl, 2.0) == 0.0) {
        res = fl;
    } else {
        res = fl + 1.0;
    }
    out = static_cast<int32_t>(res);
    return true;
}

bool execNow(const ExecutionHost &h, double &out) {
    return h.now && h.now(h.context, &out) != 0;
}

bool execCheckpoint(const ExecutionHost &h) {
    return h.checkpoint && h.checkpoint(h.context) != 0;
}

int32_t execWait(const ExecutionHost &h, double seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0 || seconds > 86400.0) {
        return kInvalidWait;
    }
    double start = 0.;
    if (!execNow(h, start)) return kHostError;
    const double end = start + seconds;
    if (!execCheckpoint(h)) return kHostError;
    for (;;) {
        double cur = 0.;
        if (!execNow(h, cur)) return kHostError;
        if (!(cur < end)) break;
        double cur2 = 0.;
        if (!execNow(h, cur2)) return kHostError;
        const double remaining = end - cur2;
        const double sleep = remaining < 0.01 ? remaining : 0.01;
        if (!h.sleep || h.sleep(h.context, sleep) == 0) return kHostError;
        if (!execCheckpoint(h)) return kHostError;
    }
    return 1;
}

void writeLe32(uint8_t *dst, uint32_t v) {
    dst[0] = uint8_t(v & 0xffu);
    dst[1] = uint8_t((v >> 8) & 0xffu);
    dst[2] = uint8_t((v >> 16) & 0xffu);
    dst[3] = uint8_t((v >> 24) & 0xffu);
}

uint32_t readLe32(const uint8_t *src) {
    return uint32_t(src[0]) | (uint32_t(src[1]) << 8) | (uint32_t(src[2]) << 16) |
           (uint32_t(src[3]) << 24);
}

double histMedian(const size_t (&hist)[256], size_t total) {
    const size_t left = (total - 1) / 2;
    const size_t right = total / 2;
    size_t count = 0;
    int first = -1;
    for (int value = 0; value < 256; ++value) {
        count += hist[value];
        if (first < 0 && left < count) first = value;
        if (right < count) {
            return double((first >= 0 ? first : value) + value) * 0.5;
        }
    }
    return 0.;
}

bool verDigit(uint16_t v) { return v >= u'0' && v <= u'9'; }

bool verIdentChar(uint16_t v) {
    return verDigit(v) || (v >= u'A' && v <= u'Z') || (v >= u'a' && v <= u'z') || v == u'-';
}

bool verIdentifiers(const uint16_t *text, size_t len, bool pre) {
    size_t i = 0;
    for (;;) {
        const size_t start = i;
        bool allDigits = true;
        while (i < len && text[i] != u'.') {
            if (!verIdentChar(text[i])) return false;
            if (!verDigit(text[i])) allDigits = false;
            ++i;
        }
        const size_t partLen = i - start;
        if (partLen == 0) return false;
        if (pre && partLen > 1 && text[start] == u'0' && allDigits) return false;
        if (i == len) break;
        ++i;
    }
    return true;
}

} // namespace

extern "C" {

int32_t okww_rs_checkpoint(const Gate *gate, uint64_t epoch, void *context,
                           int32_t (*health)(void *)) {
    if (!gate || !gate->active(epoch)) return kCancelled;
    if (!health || health(context) == 0) return kHostError;
    if (!gate->active(epoch)) return kCancelled;
    return 1;
}

int32_t okww_rs_execution_wait(const ExecutionHost *host, double seconds) {
    if (!host) return kHostError;
    return execWait(*host, seconds);
}

int32_t okww_rs_execution_until(const ExecutionHost *host, double timeout, double interval) {
    if (!host) return kHostError;
    if (!std::isfinite(timeout) || timeout < 0.0 || interval <= 0.0) {
        return kInvalidCondition;
    }
    double t0 = 0.;
    if (!execNow(*host, t0)) return kHostError;
    const double end = t0 + timeout;
    for (;;) {
        if (!execCheckpoint(*host)) return kHostError;
        int32_t cond = 0;
        if (!host->condition || host->condition(host->context, &cond) == 0) return kHostError;
        if (cond != 0) return 1;
        double tNow = 0.;
        if (!execNow(*host, tNow)) return kHostError;
        if (tNow >= end) return 0;
        double tNow2 = 0.;
        if (!execNow(*host, tNow2)) return kHostError;
        const double remaining = end - tNow2;
        const int32_t wr = execWait(*host, remaining < interval ? remaining : interval);
        if (wr != 1) return wr;
    }
}

int32_t okww_rs_frame_fresh(int64_t now, int64_t captured, int32_t present, double staleAfter) {
    if (present == 0) return 0;
    const double diff = (now >= captured)
                            ? double(uint64_t(now) - uint64_t(captured))
                            : -double(uint64_t(captured) - uint64_t(now));
    return !(diff > staleAfter * 1e9) ? 1 : 0;
}

int32_t okww_rs_watchdog(int64_t now, int32_t armed, int32_t boxConnected, int64_t heartbeat) {
    if (armed == 0) return 0;
    if (boxConnected == 0) return 1;
    if (now > heartbeat && (uint64_t(now) - uint64_t(heartbeat)) > 1'500'000'000ULL) return 2;
    return 3;
}

int32_t okww_rs_capture_recovery(int64_t now, int32_t present, int32_t stopped, int64_t *began) {
    if (present == 0 || stopped != 0) return 1;
    if (!began) return 1;
    if (*began == 0) *began = now;
    if (now >= *began && (uint64_t(now) - uint64_t(*began)) >= 120'000'000'000ULL) return 2;
    return 0;
}

int32_t okww_rs_transport_exchange(const TransportHost *host, const uint8_t *packet, size_t len,
                                   int64_t timeout, uint32_t seq, uint32_t command) {
    if (!host || !host->now || !host->send || !host->readable || !host->receive) return -1;
    if (len > 0 && !packet) return -1;
    const int32_t sent = host->send(host->context, packet, len);
    if (sent < 0 || size_t(sent) != len) return -1;
    const int64_t start = host->now(host->context);
    const int64_t deadline =
        (timeout > 0 && start > std::numeric_limits<int64_t>::max() - timeout)
            ? std::numeric_limits<int64_t>::max()
            : (timeout < 0 && start < std::numeric_limits<int64_t>::min() - timeout)
                  ? std::numeric_limits<int64_t>::min()
                  : start + timeout;
    for (;;) {
        const int64_t now = host->now(host->context);
        if (now >= deadline) break;
        const int64_t now2 = host->now(host->context);
        const uint64_t diff = (deadline > now2) ? (uint64_t(deadline) - uint64_t(now2)) : 0ULL;
        const int64_t remaining =
            diff > uint64_t(std::numeric_limits<int64_t>::max())
                ? std::numeric_limits<int64_t>::max()
                : std::max<int64_t>(1, int64_t(diff));
        if (host->readable(host->context, remaining) <= 0) break;
        uint8_t buffer[2048]{};
        const int32_t received = host->receive(host->context, buffer, sizeof(buffer));
        if (received < 16) continue;
        if (size_t(received) > sizeof(buffer)) return 0;
        if (okww_rs_matching_reply(buffer, size_t(received), seq, command) != 0) return 1;
    }
    return 0;
}

int32_t okww_rs_latency_percentiles(double *samples, size_t count, double *out2) {
    if (!out2 || count == 0 || !samples) return 0;
    std::sort(samples, samples + count, [](double a, double b) {
        if (std::isnan(a) || std::isnan(b)) return false;
        return a < b;
    });
    const double dc = double(count);
    const size_t i50 = std::max<size_t>(1, static_cast<size_t>(std::ceil(0.5 * dc))) - 1;
    const size_t i95 = std::max<size_t>(1, static_cast<size_t>(std::ceil(0.95 * dc))) - 1;
    out2[0] = samples[std::min(i50, count - 1)];
    out2[1] = samples[std::min(i95, count - 1)];
    return 1;
}

int32_t okww_rs_plan_stamina(int32_t current, int32_t reserve, int32_t total, int32_t once,
                             int32_t remaining, int32_t exact, int32_t twice, Spend *out) {
    if (!out || once <= 0 || once > 240) return 0;
    if (current < 0 || reserve < 0 || int64_t(current) + int64_t(reserve) != int64_t(total)) {
        out->used = once;
        out->repeat = remaining > once ? 1 : 0;
        return 1;
    }
    if (total < once) {
        out->used = 0;
        out->repeat = 0;
        return 1;
    }
    const bool useTwice =
        (twice != 0) &&
        (exact != 0 ? (remaining >= once * 2 && total >= once * 2)
                    : (current >= once * 2 || (remaining > once && total >= once * 2)));
    const int32_t used = once * (useTwice ? 2 : 1);
    const bool enough = (total - used >= once);
    const bool rep = enough && (exact != 0 ? (int64_t(remaining) - int64_t(used) > 0)
                                           : (int64_t(remaining) - int64_t(used) > 0 ||
                                              current - used >= once));
    out->used = used;
    out->repeat = rep ? 1 : 0;
    return 1;
}

int32_t okww_rs_daily_batch(int32_t progress, int32_t cost, int32_t available, int32_t twice,
                            int32_t *out) {
    if (!out || progress < 0 || progress > 180 || cost <= 0 || available < 0) return 0;
    const int64_t c = cost;
    const int64_t batches =
        std::min<int64_t>(twice != 0 ? 2 : 1,
                          std::min<int64_t>((180 - int64_t(progress) + c - 1) / c,
                                            int64_t(available) / c));
    *out = static_cast<int32_t>(c * batches);
    return 1;
}

int32_t okww_rs_select_card(const Card *cards, size_t count) {
    if (!cards || count == 0) return -1;
    bool style = false;
    for (size_t i = 0; i < count; ++i) {
        if (cards[i].preferred != 0) {
            style = true;
            break;
        }
    }
    auto rankBetter = [style](const Card &a, const Card &b) {
        auto tupleOf = [style](const Card &c) {
            if (style) {
                return std::tuple<bool, int32_t, bool, int64_t>(
                    c.preferred != 0, c.rarity, c.recommended != 0, -int64_t(c.x));
            }
            return std::tuple<bool, int32_t, bool, int64_t>(
                c.recommended != 0, c.rarity, false, -int64_t(c.x));
        };
        return tupleOf(a) > tupleOf(b);
    };
    size_t selected = 0;
    for (size_t i = 1; i < count; ++i) {
        if (rankBetter(cards[i], cards[selected])) selected = i;
    }
    return static_cast<int32_t>(selected);
}

int32_t okww_rs_order_items(const Item *items, size_t count, int32_t money, size_t *out,
                            size_t capacity) {
    if (capacity < count || count > size_t(std::numeric_limits<int32_t>::max())) return -1;
    if (count > 0 && (!items || !out)) return -1;
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        const Item &item = items[i];
        const bool skip = (item.hasPrice != 0) ? (item.price > money) : (item.recommended == 0);
        if (skip) continue;
        size_t pos = n;
        while (pos > 0) {
            const Item &prev = items[out[pos - 1]];
            const bool before =
                ((item.recommended != 0) != (prev.recommended != 0))
                    ? (item.recommended != 0)
                    : (item.index < prev.index);
            if (!before) break;
            out[pos] = out[pos - 1];
            --pos;
        }
        out[pos] = i;
        ++n;
    }
    return static_cast<int32_t>(n);
}

int32_t okww_rs_restart_step(Restart *state, int32_t kind, int32_t hud, int32_t realm) {
    if (!state) return 5;
    if (kind < 0 || kind > 3) return 5;
    if (kind != 0) {
        if (state->requested != 0 && kind == 2 && state->pending < 4) {
            state->pending += 1;
            return 1;
        }
        state->actions[kind - 1] += 1;
        if (state->actions[kind - 1] > 3) return 5;
        if (kind == 1) {
            state->requested = 0;
            state->loading = 0;
        } else {
            state->requested = 1;
            state->pending = 0;
        }
        return 3;
    }
    if (state->requested != 0) {
        if (hud == 0) {
            state->loading = 1;
        } else if (state->loading != 0 && realm != 0) {
            return 4;
        }
    } else if (hud != 0) {
        state->actions[3] += 1;
        if (state->actions[3] > 3) return 5;
        return 2;
    }
    return 0;
}

Gate *okww_rs_gate_new() { return new (std::nothrow) Gate(); }
void okww_rs_gate_free(Gate *ptr) { delete ptr; }
uint64_t okww_rs_gate_start(const Gate *ptr) {
    return ptr ? const_cast<Gate *>(ptr)->start() : 0;
}
void okww_rs_gate_stop(const Gate *ptr) {
    if (ptr) const_cast<Gate *>(ptr)->stop();
}
int32_t okww_rs_gate_active(const Gate *ptr, uint64_t epoch) {
    return (ptr && ptr->active(epoch)) ? 1 : 0;
}

int32_t okww_rs_pixel_round(double value, int32_t *out) {
    if (!out) return 0;
    return pixelRoundImpl(value, *out) ? 1 : 0;
}

int32_t okww_rs_key_code(const uint8_t *bytes, size_t len) {
    if (len > 0 && !bytes) return -1;
    const std::string_view key(len ? reinterpret_cast<const char *>(bytes) : "", len);
    if (key.size() == 1) {
        uint8_t c = static_cast<uint8_t>(key[0]);
        if (c >= 'A' && c <= 'Z') c = static_cast<uint8_t>(c - 'A' + 'a');
        if (c >= 'a' && c <= 'z') return 4 + int32_t(c - 'a');
        if (c >= '1' && c <= '9') return 0x1d + int32_t(c - '0');
        if (c == '0') return 0x27;
        static constexpr std::string_view sym = "-=[]\\;'`,./";
        static constexpr int32_t symCodes[] = {0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x33,
                                               0x34, 0x35, 0x36, 0x37, 0x38};
        const size_t pos = sym.find(static_cast<char>(c));
        if (pos != std::string_view::npos) return symCodes[pos];
    }
    if (key == "enter" || key == "return") return 0x28;
    if (key == "esc" || key == "escape") return 0x29;
    if (key == "backspace") return 0x2a;
    if (key == "tab") return 0x2b;
    if (key == "space") return 0x2c;
    if (key == "capslock") return 0x39;
    if (key == "insert") return 0x49;
    if (key == "home") return 0x4a;
    if (key == "pageup" || key == "page_up") return 0x4b;
    if (key == "delete") return 0x4c;
    if (key == "end") return 0x4d;
    if (key == "pagedown" || key == "page_down") return 0x4e;
    if (key == "right") return 0x4f;
    if (key == "left") return 0x50;
    if (key == "down") return 0x51;
    if (key == "up") return 0x52;
    if (key == "ctrl" || key == "lctrl" || key == "control" || key == "lcontrol" ||
        key == "ctrl_l")
        return 0xe0;
    if (key == "rctrl" || key == "rcontrol" || key == "ctrl_r") return 0xe4;
    if (key == "shift" || key == "lshift" || key == "shift_l") return 0xe1;
    if (key == "rshift" || key == "shift_r") return 0xe5;
    if (key == "alt" || key == "lalt" || key == "alt_l") return 0xe2;
    if (key == "ralt" || key == "alt_r") return 0xe6;
    if (key == "win" || key == "cmd") return 0xe3;
    if (key.size() >= 2 && (key[0] == 'f' || key[0] == 'F')) {
        std::string_view rest = key.substr(1);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.remove_prefix(1);
        while (!rest.empty() && (rest.back() == ' ' || rest.back() == '\t')) rest.remove_suffix(1);
        if (!rest.empty() && rest.front() == '+') rest.remove_prefix(1);
        if (rest.empty()) return -1;
        int32_t n = 0;
        for (char ch : rest) {
            if (ch < '0' || ch > '9') return -1;
            n = n * 10 + (ch - '0');
            if (n > 12) return -1;
        }
        if (n >= 1 && n <= 12) return 0x39 + n;
    }
    return -1;
}

void okww_rs_packet_header(uint32_t uuid, uint32_t random, uint32_t seq, uint32_t command,
                           uint8_t *out16) {
    if (!out16) return;
    writeLe32(out16 + 0, uuid);
    writeLe32(out16 + 4, random);
    writeLe32(out16 + 8, seq);
    writeLe32(out16 + 12, command);
}

int32_t okww_rs_matching_reply(const uint8_t *bytes, size_t length, uint32_t seq, uint32_t command) {
    if (!bytes || length < 16) return 0;
    return (readLe32(bytes + 8) == seq && readLe32(bytes + 12) == command) ? 1 : 0;
}

void okww_rs_mouse_report(int32_t buttons, int32_t x, int32_t y, int32_t wheel, uint8_t *out56) {
    if (!out56) return;
    std::memset(out56, 0, 56);
    writeLe32(out56 + 0, static_cast<uint32_t>(buttons));
    writeLe32(out56 + 4, static_cast<uint32_t>(x));
    writeLe32(out56 + 8, static_cast<uint32_t>(y));
    writeLe32(out56 + 12, static_cast<uint32_t>(wheel));
}

int32_t okww_rs_keyboard_report(int32_t modifiers, const int32_t *keys, size_t count, uint8_t *out12) {
    if (!out12 || count > 10) return 0;
    if (count > 0 && !keys) return 0;
    std::memset(out12, 0, 12);
    out12[0] = static_cast<uint8_t>(modifiers);
    for (size_t i = 0; i < count; ++i) {
        out12[2 + i] = static_cast<uint8_t>(keys[i]);
    }
    return 1;
}

int32_t okww_rs_garden_pixels(const uint8_t *data, int32_t width, int32_t height, size_t stride,
                              int32_t kind) {
    if (!data || width <= 0 || height <= 0) return 0;
    const size_t w = static_cast<size_t>(width);
    const size_t h = static_cast<size_t>(height);
    if (w > std::numeric_limits<size_t>::max() / 3) return 0;
    const size_t row = w * 3;
    if (stride < row) return 0;
    if (h - 1 > std::numeric_limits<size_t>::max() / stride) return 0;
    if (w > std::numeric_limits<size_t>::max() / h) return 0;
    const size_t total = w * h;
    if (kind == 1) {
        int32_t selected = 0;
        for (size_t y = 0; y < h; ++y) {
            const uint8_t *p = data + y * stride;
            for (size_t x = 0; x < w; ++x, p += 3) {
                if (p[1] > 150 && double(p[1]) > double(p[2]) * 1.15 &&
                    double(p[1]) > double(p[0]) * 1.25) {
                    ++selected;
                }
            }
        }
        return selected;
    }
    size_t hues[256]{};
    size_t saturations[256]{};
    for (size_t y = 0; y < h; ++y) {
        const uint8_t *p = data + y * stride;
        for (size_t x = 0; x < w; ++x, p += 3) {
            hues[p[0]] += 1;
            saturations[p[1]] += 1;
        }
    }
    const double hue = histMedian(hues, total);
    const double sat = histMedian(saturations, total);
    if (hue >= 12. && hue <= 45. && sat >= 100.) return 3;
    if (hue >= 118. && hue <= 165. && sat >= 45.) return 2;
    if (hue >= 75. && hue < 118. && sat >= 85.) return 1;
    return 0;
}

int32_t okww_rs_echo_simplify(char16_t *words, size_t length) {
    if (length == 0) return 1;
    if (!words) return 0;
    static constexpr char16_t kFrom[] = u"聲強調諧階段擊傷禦鳴普輔鎖棄認數據構獲養當屬選擇點擊任處返還體效攻擊";
    static constexpr char16_t kTo[]   = u"声强调谐阶段击伤御鸣普辅锁弃认数据构获养当属选择点击任处返还体效攻击";
    static_assert(sizeof(kFrom) == sizeof(kTo));
    static constexpr size_t kMapLen = sizeof(kFrom) / sizeof(char16_t) - 1;
    for (size_t i = 0; i < length; ++i) {
        const char16_t ch = words[i];
        for (size_t j = 0; j < kMapLen; ++j) {
            if (ch == kFrom[j]) {
                words[i] = kTo[j];
                break;
            }
        }
    }
    return 1;
}

int32_t okww_rs_frame_rgb32(const uint8_t *data, size_t length, int32_t width, int32_t height,
                            int32_t stride, int32_t format, int32_t bottomUp, uint8_t *out,
                            size_t outputLength, size_t outputStride) {
    if (!data || !out || width <= 0 || height <= 0 || stride < 0 || format < 0 || format > 6) {
        return 0;
    }
    const size_t w = static_cast<size_t>(width);
    const size_t h = static_cast<size_t>(height);
    const size_t s = static_cast<size_t>(stride);
    if (w > std::numeric_limits<size_t>::max() / 4 || outputStride < w * 4) return 0;
    if (h > std::numeric_limits<size_t>::max() / outputStride || outputLength < h * outputStride) {
        return 0;
    }
    auto get = [&](size_t idx, uint8_t &v) -> bool {
        if (idx >= length) return false;
        v = data[idx];
        return true;
    };
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            uint8_t bgr[3]{};
            if (format == 0 || format == 1) {
                const size_t row = (bottomUp != 0) ? (h - 1 - y) : y;
                const size_t ch = (format == 0) ? 3 : 4;
                if (row > std::numeric_limits<size_t>::max() / s ||
                    x > std::numeric_limits<size_t>::max() / ch)
                    return 0;
                const size_t start = row * s + x * ch;
                if (start + 2 >= length) return 0;
                bgr[0] = data[start];
                bgr[1] = data[start + 1];
                bgr[2] = data[start + 2];
            } else if (format == 3) {
                auto read10 = [&](size_t off, int32_t &outV) -> bool {
                    uint8_t b0 = 0, b1 = 0;
                    if (!get(off, b0) || !get(off + 1, b1)) return false;
                    const uint16_t raw = uint16_t(b0) | (uint16_t(b1) << 8);
                    outV = int32_t(raw >> 6);
                    return true;
                };
                const size_t rowOff = y * s;
                const size_t uvOff = s * h + (y / 2) * s;
                int32_t yRaw = 0, uRaw = 0, vRaw = 0;
                if (!read10(rowOff + x * 2, yRaw) || !read10(uvOff + (x & ~size_t(1)) * 2, uRaw) ||
                    !read10(uvOff + ((x & ~size_t(1)) + 1) * 2, vRaw)) {
                    return 0;
                }
                const int64_t yy = int64_t(std::max(0, yRaw - 64)) * 1220542;
                const int64_t u = int64_t(uRaw - 512);
                const int64_t v = int64_t(vRaw - 512);
                auto clip = [](int64_t val) -> uint8_t {
                    return static_cast<uint8_t>(std::clamp<int64_t>((val + (1LL << 21)) >> 22, 0, 255));
                };
                bgr[0] = clip(yy + 2116026 * u);
                bgr[1] = clip(yy - 409993 * u - 852492 * v);
                bgr[2] = clip(yy + 1673527 * v);
            } else {
                uint8_t luma = 0, uByte = 0, vByte = 0;
                if (format == 2) {
                    const size_t uv = s * h + (y / 2) * s + (x & ~size_t(1));
                    if (!get(y * s + x, luma) || !get(uv, uByte) || !get(uv + 1, vByte)) return 0;
                } else if (format == 6) {
                    const size_t uv = s * h;
                    const size_t off = (y / 2) * (s / 2) + (x / 2);
                    if (!get(y * s + x, luma) || !get(uv + off, uByte) ||
                        !get(uv + (s * h) / 4 + off, vByte)) {
                        return 0;
                    }
                } else {
                    const size_t base = y * s + (x & ~size_t(1)) * 2;
                    const bool uyvy = (format == 5);
                    if (!get(base + (x & 1) * 2 + (uyvy ? 1 : 0), luma) ||
                        !get(base + (uyvy ? 0 : 1), uByte) ||
                        !get(base + (uyvy ? 2 : 3), vByte)) {
                        return 0;
                    }
                }
                const int32_t yy = std::max(0, int32_t(luma) - 16) * 1220542;
                const int32_t u = int32_t(uByte) - 128;
                const int32_t v = int32_t(vByte) - 128;
                auto clip = [](int32_t val) -> uint8_t {
                    return static_cast<uint8_t>(std::clamp<int32_t>((val + (1 << 19)) >> 20, 0, 255));
                };
                bgr[0] = clip(yy + 2116026 * u);
                bgr[1] = clip(yy - 409993 * u - 852492 * v);
                bgr[2] = clip(yy + 1673527 * v);
            }
            const size_t at = y * outputStride + x * 4;
            out[at + 0] = bgr[0];
            out[at + 1] = bgr[1];
            out[at + 2] = bgr[2];
            out[at + 3] = 255;
        }
    }
    return 1;
}

int64_t okww_rs_diagnostic_tail_start(int64_t size) {
    return std::max<int64_t>(0, size - 65536);
}

int32_t okww_rs_capture_fourcc(uint32_t value, int32_t bits, uint8_t *out) {
    if (!out) return 0;
    uint8_t bytes[4]{};
    std::memcpy(bytes, &value, 4);
    bool ascii = true;
    for (uint8_t b : bytes) {
        if (b < 32 || b >= 127) {
            ascii = false;
            break;
        }
    }
    if (ascii) {
        std::memcpy(out, bytes, 4);
        return 4;
    }
    if (bits == 32) {
        std::memcpy(out, "RGB4", 4);
        return 4;
    }
    if (bits == 24) {
        std::memcpy(out, "RGB3", 4);
        return 4;
    }
    std::memset(out, 0, 4);
    return 0;
}

int32_t okww_rs_capture_format(const uint16_t *name, size_t length) {
    if (length > 0 && !name) return -1;
    struct Entry { const char *s; int32_t code; };
    static constexpr Entry kNames[] = {
        {"NV12", 2}, {"P010", 3}, {"YUY2", 4}, {"UYVY", 5},
        {"I420", 6}, {"IYUV", 6}, {"RGB4", 1}, {"MJPG", 7}, {"RGB3", 0},
    };
    for (const auto &e : kNames) {
        const size_t n = std::strlen(e.s);
        if (n == length) {
            bool eq = true;
            for (size_t i = 0; i < n; ++i) {
                if (name[i] != uint16_t(uint8_t(e.s[i]))) {
                    eq = false;
                    break;
                }
            }
            if (eq) return e.code;
        }
    }
    return -1;
}

double okww_rs_capture_rate(int64_t period) {
    const double p = double(period);
    const double v = 1e7 / p;
    const double rounded = std::round(v);
    if (rounded > 0. && std::abs(p - 1e7 / rounded) <= 1.) return rounded;
    return std::round(v * 1000.) / 1000.;
}

int32_t okww_rs_capture_payload(size_t length, int32_t stride, int32_t height, int32_t format) {
    size_t expected = static_cast<size_t>(stride) * static_cast<size_t>(height);
    if (format == 2 || format == 3 || format == 6) expected = (expected * 3) / 2;
    if (format != 7 && length < expected) return 1;
    if (length > 256ULL * 1024ULL * 1024ULL) return 2;
    return 0;
}

int32_t okww_rs_capture_recent(int64_t now, int64_t back) {
    return (now - back < 1'000'000'000LL) ? 1 : 0;
}

double okww_rs_capture_fps(size_t count, int64_t back, int64_t front) {
    return double(count - 1) * 1e9 / double(back - front);
}

int32_t okww_rs_capture_stride(int32_t width, int32_t format) {
    switch (format) {
    case 0: return ((width * 3) + 3) & ~3;
    case 1: return width * 4;
    case 3:
    case 4:
    case 5: return width * 2;
    default: return width;
    }
}

int32_t okww_rs_capture_bottom(int32_t height, int32_t format) {
    return (height > 0 && (format == 0 || format == 1)) ? 1 : 0;
}

int64_t okww_rs_capture_timer_due(int64_t remaining) {
    return -std::max<int64_t>(remaining / 100, 1);
}

int32_t okww_rs_capture_recovery_expired(int64_t now, int64_t began) {
    return ((now - began) > 120'000'000'000LL) ? 1 : 0;
}

int32_t okww_rs_desktop_hid(int32_t usage, int32_t down, uint32_t *out) {
    if (!out) return 0;
    struct CodePair { int32_t usage; uint32_t code; };
    static constexpr CodePair kCodes[] = {
        {4, 0x1e},   {5, 0x30},   {6, 0x2e},   {7, 0x20},   {8, 0x12},   {9, 0x21},
        {10, 0x22},  {11, 0x23},  {12, 0x17},  {13, 0x24},  {14, 0x25},  {15, 0x26},
        {16, 0x32},  {17, 0x31},  {18, 0x18},  {19, 0x19},  {20, 0x10},  {21, 0x13},
        {22, 0x1f},  {23, 0x14},  {24, 0x16},  {25, 0x2f},  {26, 0x11},  {27, 0x2d},
        {28, 0x15},  {29, 0x2c},  {30, 2},     {31, 3},     {32, 4},     {33, 5},
        {34, 6},     {35, 7},     {36, 8},     {37, 9},     {38, 10},    {39, 11},
        {40, 0x1c},  {41, 1},     {42, 0xe},   {43, 0xf},   {44, 0x39},  {45, 0xc},
        {46, 0xd},   {47, 0x1a},  {48, 0x1b},  {49, 0x2b},  {50, 0x2b},  {51, 0x27},
        {52, 0x28},  {53, 0x29},  {54, 0x33},  {55, 0x34},  {56, 0x35},  {57, 0x3a},
        {58, 0x3b},  {59, 0x3c},  {60, 0x3d},  {61, 0x3e},  {62, 0x3f},  {63, 0x40},
        {64, 0x41},  {65, 0x42},  {66, 0x43},  {67, 0x44},  {68, 0x57},  {69, 0x58},
        {70, 0x137}, {71, 0x46},  {73, 0x152}, {74, 0x147}, {75, 0x149}, {76, 0x153},
        {77, 0x14f}, {78, 0x151}, {79, 0x14d}, {80, 0x14b}, {81, 0x150}, {82, 0x148},
        {83, 0x45},  {84, 0x135}, {85, 0x37},  {86, 0x4a},  {87, 0x4e},  {88, 0x11c},
        {89, 0x4f},  {90, 0x50},  {91, 0x51},  {92, 0x4b},  {93, 0x4c},  {94, 0x4d},
        {95, 0x47},  {96, 0x48},  {97, 0x49},  {98, 0x52},  {99, 0x53},  {100, 0x56},
        {101, 0x15d},{224, 0x1d}, {225, 0x2a}, {226, 0x38}, {227, 0x15b},{228, 0x11d},
        {229, 0x36}, {230, 0x138},{231, 0x15c},
    };
    for (const auto &pair : kCodes) {
        if (pair.usage == usage) {
            out[0] = pair.code & 0xffu;
            out[1] = 8u | ((pair.code & 0x100u) != 0 ? 1u : 0u) | (down != 0 ? 0u : 2u);
            return 1;
        }
    }
    return 0;
}

int32_t okww_rs_desktop_absolute(int32_t x, int32_t y, int32_t left, int32_t top, int32_t width,
                                 int32_t height, int32_t contains, int32_t *out) {
    if (!out || width < 2 || height < 2 || contains == 0) return 0;
    out[0] = static_cast<int32_t>(std::llround(double(x - left) * 65535. / double(width - 1)));
    out[1] = static_cast<int32_t>(std::llround(double(y - top) * 65535. / double(height - 1)));
    return 1;
}

double okww_rs_controller_elapsed_ms(int64_t now, int64_t began) {
    return double(now - began) / 1e6;
}

int32_t okww_rs_controller_map_point(int32_t x, int32_t y, int32_t width, int32_t height,
                                     int32_t left, int32_t top, int32_t rectWidth,
                                     int32_t rectHeight, int32_t *out) {
    if (!out || width == 0 || height == 0) return 0;
    out[0] = left + static_cast<int32_t>(int64_t(x) * int64_t(rectWidth) / int64_t(width));
    out[1] = top + static_cast<int32_t>(int64_t(y) * int64_t(rectHeight) / int64_t(height));
    return 1;
}

int32_t okww_rs_backend_simulation(int32_t width, int32_t height, int32_t stride, uint8_t *output,
                                   size_t length) {
    if (!output || width <= 0 || height <= 0) return 0;
    if (int64_t(width) * 3 > int64_t(stride)) return 0;
    const size_t w = static_cast<size_t>(width);
    const size_t h = static_cast<size_t>(height);
    const size_t s = static_cast<size_t>(stride);
    if (h > std::numeric_limits<size_t>::max() / s || s * h > length) return 0;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            const size_t i = y * s + x * 3;
            output[i + 0] = static_cast<uint8_t>(x * 255 / w);
            output[i + 1] = static_cast<uint8_t>(y * 255 / h);
            output[i + 2] = 80;
        }
    }
    return 1;
}

uint64_t okww_rs_backend_simulation_sequence(int64_t stamp) {
    return static_cast<uint64_t>(stamp / 16'666'667LL);
}

int32_t okww_rs_backend_recovery_timed_out(int64_t now, int64_t began) {
    return ((now - began) >= 120'000'000'000LL) ? 1 : 0;
}

int32_t okww_rs_version_parse(const uint16_t *text, size_t len, ParsedVersion *out) {
    if (!out) return 0;
    if (len > 0 && !text) return 0;
    const size_t end = len - ((len > 0 && text[len - 1] == u'\n') ? 1 : 0);
    size_t at = (end > 0 && text[0] == u'v') ? 1 : 0;
    ParsedVersion result{};
    for (int i = 0; i < 3; ++i) {
        const size_t start = at;
        uint64_t number = 0;
        while (at < end && verDigit(text[at])) {
            const uint64_t d = static_cast<uint64_t>(text[at] - u'0');
            if (number > (std::numeric_limits<uint64_t>::max() - d) / 10) return 0;
            number = number * 10 + d;
            ++at;
        }
        if (at == start || (at - start > 1 && text[start] == u'0')) return 0;
        result.numbers[i] = number;
        if (i < 2) {
            if (at >= end || text[at] != u'.') return 0;
            ++at;
        }
    }
    if (at < end && text[at] == u'-') {
        ++at;
        result.preStart = at;
        while (at < end && text[at] != u'+') ++at;
        result.preLength = at - result.preStart;
        if (!verIdentifiers(text + result.preStart, result.preLength, true)) return 0;
    }
    if (at < end && text[at] == u'+') {
        ++at;
        if (!verIdentifiers(text + at, end - at, false)) return 0;
        at = end;
    }
    if (at != end) return 0;
    *out = result;
    return 1;
}

int32_t okww_rs_version_compare(const VersionView *a, const VersionView *b, int32_t *out) {
    if (!a || !b || !out) return 0;
    if ((a->count > 0 && !a->pre) || (b->count > 0 && !b->pre)) return 0;
    int ord = 0;
    bool decided = false;
    for (int i = 0; i < 3; ++i) {
        if (a->numbers[i] != b->numbers[i]) {
            ord = (a->numbers[i] < b->numbers[i]) ? -1 : 1;
            decided = true;
            break;
        }
    }
    if (!decided) {
        const bool aEmpty = (a->count == 0);
        const bool bEmpty = (b->count == 0);
        if (aEmpty != bEmpty) {
            ord = aEmpty ? 1 : -1;
            decided = true;
        }
    }
    if (!decided) {
        const size_t minCount = std::min(a->count, b->count);
        for (size_t i = 0; i < minCount; ++i) {
            const WideView &ap = a->pre[i];
            const WideView &bp = b->pre[i];
            if ((ap.length > 0 && !ap.data) || (bp.length > 0 && !bp.data)) return 0;
            if (ap.length == bp.length &&
                (ap.length == 0 || std::memcmp(ap.data, bp.data, ap.length * sizeof(uint16_t)) == 0)) {
                continue;
            }
            auto allDigits = [](const WideView &w) {
                for (size_t j = 0; j < w.length; ++j) {
                    if (!verDigit(w.data[j])) return false;
                }
                return true;
            };
            const bool an = allDigits(ap);
            const bool bn = allDigits(bp);
            if (an != bn) {
                ord = bn ? 1 : -1;
            } else if (an && ap.length != bp.length) {
                ord = (ap.length < bp.length) ? -1 : 1;
            } else {
                const size_t m = std::min(ap.length, bp.length);
                int cmp = 0;
                for (size_t j = 0; j < m; ++j) {
                    if (ap.data[j] != bp.data[j]) {
                        cmp = (ap.data[j] < bp.data[j]) ? -1 : 1;
                        break;
                    }
                }
                if (cmp == 0 && ap.length != bp.length) cmp = (ap.length < bp.length) ? -1 : 1;
                ord = cmp;
            }
            decided = true;
            break;
        }
    }
    if (!decided) {
        if (a->count != b->count) ord = (a->count < b->count) ? -1 : 1;
    }
    *out = ord;
    return 1;
}

} // extern "C"

} // namespace okww::rust
