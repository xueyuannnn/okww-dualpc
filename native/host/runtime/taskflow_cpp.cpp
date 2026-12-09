#include "task_abi.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <vector>

namespace okww::rust {
namespace {

constexpr int32_t kHostError = -1;
constexpr int32_t kInvalidWait = -2;
constexpr int32_t kInvalidAction = -3;

struct HostError {
    int32_t code = kHostError;
};

constexpr char kConfirmsRaw[] =
    "confirm_btn_hcenter_vcenter\0confirm_btn_highlight_hcenter_vcenter";
constexpr std::string_view kConfirms(kConfirmsRaw, sizeof(kConfirmsRaw) - 1);
constexpr std::string_view kLogin =
    "\xE7\x99\xBB\xE5\xBD\x95|\xE7\x99\xBB\xE5\x85\xA5|Log|\xE7\x82\xB9\xE5\x87\xBB\xE8\xBF\x9E\xE6\x8E\xA5|Click to Connect";
constexpr std::string_view kTitleConnect =
    "^(?:\xE7\x82\xB9\xE5\x87\xBB\xE8\xBF\x9E\xE6\x8E\xA5|\xE9\xBB\x9E\xE6\x93\x8A\xE9\x80\xA3\xE6\x8E\xA5|Click to Connect)$";

double cppMaxZero(double v) { return v > 0. ? v : 0.; }

struct TaskRunner {
    const TaskHost &host;

    std::array<double, 3> call(TaskOp op, std::initializer_list<double> args = {}) const {
        std::array<double, 3> out{};
        if (host.invoke(host.context, int32_t(op), args.size() ? args.begin() : nullptr,
                        args.size(), out.data()) != 1) {
            throw HostError{kHostError};
        }
        return out;
    }

    double value(TaskOp op, std::initializer_list<double> args = {}) const {
        return call(op, args)[0];
    }

    double scalar(TaskOp op, std::initializer_list<double> args = {}) const {
        return call(op, args)[0];
    }

    bool flag(TaskOp op, std::initializer_list<double> args = {}) const {
        return value(op, args) != 0.;
    }

    void action(TaskOp op, std::initializer_list<double> args = {}) const {
        (void)call(op, args);
    }

    double now() const { return value(TaskOp::Now); }

    double query(int32_t kind, std::string_view name,
                 std::initializer_list<double> args = {}) const {
        if (!host.query) throw HostError{kHostError};
        std::array<double, 3> out{};
        if (host.query(host.context, kind, reinterpret_cast<const uint8_t *>(name.data()),
                       name.size(), args.size() ? args.begin() : nullptr, args.size(),
                       out.data()) != 1) {
            throw HostError{kHostError};
        }
        return out[0];
    }

    template <class Pred> bool waitFor(Pred &&pred, double timeout) const {
        if (!std::isfinite(timeout) || timeout < 0.) throw HostError{kInvalidWait};
        const double deadline = now() + timeout;
        for (;;) {
            action(TaskOp::Checkpoint);
            action(TaskOp::Refresh);
            if (pred()) return true;
            const double cur = now();
            if (cur >= deadline) return false;
            const double rem = deadline - cur;
            action(TaskOp::Wait, {rem < 0.05 ? rem : 0.05});
        }
    }

    static double mRound(double v) {
        if (!std::isfinite(v)) throw HostError{kInvalidAction};
        const double r = std::nearbyint(v);
        if (r < double(std::numeric_limits<int32_t>::min()) ||
            r > double(std::numeric_limits<int32_t>::max())) {
            throw HostError{kInvalidAction};
        }
        return double(int32_t(r));
    }

    std::array<double, 4> mRect(size_t slot, bool matched) const {
        const TaskOp op = matched ? TaskOp::MatchField : TaskOp::AreaField;
        std::array<double, 4> rect{};
        for (size_t i = 0; i < 4; ++i) rect[i] = value(op, {double(slot), double(i)});
        return rect;
    }

    void mPixels(size_t slot, std::array<double, 4> r) const {
        action(TaskOp::SetPixelArea, {double(slot), r[0], r[1], r[2], r[3]});
    }

    bool mFind(std::string_view name, size_t slot, double threshold, double h, double v) const {
        return query(0, name, {double(slot), threshold, h, v, 0., -1., 1.}) != 0.;
    }

    bool mAny(std::string_view names, size_t slot, double threshold, double h, double v) const {
        size_t pos = 0;
        while (pos <= names.size()) {
            const size_t nul = names.find('\0', pos);
            const auto part =
                nul == std::string_view::npos ? names.substr(pos) : names.substr(pos, nul - pos);
            if (mFind(part, slot, threshold, h, v)) return true;
            if (nul == std::string_view::npos) break;
            pos = nul + 1;
        }
        return false;
    }

    void mSleep(double seconds) const { action(TaskOp::Sleep, {seconds}); }
    void mClick(size_t slot, double after) const { action(TaskOp::ClickMatch, {double(slot), after}); }
    void mArea(size_t slot, std::array<double, 4> c, bool hc, bool vc) const {
        action(TaskOp::SetArea, {double(slot), c[0], c[1], c[2], c[3], double(hc ? 1 : 0),
                                 double(vc ? 1 : 0), 0.});
    }
    size_t mText(size_t lines, size_t area) const {
        return size_t(query(2, "", {double(lines), double(area), 0.8}));
    }
    bool mMatch(std::string_view pattern, size_t lines, size_t target) const {
        return query(3, pattern, {double(lines), double(target)}) != 0.;
    }

    void refresh() const {
        action(TaskOp::Checkpoint);
        bool present = flag(TaskOp::ReadFrame);
        bool recovering = false;
        if (!present && flag(TaskOp::HasRecovery)) {
            recovering = flag(TaskOp::Recovering);
            if (!recovering) present = flag(TaskOp::ReadFrame);
        }
        if (!present && recovering) {
            action(TaskOp::ReleaseInput);
            const double began = now();
            double reported = -1.;
            while (!present && now() - began < 120.) {
                const double elapsed = now() - began;
                if ((reported < 0. || elapsed - reported >= 1.) &&
                    flag(TaskOp::RecoveryInfo, {0., elapsed})) {
                    reported = elapsed;
                }
                action(TaskOp::Wait, {0.1});
                present = flag(TaskOp::ReadFrame);
                if (!present && !flag(TaskOp::Recovering)) {
                    present = flag(TaskOp::ReadFrame);
                    break;
                }
            }
            if (present) action(TaskOp::RecoveryInfo, {1., 0.});
        }
        if (!present) throw HostError{-4};
        action(TaskOp::CommitFrame);
    }

    void sleep(double seconds) const {
        if (!std::isfinite(seconds) || !(seconds >= 0. && seconds <= 86400.)) {
            throw HostError{kInvalidWait};
        }
        const double began = now();
        action(TaskOp::MonthlyWindow);
        action(TaskOp::Wait, {std::max(0., seconds - (now() - began))});
        action(TaskOp::Refresh);
    }

    static std::array<double, 3> partyFromMarkers(uint8_t mask, double knownSize) {
        const int found = std::popcount(mask);
        if (found == 2) {
            int current = 0;
            for (int i = 0; i < 3; ++i) {
                if ((mask & (1u << i)) == 0) {
                    current = i;
                    break;
                }
            }
            return {1., double(current), 3.};
        }
        if (found == 1 && (knownSize == 3. || (mask & 4u) != 0)) return {1., -1., 3.};
        if (mask == 2) return {1., 0., 2.};
        if (mask == 1) return {1., 1., 2.};
        return {0., -1., 0.};
    }

    std::array<double, 3> publishPartyMarkers(uint8_t mask) const {
        const auto state = call(TaskOp::RemotePartyState, {double(mask)});
        const auto res = partyFromMarkers(mask, state[0]);
        if (res[0] != 0.) action(TaskOp::SetLoggedIn, {1.});
        return res;
    }

    std::array<double, 3> party() const {
        int found = 0, current = -1;
        for (int i = 0; i < 3; ++i) {
            if (flag(TaskOp::PartyProbe, {double(i), 0.}) ||
                flag(TaskOp::PartyProbe, {double(i), 1.})) {
                found += 1;
            } else if (current < 0) {
                current = i;
            }
        }
        const bool visible = found == 1 || found == 2;
        if (visible) action(TaskOp::SetLoggedIn, {1.});
        return {double(visible ? 1 : 0), visible ? double(current) : -1., double(found + 1)};
    }

    std::array<double, 3> localParty() const {
        uint8_t mask = 0;
        for (int i = 0; i < 3; ++i) {
            if (flag(TaskOp::PartyProbe, {double(i), 0.}) ||
                flag(TaskOp::PartyProbe, {double(i), 1.})) {
                mask |= uint8_t(1u << i);
            }
        }
        return publishPartyMarkers(mask);
    }

    std::array<double, 3> remoteParty() const {
        uint8_t mask = 0;
        for (int i = 0; i < 3; ++i) {
            if (flag(TaskOp::PartyProbe, {double(i), 0.}) ||
                flag(TaskOp::PartyProbe, {double(i), 1.})) {
                mask |= uint8_t(1u << i);
            }
        }
        if (std::popcount(mask) < 2) {
            uint8_t strong = mask, weak = mask;
            for (int i = 0; i < 3; ++i) {
                if ((mask & (1u << i)) == 0) {
                    const auto score = call(TaskOp::PartyProbe, {double(i), 2.});
                    if (score[0] != 0.) strong |= uint8_t(1u << i);
                    if (score[1] != 0.) weak |= uint8_t(1u << i);
                }
            }
            if (strong != 0 && std::popcount(weak) == 2) mask = weak;
        }
        return publishPartyMarkers(mask);
    }

    bool monthlyCard() const {
        if (!flag(TaskOp::MonthlyEnabled)) return false;
        bool clicked = false;
        for (int i = 0; i < 3; ++i) {
            const bool monthly = flag(TaskOp::MonthlyTemplate) || flag(TaskOp::MonthlyText);
            const bool reward = !monthly && flag(TaskOp::RewardText);
            if (!monthly && !reward) return clicked;
            action(TaskOp::MonthlyInfo, {double(monthly ? 1 : 0)});
            action(TaskOp::ClickRelative, {0.5, 0.89, 0.8, 0.});
            clicked = true;
        }
        return clicked;
    }

    void monthlyWindow() const {
        if (flag(TaskOp::HandlingMonthly) || flag(TaskOp::FrameEmpty) ||
            flag(TaskOp::InCombat) || !flag(TaskOp::InputIdle) ||
            !flag(TaskOp::MonthlyEnabled)) {
            return;
        }
        if (!flag(TaskOp::MonthlyKey) || flag(TaskOp::MonthlyHandled) || !flag(TaskOp::InTeam)) {
            return;
        }
        action(TaskOp::RememberMonthly);
        action(TaskOp::SetHandlingMonthly, {1.});
        try {
            action(TaskOp::RecoveryInfo, {2., 0.});
            const double until = now() + 120.;
            for (;;) {
                action(TaskOp::Refresh);
                if (flag(TaskOp::MonthlyCard)) break;
                action(TaskOp::Wait, {0.25});
                if (now() >= until) break;
            }
        } catch (...) {
            try {
                action(TaskOp::SetHandlingMonthly, {0.});
            } catch (...) {
            }
            throw;
        }
        action(TaskOp::SetHandlingMonthly, {0.});
    }

    bool skipConfirm() const {
        if (!mAny(kConfirms, 0, 0.8, 0.1, 0.1)) return false;
        if (!mFind("skip_dialog_check", 1, 0.8, 0.1, 0.1)) {
            action(TaskOp::SetArea, {0., 0.35, 0.45, 0.55, 0.65, 0., 0., 1.});
            if (query(0, "skip_dialog_check", {1., 0.8, 0.002, 0.002, 0., 0., 0.75}) == 0.) {
                return false;
            }
        }
        mSleep(0.5);
        mClick(1, 0.5);
        mClick(0, 0.2);
        return true;
    }

    bool travelButton() const {
        for (const auto name : {"fast_travel_custom", "gray_teleport", "remove_custom"}) {
            if (!mFind(name, 0, 0.7, 0.002, 0.002)) continue;
            mSleep(0.5);
            if (!mFind(name, 0, 0.7, 0.002, 0.002)) continue;
            mClick(0, 1.);
            if (query(4, "fast_travel_custom", {0.}) != 0. &&
                waitFor([&] { return mAny(kConfirms, 1, 0.6, 0.002, 0.002); }, 2.)) {
                action(TaskOp::ClickRelative, {0.49, 0.55, 0.5, 0.});
                mClick(1, 0.5);
                if (waitFor([&] { return mAny(kConfirms, 1, 0.6, 0.002, 0.002); }, 1.)) {
                    mClick(1, 0.);
                }
            }
            if (query(4, "remove_custom", {0.}) == 0.) {
                waitFor([&] { return flag(TaskOp::SkipConfirm) || flag(TaskOp::InTeam); }, 3.);
            }
            return true;
        }
        return false;
    }

    bool fastTravel() const {
        if (!mFind("gray_teleport", 0, 0.8, 0.002, 0.002)) return false;
        mArea(0, {0.7, 0.89, 1., 1.}, false, false);
        mText(0, 0);
        if (!mMatch("Travel|\xE5\xBF\xAB\xE9\x80\x9F\xE6\x97\x85\xE8\xA1\x8C|\xE5\x89\x8D\xE5\xBE\x80|Proceed", 0, 0)) {
            return false;
        }
        return flag(TaskOp::TravelButton);
    }

    bool login() const {
        if (flag(TaskOp::CloudMode) && !flag(TaskOp::InTeam)) {
            mArea(0, {0.2, 0.25, 0.8, 0.75}, false, false);
            mText(0, 0);
            if (mMatch("\xE4\xBA\x91\xE6\x9C\x8D\xE5\x8A\xA1\xE9\x94\x99\xE8\xAF\xAF|\xE9\x9B\xB2\xE6\x9C\x8D\xE5\x8B\x99\xE9\x8C\xAF\xE8\xAA\xA4|(?:^|[^0-9])(?:1020|4012)(?:[^0-9]|$)|\xE5\xB7\xB2\xE5\x92\x8C\xE6\x9C\x8D\xE5\x8A\xA1\xE5\x99\xA8\xE6\x96\xAD\xE5\xBC\x80\xE8\xBF\x9E\xE6\x8E\xA5|cloud.*disconnect", 0, 0) &&
                mMatch("^(?:\xE9\x80\x80\xE5\x87\xBA\xE6\xB8\xB8\xE6\x88\x8F|\xE9\x80\x80\xE5\x87\xBA\xE9\x81\x8A\xE6\x88\xB2|\xE7\xA1\xAE\xE5\xAE\x9A|\xE7\xA2\xBA\xE5\xAE\x9A|Exit Game|OK|Confirm)$", 0, 0)) {
                action(TaskOp::ReleaseInput);
                action(TaskOp::SetLoggedIn, {0.});
                action(TaskOp::ClickText, {0., 3.});
                return true;
            }
        }
        if (flag(TaskOp::MonthlyCard)) return true;
        if ((!flag(TaskOp::CloudMode) && flag(TaskOp::LoggedIn)) || flag(TaskOp::InTeam)) {
            return false;
        }
        if (mFind("login_close", 0, 0.8, 0.15, 0.1)) {
            mClick(0, 1.);
            return true;
        }
        mArea(0, {0.3, 0.3, 0.7, 0.7}, true, true);
        mText(0, 0);
        if (mMatch(kLogin, 0, 0)) {
            if (mMatch("\\+86", 0, 1)) return false;
            mSleep(4.);
            mText(0, 0);
            if (mMatch(kLogin, 0, 0) && !mMatch("\\+86", 0, 1)) {
                action(TaskOp::ClickText, {0., 1.});
                return true;
            }
            return false;
        }
        action(TaskOp::SetArea, {1., 0., 0., 1., 1., 0., 0., 1.});
        mText(1, 1);
        if (mMatch("\xE6\xB8\xB8\xE6\x88\x8F\xE5\x8D\xB3\xE5\xB0\x86\xE9\x87\x8D\xE5\x90\xAF|\xE9\x81\x8A\xE6\x88\xB2\xE5\x8D\xB3\xE5\xB0\x87\xE9\x87\x8D\xE5\x95\x9F|game will restart", 1, 0)) {
            if (mMatch("^(?:\xE7\xA1\xAE\xE8\xAE\xA4|\xE7\xA2\xBA\xE8\xAA\x8D|Confirm)$", 1, 0)) {
                action(TaskOp::ClickText, {0., 0.});
                mSleep(90.);
                return true;
            }
            return false;
        }
        mArea(3, {0.34, 0.78, 0.66, 0.99}, true, true);
        mText(3, 3);
        if (mMatch(kTitleConnect, 3, 0)) {
            if (mMatch("\\+86", 0, 1)) return false;
            mSleep(4.);
            mText(0, 0);
            mText(3, 3);
            if (mMatch(kTitleConnect, 3, 0) && !mMatch("\\+86", 0, 1)) {
                action(TaskOp::ClickText, {0., 1.});
                return true;
            }
            return false;
        }
        mArea(2, {0.5, 0.5, 1., 1.}, false, false);
        mText(2, 2);
        if (mMatch("\xE5\xBC\x80\xE5\xA7\x8B\xE6\xB8\xB8\xE6\x88\x8F|\xE8\xBF\x9B\xE5\x85\xA5\xE6\xB8\xB8\xE6\x88\x8F|\xE9\x80\xB2\xE5\x85\xA5\xE9\x81\x8A\xE6\x88\xB2|Enter Game", 2, 0) && !mMatch(kLogin, 2, 1)) {
            action(TaskOp::ClickGameEntry, {0., 1.});
            return true;
        }
        if (mFind("switch_account", 0, 0.7, 0.002, 0.1)) {
            mArea(3, {0.37, 0.63, 0.63, 0.99}, true, true);
            if (mText(3, 3) != 0) {
                action(TaskOp::ClickPoint, {0.503, 0.926, 3., 1., 1.});
                return true;
            }
        }
        return false;
    }

    bool autoPick() const {
        if (!flag(TaskOp::InTeam)) return false;
        query(5, "pick_up_f_hcenter_vcenter", {0.});
        const auto r0 = mRect(0, false);
        mPixels(0, {mRound(r0[0] - 0.3 * r0[2]), mRound(r0[1] - 5. * r0[3]),
                    mRound(r0[2] * 1.65), mRound(r0[3] * 7.5)});
        const double end = now() + 1.;
        while (now() < end) {
            if (query(0, "pick_up_f_hcenter_vcenter", {0., 0.8, 0.002, 0.002, 0., 0., 1.}) == 0.) {
                return false;
            }
            const auto r = mRect(0, true);
            if (query(11, "", {0., 235., 235., 235., 255., 255., 255.}) < 0.5) {
                mSleep(0.02);
                continue;
            }
            mPixels(1, {r[0] + r[2] * 3., r[1] - r[3], r[2] * 3., r[3] * 3.});
            const bool speaking =
                query(0, "dialog_3_dots", {1., 0.6, 0.002, 0.002, 0., 1., 1.}) != 0.;
            const size_t entries = size_t(
                query(6, speaking ? "Pick Up White List" : "Pick Up Black List"));
            bool matched = false;
            if (entries > 0) {
                const std::array<double, 4> text{mRound(r[0] + r[2] * 5.2),
                                                 mRound(r[1] - 0.8 * r[3]), r[2] * 7.,
                                                 mRound(r[3] * 5.5)};
                mPixels(2, text);
                const size_t count = mText(0, 2);
                for (size_t line = 0; line < count; ++line) {
                    for (size_t entry = 0; entry < entries; ++entry) {
                        if (query(7, "", {0., double(line), double(entry)}) != 0.) {
                            matched = true;
                            break;
                        }
                    }
                    if (matched) {
                        if (value(TaskOp::LineField, {0., double(line), 1.}) > text[1] + r[3]) {
                            action(TaskOp::Scroll, {1.});
                        }
                        break;
                    }
                }
            }
            if ((speaking && !matched) || (!speaking && matched)) return false;
            for (int i = 0; i < 3; ++i) query(8, "f", {0.2, 0.02});
            return true;
        }
        return false;
    }

    bool flyMessageReply() const {
        mArea(2, {0.15, 0.033, 0.22, 0.085}, false, false);
        mText(2, 2);
        if (!mMatch("^(?:\xE9\xA3\x9E\xE8\xAE\xAF|\xE9\xA3\x9B\xE8\xA8\x8A)$", 2, 2)) return false;
        mArea(2, {0.34, 0.26, 0.45, 0.83}, false, false);
        mText(2, 2);
        if (!mMatch("^(?:\xE5\xBE\x85\xE5\x8F\x91\xE9\x80\x81|\xE5\xBE\x85\xE7\x99\xBC\xE9\x80\x81)$", 2, 2)) return false;
        const auto size = call(TaskOp::FrameSize);
        const double x = value(TaskOp::TextField, {2., 0.}) + size[0] * 0.21;
        const double y =
            value(TaskOp::TextField, {2., 1.}) + value(TaskOp::TextField, {2., 3.}) * 2.25;
        action(TaskOp::ClickAbsolute, {x, y, 0.35});
        return true;
    }

    bool autoDialog() const {
        if (flag(TaskOp::InTeam)) return false;
        bool skipped = false;
        const double deadline = now() + 5.;
        while (now() < deadline) {
            if (query(0, "skip_dialog", {0., 0.75, 0.02, 0.002, 2., -1., 1.}) == 0. &&
                query(0, "skip_dialog_new", {0., 0.75, 0.002, 0.002, 2., -1., 1.}) == 0.) {
                break;
            }
            mClick(0, 0.2);
            skipped = true;
        }
        if (skipped) {
            waitFor(
                [&] {
                    if (flag(TaskOp::SkipConfirm) || flag(TaskOp::InTeam)) return true;
                    static constexpr char kSkipQuestsRaw[] = "skip_quest_confirm\0skip_quest_confirm_new";
                    if (mAny(std::string_view(kSkipQuestsRaw, sizeof(kSkipQuestsRaw) - 1), 0, 0.8, 0.002, 0.002)) {
                        mSleep(0.2);
                        mClick(0, 0.);
                        return true;
                    }
                    return false;
                },
                3.);
            return true;
        }
        if (mFind("message", 0, 0.8, 0.15, 0.002) && mFind("message_dialog", 1, 0.8, 0.2, 0.4)) {
            const auto r = mRect(1, true);
            const auto size = call(TaskOp::FrameSize);
            action(TaskOp::ClickAbsolute, {r[0] + size[0] * 0.235, r[1] + r[3] * 3., 0.2});
            return true;
        }
        if (flyMessageReply()) return true;
        if (query(9, "\xE7\xBB\xA7\xE7\xBB\xAD\xE6\x99\xAE\xE9\x80\x9ANPC\xE5\xAF\xB9\xE7\x99\xBD", {0.}) != 0. &&
            flag(TaskOp::ContinueMarker)) {
            action(TaskOp::SetArea, {0., 0.35, 0.73, 0.65, 0.79, 0., 0., 1.});
            const auto size = call(TaskOp::FrameSize);
            if (value(TaskOp::HsvCount, {0.}) < size[0] * size[1] * 0.00008) return false;
            query(2, "", {0., 0., 0.85});
            if (!mMatch("^[\\x{4e00}-\\x{9fff}A-Za-z\xC2\xB7 :]{1,24}$", 0, 0)) return false;
            mArea(1, {0.12, 0.79, 0.88, 0.92}, false, false);
            const size_t count = size_t(query(2, "", {1., 1., 0.85}));
            for (size_t line = 0; line < count; ++line) {
                if (value(TaskOp::LineField, {1., double(line), 4.}) >= 2.) {
                    action(TaskOp::ClickRelative, {0.5, 0.945, 0.3, 0.});
                    return true;
                }
            }
        }
        return false;
    }

    double wNumber(std::string_view name) const { return query(17, name); }
    void wSetNumber(std::string_view name, double val) const { query(15, name, {val}); }
    bool wState(std::string_view s) const { return query(13, s) != 0.; }
    bool wRequestState(std::string_view s) const { return query(12, s) != 0.; }

    void beginWorkflow() const {
        action(TaskOp::WorkflowReset);
        action(TaskOp::WorkflowStart, {now()});
        action(TaskOp::TimingReset);
        try {
            action(TaskOp::TimingRead);
        } catch (const HostError &) {
            action(TaskOp::ClearError);
        }
        const size_t count = size_t(value(TaskOp::InputStepsCount));
        for (size_t i = 0; i < count; ++i) {
            action(TaskOp::LoadStep, {0., double(i)});
            query(14, std::string_view("state\0pending", 13));
            wSetNumber("elapsed_seconds", 0.);
            action(TaskOp::LoadSamples);
            double sum = 0.;
            int valid = 0;
            const size_t samples = size_t(value(TaskOp::SampleCount));
            for (size_t s = 0; s < samples; ++s) {
                const auto v = call(TaskOp::Sample, {double(s)});
                if (v[1] != 0. && v[0] > 0. && v[0] < 86400.) {
                    sum += v[0];
                    valid += 1;
                }
            }
            if (valid > 0) wSetNumber("estimate_seconds", sum / double(valid));
            query(14, valid > 0 ? std::string_view("estimate_source\0history", 23)
                                : std::string_view("estimate_source\0reference", 25));
            action(TaskOp::AppendStep);
        }
        action(TaskOp::PublishWorkflow);
    }

    void workflowStep() const {
        bool valid = false;
        for (const auto s : {"running", "completed", "skipped", "failed"}) {
            if (wRequestState(s)) {
                valid = true;
                break;
            }
        }
        if (!valid) return;
        const size_t count = size_t(value(TaskOp::WorkflowCount));
        for (size_t i = 0; i < count; ++i) {
            action(TaskOp::LoadStep, {1., double(i)});
            if (!flag(TaskOp::StepMatchesId)) continue;
            if (flag(TaskOp::StepMatchesState)) return;
            const bool wasRunning = wState("running");
            if (wRequestState("running")) {
                wSetNumber("started", now());
            } else if (wasRunning) {
                wSetNumber("elapsed_seconds", cppMaxZero(now() - wNumber("started")));
            }
            action(TaskOp::StoreStepState);
            if (query(19, "detail") != 0.) action(TaskOp::StoreDetail);
            action(TaskOp::StoreWorkflowStep, {double(i)});
            if (wRequestState("completed") && wasRunning && wNumber("elapsed_seconds") > 0. &&
                flag(TaskOp::HasTimingPath)) {
                action(TaskOp::LoadSamples);
                action(TaskOp::AppendSample);
                while (value(TaskOp::SampleCount) > 12.) action(TaskOp::RemoveSample);
                action(TaskOp::StoreSamples);
                try {
                    action(TaskOp::TimingWrite);
                } catch (const HostError &) {
                    action(TaskOp::ClearError);
                }
            }
            action(TaskOp::PublishWorkflow);
            return;
        }
    }

    void publishWorkflow() const {
        if (!flag(TaskOp::HasProgress)) return;
        action(TaskOp::OutputReset);
        const size_t count = size_t(value(TaskOp::WorkflowCount));
        for (size_t i = 0; i < count; ++i) {
            action(TaskOp::LoadStep, {2., double(i)});
            if (wState("running")) {
                wSetNumber("elapsed_seconds", cppMaxZero(now() - wNumber("started")));
            }
            query(18, "started");
            action(TaskOp::StoreOutputStep, {double(i)});
        }
        action(TaskOp::OutputPublish, {cppMaxZero(now() - value(TaskOp::WorkflowBegan))});
    }

    void reportProgress(double current, double total) const {
        if (!flag(TaskOp::HasProgress)) return;
        if (!std::isfinite(current) || !std::isfinite(total) || current < 0. || total <= 0.) {
            current = -1.;
            total = -1.;
        }
        action(TaskOp::ReportProgress, {current, total});
    }

    bool textHas(std::string_view word) const { return query(20, word) != 0.; }

    bool monthlyText() const {
        bool claim = false, days = false;
        query(22, "(\xE5\x89\xA9\xE4\xBD\x99|\xE5\x89\xA9\xE9\xA4\x98)\\d+\xE5\xA4\xA9|remaining\\d+days?|\\d+days?remaining");
        const size_t count = size_t(value(TaskOp::TextCount));
        for (size_t i = 0; i < count; ++i) {
            action(TaskOp::TextNormalize, {double(i)});
            const bool matches =
                ((textHas("\xE7\x82\xB9\xE5\x87\xBB\xE9\xA2\x86\xE5\x8F\x96") || textHas("\xE9\xBB\x9E\xE6\x93\x8A\xE9\xA0\x98\xE5\x8F\x96")) &&
                 (textHas("\xE4\xBB\x8A\xE6\x97\xA5") || textHas("\xE6\x9C\xAC\xE6\x97\xA5")) &&
                 (textHas("\xE6\x9C\x88\xE7\x9B\xB8") || textHas("\xE6\x9C\x88\xE5\x8D\xA1"))) ||
                (textHas("claim") && (textHas("today") || textHas("daily")) &&
                 (textHas("lunite") || textHas("subscription")));
            claim |= matches;
            days |= flag(TaskOp::RegexMatches);
        }
        return claim && days;
    }

    bool rewardText() const {
        bool heading = false;
        query(22, "^(\xE8\x8E\xB7\xE5\xBE\x97(?:\xE7\x89\xA9\xE5\x93\x81|\xE5\xA5\x96\xE5\x8A\xB1)?|\xE7\x8D\xB2\xE5\xBE\x97(?:\xE7\x89\xA9\xE5\x93\x81|\xE7\x8D\x8E\xE5\x8B\xB5)?|rewardsobtained|itemsobtained|obtained)[.:\xEF\xBC\x9A\xC2\xB7]*$");
        const size_t count = size_t(value(TaskOp::TextCount));
        for (size_t i = 0; i < count; ++i) {
            action(TaskOp::TextNormalize, {double(i)});
            heading |= flag(TaskOp::RegexMatches);
            action(TaskOp::TextAppend);
        }
        if (!heading) return false;
        action(TaskOp::TextCombined);
        for (const auto word : {"\xE7\x82\xB9\xE5\x87\xBB\xE7\xA9\xBA\xE7\x99\xBD", "\xE9\xBB\x9E\xE6\x93\x8A\xE7\xA9\xBA\xE7\x99\xBD",
                                "clickanywhere", "clickthedark", "tapanywhere"}) {
            if (textHas(word)) return true;
        }
        return false;
    }

    double matchingText() const {
        action(TaskOp::RequestedRegex);
        const size_t count = size_t(value(TaskOp::TextCount));
        for (size_t i = 0; i < count; ++i) {
            action(TaskOp::TextRaw, {double(i)});
            if (flag(TaskOp::RegexMatches)) return double(i);
        }
        return -1.;
    }

    bool continueMarker() const {
        const auto size = call(TaskOp::FrameSize);
        const size_t count = size_t(value(TaskOp::ContourCount));
        for (size_t i = 0; i < count; ++i) {
            const auto b = call(TaskOp::ContourMetrics, {double(i)});
            const double aspect = b[0] / b[1];
            const double fill = b[2] / (b[0] * b[1]);
            if (b[0] >= size[0] * 0.006 && b[0] <= size[0] * 0.023 && b[1] >= size[1] * 0.012 &&
                b[1] <= size[1] * 0.04 && aspect >= 0.5 && aspect <= 1.9 && fill >= 0.12 &&
                fill <= 0.8) {
                return true;
            }
        }
        return false;
    }

    void find() const {
        action(TaskOp::Checkpoint);
        if (flag(TaskOp::FrameEmpty)) action(TaskOp::Refresh);
        action(TaskOp::FindOne);
    }

    void findAny() const {
        const size_t count = size_t(scalar(TaskOp::FindNameCount));
        for (size_t i = 0; i < count; ++i) {
            if (flag(TaskOp::FindByIndex, {double(i)})) break;
        }
    }

    void readText() const {
        action(TaskOp::Checkpoint);
        action(TaskOp::ReadTextSdk);
        action(TaskOp::Checkpoint);
    }

    void textScaled(double scale) const {
        action(TaskOp::Checkpoint);
        if (!std::isfinite(scale) || scale <= 0. || scale > 8.) {
            action(TaskOp::ScaleError);
            throw HostError{kHostError};
        }
        action(TaskOp::TextAreaIntersect);
        if (flag(TaskOp::TextAreaEmpty)) return;
        action(TaskOp::ResizeText, {scale});
        action(TaskOp::ReadScaledText);
        const size_t count = size_t(scalar(TaskOp::TextCount));
        for (size_t i = 0; i < count; ++i) {
            action(TaskOp::SelectTextLine, {double(i)});
            const auto pos = call(TaskOp::TextBoxPosition);
            const auto sz = call(TaskOp::TextBoxSize);
            const auto orig = call(TaskOp::TextAreaPosition);
            const double x = orig[0] + scalar(TaskOp::PixelRound, {pos[0] / scale});
            const double y = orig[1] + scalar(TaskOp::PixelRound, {pos[1] / scale});
            const double w = std::max(1., scalar(TaskOp::PixelRound, {sz[0] / scale}));
            const double h = std::max(1., scalar(TaskOp::PixelRound, {sz[1] / scale}));
            action(TaskOp::StoreMappedTextBox, {x, y, w, h});
        }
        action(TaskOp::Checkpoint);
    }

    std::array<double, 3> run(int32_t method, const double *args, size_t count) const {
        size_t expectedCount = std::numeric_limits<size_t>::max();
        switch (TaskMethod(method)) {
#define OKWW_TASKFLOW_OP(name, id)
#define OKWW_TASKFLOW_METHOD(name, id, cnt)                                                        \
    case TaskMethod::name:                                                                         \
        expectedCount = cnt;                                                                       \
        break;
#include "taskflow.def"
#undef OKWW_TASKFLOW_METHOD
#undef OKWW_TASKFLOW_OP
        default:
            throw HostError{kInvalidAction};
        }
        if (count != expectedCount) throw HostError{kInvalidAction};

        switch (TaskMethod(method)) {
        case TaskMethod::Refresh:
            refresh();
            return {0., 0., 0.};
        case TaskMethod::Sleep:
            sleep(args[0]);
            return {0., 0., 0.};
        case TaskMethod::Party:
            return party();
        case TaskMethod::RemoteParty:
            return remoteParty();
        case TaskMethod::LocalParty:
            return localParty();
        case TaskMethod::MonthlyCard:
            return {double(monthlyCard() ? 1 : 0), 0., 0.};
        case TaskMethod::MonthlyWindow:
            monthlyWindow();
            return {0., 0., 0.};
        case TaskMethod::SkipConfirm:
            return {double(skipConfirm() ? 1 : 0), 0., 0.};
        case TaskMethod::TravelButton:
            return {double(travelButton() ? 1 : 0), 0., 0.};
        case TaskMethod::Login:
            return {double(login() ? 1 : 0), 0., 0.};
        case TaskMethod::FastTravel:
            return {double(fastTravel() ? 1 : 0), 0., 0.};
        case TaskMethod::AutoPick:
            return {double(autoPick() ? 1 : 0), 0., 0.};
        case TaskMethod::AutoDialog:
            return {double(autoDialog() ? 1 : 0), 0., 0.};
        case TaskMethod::BeginWorkflow:
            beginWorkflow();
            return {0., 0., 0.};
        case TaskMethod::WorkflowStep:
            workflowStep();
            return {0., 0., 0.};
        case TaskMethod::PublishWorkflow:
            publishWorkflow();
            return {0., 0., 0.};
        case TaskMethod::ReportProgress:
            reportProgress(args[0], args[1]);
            return {0., 0., 0.};
        case TaskMethod::MonthlyText:
            return {double(monthlyText() ? 1 : 0), 0., 0.};
        case TaskMethod::RewardText:
            return {double(rewardText() ? 1 : 0), 0., 0.};
        case TaskMethod::MatchingText:
            return {matchingText(), 0., 0.};
        case TaskMethod::ContinueMarker:
            return {double(continueMarker() ? 1 : 0), 0., 0.};
        case TaskMethod::Find:
            find();
            return {0., 0., 0.};
        case TaskMethod::FindAny:
            findAny();
            return {0., 0., 0.};
        case TaskMethod::ReadText:
            readText();
            return {0., 0., 0.};
        case TaskMethod::TextScaled:
            textScaled(args[0]);
            return {0., 0., 0.};
        case TaskMethod::InputAfter:
            action(TaskOp::SubmitInput);
            if (args[0] != 0.) action(TaskOp::Sleep, {args[0]});
            return {0., 0., 0.};
        case TaskMethod::WaitCondition:
            action(TaskOp::Refresh);
            return call(TaskOp::Predicate);
        case TaskMethod::Setting:
            if (flag(TaskOp::HasOverride)) {
                action(TaskOp::ReadOverride);
            } else {
                action(TaskOp::ReadProfileSetting);
            }
            return {0., 0., 0.};
        }
        throw HostError{kInvalidAction};
    }
};

} // namespace

extern "C" int32_t okww_rs_taskflow_run(const TaskHost *host, int32_t method, const double *args,
                                        size_t count, double *out) {
    if (!host || !out || (count > 0 && !args)) return kHostError;
    try {
        const auto val = TaskRunner{*host}.run(method, args, count);
        out[0] = val[0];
        out[1] = val[1];
        out[2] = val[2];
        return 1;
    } catch (const HostError &e) {
        return e.code;
    }
}

extern "C" int32_t okww_rs_monthly_day(int32_t hour, int32_t valid, int32_t milliseconds) {
    if (hour < 1 || hour > 24 || valid == 0) return -1;
    return (hour == 24 && milliseconds >= 86370000) ? 1 : 0;
}

extern "C" int32_t okww_rs_monthly_offset(int64_t seconds) {
    return (seconds >= -30 && seconds < 90) ? 1 : 0;
}

extern "C" int32_t okww_rs_continue_mask(const uint8_t *image, size_t width, size_t height,
                                         size_t stride, uint8_t *out, size_t outStride) {
    if (!image || !out) return 0;
    if (width > std::numeric_limits<size_t>::max() / 3) return 0;
    const size_t row = width * 3;
    if (stride < row || outStride < width) return 0;
    for (size_t y = 0; y < height; ++y) {
        const uint8_t *src = image + y * stride;
        uint8_t *dst = out + y * outStride;
        for (size_t x = 0; x < width; ++x) {
            const uint8_t b = src[x * 3], g = src[x * 3 + 1], r = src[x * 3 + 2];
            const uint8_t low = std::min({b, g, r});
            const uint8_t high = std::max({b, g, r});
            dst[x] = (low >= 180 && (high - low) < 65) ? 255 : 0;
        }
    }
    return 1;
}

} // namespace okww::rust
