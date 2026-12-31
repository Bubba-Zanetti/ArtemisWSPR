#pragma once
#include <QString>
#include <QList>
#include <algorithm>
#include <cmath>

// WSPR band dial frequencies (USB), the WSJT-X defaults. The WSPR sub-band
// occupies dial + 1400..1600 Hz, so a USB receiver tuned to the dial puts the
// 200 Hz WSPR window at 1400-1600 Hz audio — exactly what the decoder expects.
//
// These are RECEIVE dial frequencies and are safe to ship as-is for RX. TX use
// must still be checked against the VK (Australian) band plan and local
// conventions before keying — see docs/TRANSMIT.md. Source: WSJT-X 2.x
// default frequency list (FST4W/WSPR).
namespace artemiswspr {

struct WsprBand {
    QString name;        // "20m"
    double  dialHz = 0;  // USB dial frequency
};

inline const QList<WsprBand>& wsprBands()
{
    static const QList<WsprBand> kBands = {
        {QStringLiteral("2200m"),    136000.0},
        {QStringLiteral("630m"),     474200.0},
        {QStringLiteral("160m"),    1836600.0},
        {QStringLiteral("80m"),     3568600.0},
        {QStringLiteral("60m"),     5287200.0},
        {QStringLiteral("40m"),     7038600.0},
        {QStringLiteral("30m"),    10138700.0},
        {QStringLiteral("20m"),    14095600.0},
        {QStringLiteral("17m"),    18104600.0},
        {QStringLiteral("15m"),    21094600.0},
        {QStringLiteral("12m"),    24924600.0},
        {QStringLiteral("10m"),    28124600.0},
        {QStringLiteral("6m"),     50293000.0},
        {QStringLiteral("2m"),    144489000.0},
    };
    return kBands;
}

// Look a band up by name (case-insensitive). Returns dial Hz, or 0 if unknown.
inline double wsprDialForBand(const QString& name)
{
    for (const WsprBand& b : wsprBands())
        if (b.name.compare(name, Qt::CaseInsensitive) == 0)
            return b.dialHz;
    return 0.0;
}

// Bands this app may transmit on, and which Australian qualifications cover them.
// Source: Radiocommunications (Amateur Stations) Class Licence 2023 (F2023L01648),
// Schedule 2, read 2026-12-30. Checked against the whole WSPR window (dial + 1400
// to 1600 Hz). Left out, so receive-only: 60m (not an Australian amateur band),
// 2200m and 630m (EIRP limits this app cannot measure), 6m and 2m (not set up yet).
struct WsprTxBand { QString name; QString licences; };
inline const QList<WsprTxBand>& wsprTxBands()
{
    static const QList<WsprTxBand> k = {
        {QStringLiteral("160m"), QStringLiteral("Advanced")},
        {QStringLiteral("80m"),  QStringLiteral("Foundation, Standard or Advanced")},
        {QStringLiteral("40m"),  QStringLiteral("Foundation, Standard or Advanced")},
        {QStringLiteral("30m"),  QStringLiteral("Advanced")},
        {QStringLiteral("20m"),  QStringLiteral("Standard or Advanced")},
        {QStringLiteral("17m"),  QStringLiteral("Advanced")},
        {QStringLiteral("15m"),  QStringLiteral("Foundation, Standard or Advanced")},
        {QStringLiteral("12m"),  QStringLiteral("Advanced")},
        {QStringLiteral("10m"),  QStringLiteral("Foundation, Standard or Advanced")},
    };
    return k;
}
inline QString wsprTxLicences(const QString& band)
{
    for (const WsprTxBand& b : wsprTxBands())
        if (b.name.compare(band, Qt::CaseInsensitive) == 0) return b.licences;
    return {};
}
inline bool wsprTxAllowed(const QString& band) { return !wsprTxLicences(band).isEmpty(); }

// Power levels offered, with the dBm figure WSPR sends for each. The protocol only
// carries dBm values ending in 0, 3 or 7. 10 W is the lowest HF limit of the three
// Australian qualifications (Foundation).
struct WsprPowerStep { double watts; int dbm; };
inline bool wsprIsHl2(const QString& radio)
{
    return radio.compare(QStringLiteral("hl2"), Qt::CaseInsensitive) == 0;
}
// ANAN radios, through ArtemisSDR-NXT's ANAN backend (its port of NereusSDR's Protocol 2
// code). The G2 and G2-1K (Saturn) and the 7000DLE and 8000DLE (Orion MkII) all use it.
// fullWatts: a guess at the output at 100 % drive, set high so the first setting
// errs low; calibration from the radio's own reading corrects it. maxPercent: a drive
// this app never goes above, whatever calibration says. meterScale: the backend reads
// power with the 7000DLE's bridge figures (Thetis 0.12 V); the 8000DLE's are 0.08 V,
// so its readings are 1.5 times too low. Thetis uses the 7000DLE figures for the G2-1K
// too, with a note that its 1 kW amplifier needs different ones.
struct WsprAnanModel { const char* id; const char* name; double fullWatts; int maxPercent; double meterScale; };
inline const WsprAnanModel* wsprAnanModel(const QString& radio)
{
    static const WsprAnanModel models[] = {
        {"anan-g2",      "ANAN-G2",      225.0,  35, 1.0},
        {"anan-g2-1k",   "ANAN-G2-1K",   1500.0, 12, 1.0},
        {"anan-7000dle", "ANAN-7000DLE", 225.0,  35, 1.0},
        {"anan-8000dle", "ANAN-8000DLE", 300.0,  30, 1.5},
    };
    for (const WsprAnanModel& m : models)
        if (radio.compare(QLatin1String(m.id), Qt::CaseInsensitive) == 0) return &m;
    return nullptr;
}
inline bool wsprIsAnan(const QString& radio) { return wsprAnanModel(radio) != nullptr; }

inline const QList<WsprPowerStep>& wsprPowerSteps(const QString& radio)
{
    static const QList<WsprPowerStep> sun = {{1, 30}, {2, 33}, {5, 37}, {10, 40}};
    static const QList<WsprPowerStep> hl2 = {{0.2, 23}, {0.5, 27}, {1, 30}, {2, 33}, {5, 37}};
    return wsprIsHl2(radio) ? hl2 : sun;          // ANAN: the same steps as the SunSDR
}
inline int wsprDbmForWatts(const QString& radio, double watts)
{
    for (const WsprPowerStep& s : wsprPowerSteps(radio))
        if (std::abs(s.watts - watts) < 1e-6) return s.dbm;
    return -1;
}

// How a power level is set.
// SunSDR: the backend's percentage is nominal watts for its own full-strength tune tone.
// Its level control holds our audio at 0.894 of full scale whatever we send (80 % power,
// see LevelSelfTest). What comes out differs by band. By the radio's own sensor, 2026-12-30:
// 40 m gave 1.0 to 1.1 W at 2 %, 3.0 W at 5 % and 7.3 W at 10 %; 20 m gave 2.0 W at 2 %.
// So 40 m starts from higher settings and other bands from 1 % per watt. These are only
// starting points: WsprPowerCal.h corrects them from the radio's reading.
// HL2: the drive register has only 16 steps and does not go low enough, so drive
// stays at full and the level of the transmit audio sets the power. 0.84 is just
// under the 0.85 peak the backend limits to, and is taken as the radio's nominal 5 W.
// ANAN: the backend's drive percent sets the DAC level, so power goes with its square.
// Its leveler holds our audio steady, as on the SunSDR.
// Nominal in all cases: the real figure varies with band and radio.
struct WsprTxLevel { int percent; double amplitude; };
inline WsprTxLevel wsprTxLevel(const QString& radio, const QString& band, double watts)
{
    if (wsprIsHl2(radio)) return {100, 0.84 * std::sqrt(std::clamp(watts / 5.0, 0.0, 1.0))};
    if (const WsprAnanModel* m = wsprAnanModel(radio)) {
        const int p = int(std::lround(100.0 * std::sqrt(std::max(watts, 0.0) / m->fullWatts)));
        return {std::clamp(p, 1, m->maxPercent), 0.5};
    }
    if (band.compare(QStringLiteral("40m"), Qt::CaseInsensitive) == 0)
        return {watts <= 1 ? 2 : watts <= 2 ? 3 : watts <= 5 ? 7 : 13, 0.5};
    return {int(std::lround(watts)), 0.5};
}

} // namespace artemiswspr
