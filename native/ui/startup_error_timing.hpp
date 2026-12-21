#pragma once
namespace okww::startup_error_timing {
inline constexpr int earliestMs = 12000;
// An invalid age means this error did not belong to a tracked start request.
constexpr int remainingMs(long long ageMs) noexcept {
    return ageMs >= 0 && ageMs < earliestMs ? int(earliestMs - ageMs) : 0;
}
}
