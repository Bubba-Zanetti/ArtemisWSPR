// ArtemisWSPR -- band-hopping, automatic-transmit and power-calibration self-test. Pure
// logic, no radio. Exit 0 = all checks pass.

#include "WsprPowerCal.h"
#include "WsprTxScheduler.h"

#include <QDateTime>
#include <QMap>

#include <cstdio>

using namespace artemiswspr;

static int g_fail = 0;
static void check(bool ok, const char* what)
{
    std::fprintf(stderr, "  [%s] %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_fail;
}

// A radio giving gain * percent^slope watts, transmitting over and over.
static void sunsdr(const char* what, const QString& band, double watts, double gain, double slope, double maxDb)
{
    const QString r = QStringLiteral("sunsdr");
    WsprPowerCalMap cal;
    int changes = 0, late = 0;
    double p = 0;
    for (int i = 0; i < 20; ++i) {
        p = gain * std::pow(wsprCalibratedLevel(r, band, watts, cal).percent, slope);
        if (wsprLearnPower(r, band, watts, p, cal) == WsprPowerResult::Changed) { ++changes; if (i > 7) ++late; }
    }
    std::fprintf(stderr, "    %s: %g W set, settles at %.2f W after %d change(s)\n", what, watts, p, changes);
    check(!late && std::fabs(10 * std::log10(p / watts)) <= maxDb, "calibration settles near the set power");
}

static void powerCalibration()
{
    // 40 m and 20 m as the radio reported them on 2026-12-30.
    for (double w : {2.0, 5.0, 10.0}) sunsdr("40 m", "40m", w, 0.455, 1.205, 1.3);
    for (double w : {2.0, 5.0, 10.0}) sunsdr("20 m", "20m", w, 0.87, 1.2, 1.3);
    for (double w : {2.0, 5.0, 10.0}) sunsdr("strong band", "15m", w, 1.7, 1.2, 2.3);
    const QString h = QStringLiteral("hl2"), s = QStringLiteral("sunsdr"), b = QStringLiteral("40m");
    WsprPowerCalMap cal;
    check(wsprTxLevel(s, "40m", 2).percent == 3 && wsprTxLevel(s, "20m", 2).percent == 2, "starting points differ by band");
    check(wsprLearnPower(s, b, 5, 0.1, cal) == WsprPowerResult::Ignored && cal.isEmpty(), "no output is not calibrated away");
    for (int i = 0; i < 30; ++i) wsprLearnPower(s, b, 5, 0.6, cal);
    check(wsprCalibratedLevel(s, b, 5, cal).percent == 10, "a sensor reading far too low can only double the setting");
    check(wsprLearnPower(s, b, 5, 0.6, cal) == WsprPowerResult::AtLimit, "and then says so");
    check(wsprCalibratedLevel(s, "20m", 5, cal).percent == 5 && wsprCalibratedLevel(s, b, 2, cal).percent == 3
          && wsprCalibratedLevel(h, b, 5, cal).percent == 100, "other bands, powers and radios are untouched");
    cal.clear();
    double p = 0;
    for (int i = 0; i < 6; ++i) { p = 0.6 * 5 * std::pow(wsprCalibratedLevel(h, b, 1, cal).amplitude / 0.84, 2); wsprLearnPower(h, b, 1, p, cal); }
    check(std::fabs(p - 1) < 0.12, "HL2: settles at 1 W on a radio giving 60%");
    for (int i = 0; i < 30; ++i) for (double w : {0.2, 5.0}) wsprLearnPower(h, b, w, 0.15 * w, cal);
    check(wsprCalibratedLevel(h, b, 5, cal).amplitude <= 0.84 && wsprCalibratedLevel(h, b, 0.2, cal).amplitude <= 0.26,
          "HL2: never past full scale, or 1.5 times the nominal level");
    cal[wsprPowerCalKey(s, b, 1)] = {90, 0};
    check(wsprCalibratedLevel(s, b, 1, cal).percent == 2, "a damaged stored value is limited too");
}

int main()
{
    powerCalibration();
    constexpr qint64 N = 100000;
    constexpr qint64 base = 14900000;       // a present-day slot index

    for (int pct : {0, 5, 20, 35, 50}) {
        long tx = 0;
        bool running = false;
        qint64 last = -1;
        for (qint64 i = base; i < base + N; ++i) {
            if (!wsprAutoTransmit(i, pct, last, 42)) continue;
            running |= last == i - 1;
            last = i;
            ++tx;
        }
        const double got = 100.0 * double(tx) / double(N);
        std::fprintf(stderr, "    asked %d%%, got %.2f%%\n", pct, got);
        check(pct == 0 ? tx == 0 : got > pct - 1.0 && got < pct + 1.0, "share of slots is as asked");
        check(!running, "never two transmissions running");
    }
    check(!wsprAutoTransmit(base + 1, 100, base, 1), "more than 50% is limited");

    // The worldwide rota, by minute of the hour.
    const QStringList all = {"2200m", "630m", "160m", "80m", "60m", "40m", "30m",
                             "20m", "17m", "15m", "12m", "10m", "6m"};
    const QDateTime hour(QDate(2026, 12, 30), QTime(7, 0), Qt::UTC);
    auto at = [&](int minute, const QStringList& bands) {
        return wsprHopBand(hour.addSecs(minute * 60).toSecsSinceEpoch() / 120, bands);
    };
    check(at(0, all) == "160m" && at(6, all) == "40m" && at(10, all) == "20m" && at(18, all) == "10m"
          && at(20, all) == "160m" && at(46, all) == "40m", "bands follow the 20-minute rota");

    const QStringList some = {"80m", "40m", "20m"};
    QMap<QString, int> n;
    bool onlyEnabled = true, rota = true;
    for (int m = 0; m < 60 * 24 * 20; m += 2) {
        const QString b = at(m, some);
        ++n[b];
        onlyEnabled &= some.contains(b);
        if (m % 20 == 2) rota &= b == "80m";
        if (m % 20 == 6) rota &= b == "40m";
        if (m % 20 == 10) rota &= b == "20m";
    }
    check(onlyEnabled, "hopping only uses enabled bands");
    check(rota, "an enabled band always gets its own rota slot");
    const int total = n["80m"] + n["40m"] + n["20m"];
    check(n["80m"] > total / 4 && n["40m"] > total / 4 && n["20m"] > total / 4,
          "the spare slots are shared out");
    check(at(4, {"40m"}) == "40m", "one enabled band: stay on it");
    check(wsprHopBand(base, {}).isEmpty(), "no enabled bands: nothing chosen");

    std::fprintf(stderr, g_fail == 0 ? "schedselftest: PASS\n" : "schedselftest: FAIL -- %d check(s)\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
