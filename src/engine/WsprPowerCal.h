#pragma once
#include <QMap>
#include <QString>
#include <algorithm>
#include <cmath>
#include "WsprBands.h"

// Power calibration from the radio's own power reading, kept separately for each radio
// model, band and power step. It trusts that reading: there is no wattmeter involved.
// Each finished transmission or tuning tone can move the next one's setting, within
// fixed limits, so a faulty reading cannot run the power up.
namespace artemiswspr {

struct WsprPowerCal {
    double setting = 0;        // SunSDR: backend percent. HL2: audio amplitude.
    double tooMuch = 0;        // SunSDR: a percent already seen to give too much; 0 = none
};
using WsprPowerCalMap = QMap<QString, WsprPowerCal>;

inline QString wsprPowerCalKey(const QString& radio, const QString& band, double watts)
{
    return QStringLiteral("%1/%2/%3").arg(wsprIsHl2(radio) ? QStringLiteral("hl2") : QStringLiteral("sunsdr"),
                                          band).arg(watts);
}

struct WsprPowerLimits { double low, high; };
inline WsprPowerLimits wsprPowerLimits(const QString& radio, double watts)
{
    if (wsprIsHl2(radio)) {
        const double nominal = wsprTxLevel(radio, {}, watts).amplitude;
        return {0.5 * nominal, std::min(0.84, 1.5 * nominal)};
    }
    return {1, std::max(2.0, std::round(2.0 * watts))};
}

// What to send: the learned setting if there is one, else the starting point.
inline WsprTxLevel wsprCalibratedLevel(const QString& radio, const QString& band, double watts,
                                       const WsprPowerCalMap& learned)
{
    WsprTxLevel level = wsprTxLevel(radio, band, watts);
    const auto it = learned.constFind(wsprPowerCalKey(radio, band, watts));
    if (it == learned.cend() || !(it->setting > 0)) return level;
    const WsprPowerLimits lim = wsprPowerLimits(radio, watts);
    const double s = std::clamp(it->setting, lim.low, lim.high);
    if (wsprIsHl2(radio)) level.amplitude = s;
    else level.percent = int(std::lround(s));
    return level;
}

enum class WsprPowerResult { Ignored, Good, Changed, AtLimit };

inline WsprPowerResult wsprLearnPower(const QString& radio, const QString& band, double watts,
                                      double reportedWatts, WsprPowerCalMap& learned)
{
    // Next to nothing means a fault, not a calibration error.
    if (!std::isfinite(reportedWatts) || reportedWatts < 0.1 * watts) return WsprPowerResult::Ignored;
    const bool hl2 = wsprIsHl2(radio);
    const double shortDb = 10.0 * std::log10(watts / reportedWatts);
    // The SunSDR's settings are whole percents, too coarse to do better at low power.
    if (std::fabs(shortDb) <= (hl2 ? 0.5 : 1.0)) return WsprPowerResult::Good;

    const WsprPowerLimits lim = wsprPowerLimits(radio, watts);
    const WsprTxLevel level = wsprCalibratedLevel(radio, band, watts, learned);
    const double now = hl2 ? level.amplitude : level.percent;
    WsprPowerCal cal = learned.value(wsprPowerCalKey(radio, band, watts));
    const double ratio = std::clamp(watts / reportedWatts, 0.5, 2.0);     // 3 dB at a time
    double next;
    if (hl2) {
        next = now * std::sqrt(ratio);
    } else {
        next = std::round(now * std::pow(ratio, 1.0 / 1.2));   // power rises a little faster than percent
        if (shortDb < 0) {
            cal.tooMuch = now;
            next = std::min(next, now - 1);
        } else {
            next = std::max(next, now + 1);
            if (shortDb > 3) cal.tooMuch = 0;                  // conditions have changed
            if (cal.tooMuch > 0) next = std::min(next, cal.tooMuch - 1);
        }
    }
    next = std::clamp(next, lim.low, lim.high);
    if (std::fabs(next - now) < 1e-3 * now) return WsprPowerResult::AtLimit;
    cal.setting = next;
    learned.insert(wsprPowerCalKey(radio, band, watts), cal);
    return WsprPowerResult::Changed;
}

} // namespace artemiswspr
