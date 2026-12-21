#pragma once
#include <QString>

namespace okww::controls {
// Semantic surface colors for the light themes. Blue uses the original Windows
// palette. Green follows xueyuan's reaction tester (bg, ink, muted, green,
// tint and line are its published CSS tokens). Dark never consults this QSS.
struct DayTone {
    const char *id, *bg, *ink, *muted, *accent, *onTint, *accentHover, *accentDown;
    const char *line, *field, *outline, *surface, *hover, *tint, *tintHover;
    const char *disabled, *disabledInk, *indicator;
};
inline constexpr DayTone blueDay{
    "blue", "#f6f7fa", "#252b36", "#515e73", "#3269e8", "#164aab", "#245acb", "#17469e",
    "#dbe2ee", "#fbfcff", "#bfccdf", "#eef3fb", "#e3ecfb", "#d8e6ff", "#c4d9ff",
    "#edf0f5", "#5e6d81", "#9cacc5"
};
inline constexpr DayTone greenDay{
    "green", "#f4f5f1", "#192b24", "#56665e", "#245744", "#204d3c", "#1a4736", "#153b2d",
    "#dce3db", "#fbfcfa", "#bdccc0", "#eef2ec", "#e8eee7", "#d5e8da", "#c6dfcd",
    "#e9ede7", "#56665e", "#96ad9c"
};
inline constexpr DayTone violetDay{
    "violet", "#f6f7fa", "#252b36", "#52617a", "#6746be", "#4e3893", "#6543bb", "#51369f",
    "#dbe1ec", "#f8f9fd", "#cbd4e3", "#e9edf6", "#d9e0ef", "#dcd3ff", "#cec1ff",
    "#e8ebf2", "#5c677c", "#a1adc7"
};
inline const DayTone &dayFor(const QString &id) {
    if(id=="green")return greenDay;
    if(id=="violet")return violetDay;
    return blueDay;
}
// The application has a single QPalette. Resolve the tone at paint time in
// delegates, too: switching palettes never resets a list, a draft or focus.
inline const DayTone *activeDay=&blueDay;
inline const DayTone &day() { return *activeDay; }
inline void selectDay(const QString &id) { activeDay=&dayFor(id); }
} // namespace okww::controls
