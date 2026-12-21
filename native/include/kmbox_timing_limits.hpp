#pragma once

namespace okww::kmbox_timing {
struct Bounds {
    double low, high;
    [[nodiscard]] constexpr bool contains(double value) const {
        return value >= low && value <= high;
    }
};
// Seconds. Keep the editor and connection validator on the same limits.
inline constexpr Bounds moveInterval{0., .25};
inline constexpr Bounds positionSettle{.05, 2.};
inline constexpr Bounds uiClickHold{.02, 1.};
inline constexpr Bounds responseTimeout{.01, 10.};
}
