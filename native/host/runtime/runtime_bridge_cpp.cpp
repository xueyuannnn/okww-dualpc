#include "echo_detection_abi.hpp"
#include "image_geometry_abi.hpp"
#include "image_pixels_abi.hpp"
#include "ocr_numeric_abi.hpp"
#include "task_registry_abi.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>
#include <utility>
#include <vector>

namespace okww::rust {

struct EchoDetections {
    std::vector<EchoDetection> items;
};

namespace {

bool checkCkpt(const EchoCheckpoint &ckpt, bool active) {
    return !active || (ckpt.invoke && ckpt.invoke(ckpt.context) == 1);
}

bool screenLess(const EchoDetection &a, const EchoDetection &b) {
    const bool row = !(a.y > b.y + b.height || a.y + a.height < b.y);
    int32_t delta = row ? (a.x - b.x) : (a.y - b.y);
    if (delta == 0) delta = row ? (a.y - b.y) : (a.x - b.x);
    if (delta == 0) delta = static_cast<int32_t>(a.confidence * 1000. - b.confidence * 1000.);
    if (delta == 0) delta = (a.category != 0 ? 1 : 0) - (b.category != 0 ? 1 : 0);
    return delta < 0;
}

bool geomRound(double v, int32_t &out, int32_t &err) {
    if (okww_rs_pixel_round(v, &out) == 0) {
        err = 0;
        return false;
    }
    return true;
}

bool geomAxis(double value, double before, double after, double scale, bool center, int32_t &out,
              int32_t &err) {
    if (center) {
        return geomRound(after * 0.5 + (value - before * 0.5) * scale, out, err);
    }
    if (value > before / 2.) {
        int32_t r = 0;
        if (!geomRound((before - value) * scale, r, err)) return false;
        out = static_cast<int32_t>(after) - r;
        return true;
    }
    return geomRound(value * scale, out, err);
}

bool geomGamePoint(double width, double height, double x, double y, bool hc, bool vc,
                   int32_t (&out)[4], int32_t &err) {
    if (width <= 0. || height <= 0. || !std::isfinite(x) || !std::isfinite(y)) {
        err = 1;
        return false;
    }
    if (std::abs(width / height - 16. / 9.) <= 0.01) {
        out[0] = static_cast<int32_t>(width * x);
        out[1] = static_cast<int32_t>(height * y);
        out[2] = 0;
        out[3] = 0;
        return true;
    }
    const double base = height * 16. / 9.;
    const double scale = std::min(width / base, 1.);
    int32_t gx = 0, gy = 0;
    if (!geomAxis(x * base, base, width, scale, hc, gx, err)) return false;
    if (!geomAxis(y * height, height, height, scale, vc, gy, err)) return false;
    out[0] = gx;
    out[1] = gy;
    out[2] = 0;
    out[3] = 0;
    return true;
}

} // namespace

extern "C" {

int32_t okww_rs_toolbox_intro(int32_t intro, int32_t previous) {
    return (intro != 0 || previous != 0) ? 1 : 0;
}

int32_t okww_rs_echo_layout(int32_t width, int32_t height, int32_t targetWidth, int32_t targetHeight,
                            double *out5) {
    if (!out5 || width <= 0 || height <= 0) return 0;
    const double gain =
        std::min(double(targetWidth) / double(width), double(targetHeight) / double(height));
    int32_t w = 0, h = 0, left = 0, top = 0;
    if (okww_rs_pixel_round(double(width) * gain, &w) == 0 ||
        okww_rs_pixel_round(double(height) * gain, &h) == 0 ||
        okww_rs_pixel_round(double(targetWidth - w) / 2. - 0.1, &left) == 0 ||
        okww_rs_pixel_round(double(targetHeight - h) / 2. - 0.1, &top) == 0) {
        return 0;
    }
    out5[0] = gain;
    out5[1] = double(w);
    out5[2] = double(h);
    out5[3] = double(left);
    out5[4] = double(top);
    return 1;
}

int32_t okww_rs_echo_tensor(const uint8_t *data, size_t width, size_t height, size_t stride,
                            float *out, size_t capacity) {
    if (!data || !out || width == 0 || height == 0) return 0;
    if (width > std::numeric_limits<size_t>::max() / 3) return 0;
    const size_t row = width * 3;
    if (stride < row || height > std::numeric_limits<size_t>::max() / row) return 0;
    const size_t count = row * height;
    if (capacity < count) return 0;
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            for (size_t c = 0; c < 3; ++c) {
                out[c * height * width + y * width + x] =
                    float(data[y * stride + x * 3 + 2 - c]) / 255.f;
            }
        }
    }
    return 1;
}

EchoDetections *okww_rs_echo_postprocess(const EchoPrediction *p, const EchoCheckpoint *ckpt,
                                         int32_t *status) {
    if (!status) return nullptr;
    *status = -4;
    if (!p || !ckpt || p->channels < 5 || p->channels > 1000) return nullptr;
    if (p->rows > 0 && p->channels > std::numeric_limits<size_t>::max() / p->rows) return nullptr;
    if (p->channels * p->rows != p->length) return nullptr;
    if (p->length > 0 && !p->scores) return nullptr;
    try {
        struct Cand { EchoDetection det; size_t row; };
        std::vector<Cand> candidates;
        const bool check = (p->checkpoints != 0);
        for (size_t row = 0; row < p->rows; ++row) {
            if (row % 256 == 0 && !checkCkpt(*ckpt, check)) {
                *status = -2;
                return nullptr;
            }
            float confidence = p->scores[4 * p->rows + row];
            size_t category = 0;
            for (size_t c = 5; c < p->channels; ++c) {
                const float s = p->scores[c * p->rows + row];
                if (s > confidence) {
                    confidence = s;
                    category = c - 4;
                }
            }
            if (!std::isfinite(confidence) || double(confidence) <= p->threshold ||
                (p->label != -1 && int32_t(category) != p->label)) {
                continue;
            }
            const float x = p->scores[row] - float(p->left);
            const float y = p->scores[p->rows + row] - float(p->top);
            const float bw = p->scores[2 * p->rows + row];
            const float bh = p->scores[3 * p->rows + row];
            const float ratio = float(p->gain);
            const float values[4] = {(x - bw / 2.f) / ratio, (y - bh / 2.f) / ratio, bw / ratio,
                                     bh / ratio};
            for (float v : values) {
                if (!std::isfinite(v) || std::abs(v) > 10000000.f) {
                    *status = -1;
                    return nullptr;
                }
            }
            const int32_t dx = static_cast<int32_t>(values[0]);
            const int32_t dy = static_cast<int32_t>(values[1]);
            const int32_t dw = static_cast<int32_t>(values[2]);
            const int32_t dh = static_cast<int32_t>(values[3]);
            if (dw > 0 && dh > 0) {
                candidates.push_back(Cand{
                    EchoDetection{dx, dy, dw, dh, static_cast<int32_t>(category), 0,
                                  double(confidence)},
                    row});
            }
        }
        std::sort(candidates.begin(), candidates.end(), [](const Cand &a, const Cand &b) {
            if (b.det.confidence != a.det.confidence) {
                if (std::isnan(a.det.confidence) || std::isnan(b.det.confidence)) return false;
                return b.det.confidence < a.det.confidence;
            }
            return a.row < b.row;
        });
        std::vector<EchoDetection> kept;
        for (const auto &c : candidates) {
            if (!checkCkpt(*ckpt, check)) {
                *status = -2;
                return nullptr;
            }
            const EchoDetection &cand = c.det;
            bool suppressed = false;
            for (const auto &prior : kept) {
                const int32_t iw = std::min(cand.x + cand.width, prior.x + prior.width) -
                                   std::max(cand.x, prior.x);
                const int32_t ih = std::min(cand.y + cand.height, prior.y + prior.height) -
                                   std::max(cand.y, prior.y);
                const double area = (iw > 0 && ih > 0) ? double(iw) * double(ih) : 0.;
                const double total = double(cand.width) * double(cand.height) +
                                     double(prior.width) * double(prior.height) - area;
                if (total > 0. && area / total > 0.45) {
                    suppressed = true;
                    break;
                }
            }
            if (!suppressed) kept.push_back(cand);
        }
        size_t run = std::min<size_t>(2, kept.size());
        if (kept.size() > 1) {
            const bool descending = screenLess(kept[1], kept[0]);
            while (run < kept.size() && screenLess(kept[run], kept[run - 1]) == descending) {
                ++run;
            }
            if (descending) std::reverse(kept.begin(), kept.begin() + run);
        }
        for (size_t i = run; i < kept.size(); ++i) {
            const EchoDetection item = kept[i];
            size_t low = 0, high = i;
            while (low < high) {
                const size_t mid = (low + high) / 2;
                if (screenLess(item, kept[mid])) {
                    high = mid;
                } else {
                    low = mid + 1;
                }
            }
            for (size_t j = i; j > low; --j) kept[j] = kept[j - 1];
            kept[low] = item;
        }
        auto *out = new (std::nothrow) EchoDetections{std::move(kept)};
        *status = out ? 1 : -3;
        return out;
    } catch (const std::bad_alloc &) {
        *status = -3;
        return nullptr;
    }
}

size_t okww_rs_echo_detection_count(const EchoDetections *value) {
    return value ? value->items.size() : 0;
}

int32_t okww_rs_echo_detections(const EchoDetections *value, EchoDetection *out, size_t capacity) {
    if (!value || capacity < value->items.size()) return 0;
    if (value->items.empty()) return 1;
    if (!out) return 0;
    std::memcpy(out, value->items.data(), value->items.size() * sizeof(EchoDetection));
    return 1;
}

void okww_rs_echo_detection_free(EchoDetections *value) { delete value; }

int32_t okww_rs_ocr_normalized(const uint8_t *data, size_t width, size_t height, size_t stride,
                               size_t outputWidth, int32_t detector, float *out, size_t capacity) {
    if (!data || !out || width == 0 || height == 0 || width > outputWidth) return 0;
    if (width > std::numeric_limits<size_t>::max() / 3 || stride < width * 3) return 0;
    if (outputWidth > std::numeric_limits<size_t>::max() / 3) return 0;
    const size_t ow3 = outputWidth * 3;
    if (height > std::numeric_limits<size_t>::max() / ow3 || capacity < ow3 * height) return 0;
    static constexpr float kMean[3] = {0.485f, 0.456f, 0.406f};
    static constexpr float kDev[3] = {0.229f, 0.224f, 0.225f};
    const bool det = (detector != 0);
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            for (size_t c = 0; c < 3; ++c) {
                const float val = float(data[y * stride + x * 3 + c]);
                out[c * height * outputWidth + y * outputWidth + x] =
                    det ? ((val / 255.f - kMean[c]) / kDev[c]) : (val / 127.5f - 1.f);
            }
        }
    }
    return 1;
}

int32_t okww_rs_image_geometry(int32_t kind, const double *args, size_t count, int32_t *out4) {
    if (!out4 || (count > 0 && !args)) return -5;
    int32_t res[4]{};
    int32_t err = 4;
    bool ok = false;
    if (kind == 0 && count == 10) {
        const double sw = args[4], sh = args[5], tw = args[6], th = args[7];
        if (sw <= 0. || sh <= 0. || tw <= 0. || th <= 0.) {
            err = 3;
        } else {
            const double scale = std::min(tw / sw, th / sh);
            int32_t r0 = 0, r1 = 0, r2 = 0, r3 = 0;
            if (geomAxis(args[0], sw, tw, scale, args[8] != 0., r0, err) &&
                geomAxis(args[1], sh, th, scale, args[9] != 0., r1, err) &&
                geomRound(args[2] * scale, r2, err) &&
                geomRound(args[3] * scale, r3, err)) {
                res[0] = r0;
                res[1] = r1;
                res[2] = std::max(r2, 1);
                res[3] = std::max(r3, 1);
                ok = true;
            }
        }
    } else if (kind == 1 && count == 6) {
        int32_t x = 0, y = 0, r = 0, b = 0;
        if (geomRound(args[0] * args[2], x, err) && geomRound(args[1] * args[3], y, err) &&
            geomRound(args[0] * args[4], r, err) && geomRound(args[1] * args[5], b, err)) {
            res[0] = x;
            res[1] = y;
            res[2] = r - x;
            res[3] = b - y;
            ok = true;
        }
    } else if (kind == 2 && count == 6) {
        ok = geomGamePoint(args[0], args[1], args[2], args[3], args[4] != 0., args[5] != 0., res, err);
    } else if (kind == 3 && count == 9) {
        const double w = args[0], h = args[1], x = args[2], y = args[3], right = args[4],
                     bottom = args[5];
        const bool hc = args[6] != 0., vc = args[7] != 0., empty = args[8] != 0.;
        if (empty || right < x || bottom < y) {
            err = 2;
        } else {
            const bool resized = std::abs(w / h - 16. / 9.) > 0.01;
            const double base = resized ? h * 16. / 9. : w;
            const double scale = std::min(w / base, 1.);
            int32_t pt[4]{};
            bool ptOk = false;
            if (resized) {
                ptOk = geomGamePoint(w, h, x, y, hc, vc, pt, err);
            } else {
                ptOk = geomRound(x * w, pt[0], err) && geomRound(y * h, pt[1], err);
            }
            if (ptOk) {
                const double rw = resized ? (right * base - x * base) * scale : (right - x) * base;
                const double rh = resized ? (bottom * h - y * h) * scale : (bottom - y) * h;
                int32_t outW = 0, outH = 0;
                if (geomRound(rw, outW, err) && geomRound(rh, outH, err)) {
                    res[0] = pt[0];
                    res[1] = pt[1];
                    res[2] = outW;
                    res[3] = outH;
                    ok = true;
                }
            }
        }
    }
    if (!ok) return -err - 1;
    std::memcpy(out4, res, sizeof(res));
    return 1;
}

int32_t okww_rs_p010_reduce(const uint8_t *data, size_t width, size_t height, size_t stride,
                            uint8_t *out, size_t outputStride) {
    if (!data || !out || width == 0 || height == 0) return 0;
    if (width > std::numeric_limits<size_t>::max() / 2) return 0;
    if (stride < width * 2 || outputStride < width) return 0;
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            const size_t i = y * stride + x * 2;
            const uint16_t raw = uint16_t(data[i]) | (uint16_t(data[i + 1]) << 8);
            out[y * outputStride + x] = static_cast<uint8_t>(raw >> 8);
        }
    }
    return 1;
}

int32_t okww_rs_business_task_kind(const uint8_t *id, size_t length) {
    if (length > 0 && !id) return -1;
    const std::string_view sv(length ? reinterpret_cast<const char *>(id) : "", length);
    if (sv == "RemoteMouseResetTask") return 0;
    if (sv == "AutoCombatTask") return 1;
    if (sv == "MultiAccountDailyTask") return 2;
    if (sv == "DailyTask" || sv == "DailyTask2") return 3;
    if (sv == "FarmEchoTask" || sv == "FarmEchoTask2") return 4;
    if (sv == "NightmareNestTask") return 5;
    if (sv.size() >= 9 && sv.substr(0, 9) == "TacetTask") return 6;
    if (sv.size() >= 11 && sv.substr(0, 11) == "ForgeryTask") return 7;
    if (sv.size() >= 14 && sv.substr(0, 14) == "SimulationTask") return 8;
    if (sv == "GardenTask") return 9;
    if (sv == "MergeEchoTask") return 10;
    if (sv == "EnhanceEchoTask") return 11;
    if (sv == "ChangeEchoTask") return 12;
    if (sv == "GalGameTask") return 13;
    if (sv == "RahaiBlocksTask") return 14;
    if (sv == "CultivationTask") return 15;
    if (sv == "TowerTask") return 16;
    if (sv == "WastesTask") return 17;
    if (sv == "MatrixTask") return 18;
    return -1;
}

} // extern "C"

} // namespace okww::rust
