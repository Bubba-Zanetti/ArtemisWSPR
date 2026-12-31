// ArtemisWSPR -- offline test of the ANAN radios (G2, G2-1K, 7000DLE, 8000DLE).
//
// The real engine and ArtemisSDR-NXT's real ANAN backend, talking openHPSDR Protocol 2
// over UDP to a simulated radio inside this program. The simulated radio only ever
// exists on 127.0.0.1, and that address is fixed below, so this test cannot key a real
// transmitter. It records the I/Q the backend sends while keyed, which is what an ANAN
// would have transmitted.
//
//   tune   short: tuning tone at three power levels, drive, frequency, sideband, unkeying (G2)
//   cal    short: power calibration from the radio's reading (7000DLE)
//   meter  short: the 8000DLE's power reading is corrected for its bridge
//   over   short: a radio putting out far more than it was set to is stopped (G2-1K)
//   swr    a transmission into a bad antenna must stop by itself (G2)
//   rx     a weak station the simulated radio hears must be decoded (2 to 4 minutes, G2)
//   wspr   a whole transmission in a real 2-minute slot, then decoded with wsprd (G2)
//
// Usage: wspr-anan-selftest <wsprd.exe> <workdir> tune|cal|meter|over|swr|rx|wspr

#include "WsprBands.h"
#include "WsprDecodeJob.h"
#include "WsprEncoder.h"
#include "WsprRxEngine.h"

#include "DebugLog.h"
#include "FakeAnan.h"
#include "core/backends/anan/AnanBackend.h"
#include <QDir>

namespace {
// Level at a frequency relative to the transmit frequency, 1.0 = a full-scale tone.
// openHPSDR I/Q is mirrored (the backend conjugates it for its own display), so a
// positive offset turns the other way, as in the HL2 test.
double level(const std::vector<std::complex<float>>& iq, std::size_t from, std::size_t n, double hz)
{
    std::complex<double> sum = 0;
    for (std::size_t i = 0; i < n; ++i)
        sum += std::conj(std::complex<double>(iq[from + i]))
             * std::polar(1.0, -2.0 * kPi * std::fmod(hz * double(i) / kIqRate, 1.0));
    return std::abs(sum) / double(n);
}
int driveByte(const QString& radio, double watts)
{
    return AetherSDR::anan::AnanBackend::driveByteForPercent(wsprTxLevel(radio, QStringLiteral("40m"), watts).percent);
}
} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("wspr-anan-selftest"));
    const QStringList a = app.arguments();
    if (a.size() < 4) {
        std::fprintf(stderr, "usage: %s <wsprd> <workdir> tune|cal|meter|over|swr|rx|wspr\n", argv[0]);
        return 2;
    }
    const QString mode = a.at(3);
    const QString model = mode == QLatin1String("cal") ? QStringLiteral("anan-7000dle")
                        : mode == QLatin1String("meter") ? QStringLiteral("anan-8000dle")
                        : mode == QLatin1String("over") ? QStringLiteral("anan-g2-1k")
                                                        : QStringLiteral("anan-g2");
    std::fprintf(stderr, "simulated %s\n", wsprAnanModel(model)->name);

    QThread radioThread;
    FakeAnan radio;
    radio.fullWatts = wsprAnanModel(model)->fullWatts;         // a radio just as the app expects
    if (model == QLatin1String("anan-8000dle")) radio.bridgeVolt = 0.08;
    const bool listen = mode == QLatin1String("rx");
    if (listen) {
        if (!WsprEncoder::encode(QStringLiteral("K1ABC FN42 30"), radio.heard)) return 3;
        radio.heardHz = wsprDialForBand(QStringLiteral("40m")) + 1455.0;
    }
    radio.moveToThread(&radioThread);
    radioThread.start();
    bool opened = false;
    QMetaObject::invokeMethod(&radio, [&] { opened = radio.open(); }, Qt::BlockingQueuedConnection);
    check(opened, QStringLiteral("simulated radio opens its ports on 127.0.0.1"));
    if (!opened) return 1;

    WsprConfig cfg;
    cfg.radio = model;
    cfg.radioHost = QStringLiteral("127.0.0.1");          // never anything else: this test keys
    cfg.radioPort = radio.generalPort;
    cfg.reporterCall = QStringLiteral("K1ABC");
    cfg.reporterGrid = QStringLiteral("FN42");
    cfg.bands = {QStringLiteral("40m")};
    cfg.wsprdExe = a.at(1);
    cfg.workDir = a.at(2);
    if (listen) check(DebugLog::instance().setFolder(QDir(cfg.workDir).filePath(QStringLiteral("debug-logs"))), QStringLiteral("debug log opens"));
    WsprRxEngine engine(cfg);
    QStringList log;
    int state = -1;
    double watts = 0, swr = 0;
    QObject::connect(&engine, &WsprRxEngine::logLine, [&](const QString& s) {
        log << s;
        std::fprintf(stderr, "      | %s\n", qPrintable(s));
    });
    QObject::connect(&engine, &WsprRxEngine::txStateChanged, [&](int s, double) { state = s; });
    QObject::connect(&engine, &WsprRxEngine::txPowerWatts, [&](double w, double s) { watts = w; swr = s; });
    engine.start();
    check(waitFor([&] { return engine.isConnected(); }, 90000), QStringLiteral("connects"));
    if (g_failures) return 1;
    check(log.join(' ').contains(QStringLiteral("Connected to %1.").arg(QLatin1String(wsprAnanModel(model)->name))),
          QStringLiteral("names the radio"));
    waitFor([] { return false; }, 1000);
    check(!radio.keyed && radio.keyUps == 0, QStringLiteral("does not key by itself"));
    const double dial = wsprDialForBand(QStringLiteral("40m"));

    // Not within reach of a slot boundary: the engine refuses to tune there.
    auto roomInSlot = [&](double seconds) {
        waitFor([&] { return double(QDateTime::currentMSecsSinceEpoch() % 120000) / 1000.0 < 120.0 - seconds; },
                125000);
    };
    // One tuning tone; returns what the window showed after about 5 s.
    double putOut = 0;                                         // what the simulated radio gave
    auto tone = [&](double w, double& shown, double& shownSwr) {
        roomInSlot(15);
        const int before = radio.keyUps;
        radio.paWhileKeyed = false;
        engine.armTx(w, 0, 1520.0, {QStringLiteral("40m")});
        engine.tuneTx(true);
        check(waitFor([&] { return radio.keyed.load(); }, 1000), QStringLiteral("keys"));
        // Averaged over 4 s: both readings jump about when the computer is busy.
        waitFor([] { return false; }, 1000);
        double sumShown = 0, sumOut = 0;
        for (int i = 0; i < 40; ++i) {
            waitFor([] { return false; }, 100);
            sumShown += watts;
            sumOut += radio.watts;
        }
        shown = sumShown / 40;
        putOut = sumOut / 40;
        shownSwr = swr;
        check(waitFor([&] { return !radio.keyed; }, 8000), QStringLiteral("stops by itself"));
        waitFor([] { return false; }, 300);
        check(radio.keyUps == before + 1, QStringLiteral("keyed once"));
    };

    if (listen) {
        QList<WsprDecodeJob::Spot> spots;
        bool done = false;
        QObject::connect(&engine, &WsprRxEngine::spotsReady,
                         [&](const QList<WsprDecodeJob::Spot>& s) { spots = s; done = true; });
        check(waitFor([&] { return done; }, 270000), QStringLiteral("decodes the first whole slot"));
        bool right = false;
        for (const auto& s : spots) {
            std::fprintf(stderr, "      %s  SNR %d  DT %.1f  %.6f MHz\n", qPrintable(s.message), s.snr, s.dt, s.freqMHz);
            right |= s.message.simplified() == QLatin1String("K1ABC FN42 30")
                && std::fabs(s.freqMHz * 1e6 - dial - 1457.2) < 2.0 && std::fabs(s.dt) < 0.6
                && std::abs(s.snr + 20) <= 3;
        }
        check(right && spots.size() == 1, QStringLiteral("the station, at the right frequency, time and strength"));
        check(radio.keyUps == 0, QStringLiteral("never keyed"));
        check(std::abs(double(radio.rxHz) - dial) < 200000.0, QStringLiteral("receiver tuned near 40m (%1 Hz)").arg(radio.rxHz));
    } else if (mode == QLatin1String("tune")) {
        engine.tuneTx(true);
        waitFor([] { return false; }, 300);
        check(radio.keyUps == 0, QStringLiteral("Tune does nothing until transmit is enabled"));
        for (const double w : {10.0, 2.0, 1.0}) {
            std::fprintf(stderr, "tuning tone at %g W:\n", w);
            double shown = 0, shownSwr = 0;
            tone(w, shown, shownSwr);
            check(log.filter(QStringLiteral("Tuning finished; radio reported")).value(0).contains(QStringLiteral(" on 7.040120 MHz")),
                  QStringLiteral("the log gives the power and frequency"));
            check(state == WsprRxEngine::TxArmed, QStringLiteral("still enabled afterwards"));
            check(radio.txHz == quint32(dial), QStringLiteral("transmit frequency is the dial (%1)").arg(radio.txHz));
            check(radio.paWhileKeyed, QStringLiteral("power amplifier on while keyed"));
            check(radio.drive == driveByte(model, w),
                  QStringLiteral("drive %1 for %2 W, %3 %").arg(radio.drive).arg(w)
                      .arg(wsprTxLevel(model, QStringLiteral("40m"), w).percent));
            // The reading must be what the radio put out. That is only near what was asked:
            // power is nominal until calibrated, and whole-percent drive steps are coarse.
            check(std::fabs(shown / putOut - 1) < 0.1, QStringLiteral("shows what the radio put out (%1 W, %2 W)").arg(shown).arg(putOut));
            check(shown > 0.5 * w && shown < 1.5 * w, QStringLiteral("near %1 W before calibration (%2)").arg(w).arg(shown));
            log.clear();
            check(std::fabs(shownSwr - 1.105) < 0.05, QStringLiteral("shows SWR 1.1 (%1)").arg(shownSwr));
            const std::size_t from = std::size_t(2 * kIqRate), n = std::size_t(3 * kIqRate);
            if (radio.iq.size() < from + n) { check(false, QStringLiteral("enough was sent (%1)").arg(radio.iq.size())); break; }
            const double up = level(radio.iq, from, n, 1520.0), down = level(radio.iq, from, n, -1520.0);
            std::fprintf(stderr, "      DUC tone %.4f of full scale, other side %.6f, carrier %.6f, peak %.4f\n",
                         up, down, level(radio.iq, from, n, 0), radio.ducPeak);
            check(up > 0.1, QStringLiteral("tone 1520 Hz above the carrier (%1)").arg(up));
            check(down < 0.003 * up && level(radio.iq, from, n, 0) < 0.003 * up,
                  QStringLiteral("no other sideband, no carrier"));
            engine.disarmTx(QStringLiteral("test"));
        }
        // A slow clock: the radio must be told a higher frequency at once, for transmit too.
        roomInSlot(15);
        engine.setFrequencyCorrection(-1.65);
        engine.armTx(1, 0, 1520.0, {QStringLiteral("40m")});
        engine.tuneTx(true);
        check(waitFor([&] { return radio.keyed.load(); }, 1000), QStringLiteral("keys after a frequency correction"));
        waitFor([] { return false; }, 500);
        engine.tuneTx(false);
        check(waitFor([&] { return !radio.keyed; }, 2000), QStringLiteral("Tune off unkeys"));
        check(std::abs(double(radio.txHz) - (dial + 11.6)) <= 1.0,
              QStringLiteral("-1.650 ppm moves transmit up 11.6 Hz on 40m (%1)").arg(double(radio.txHz) - dial));
        engine.disarmTx(QStringLiteral("test"));
        // Out of the band plan the radio is never keyed.
        engine.armTx(1, 0, 1520.0, {QStringLiteral("60m")});
        check(state == WsprRxEngine::TxOff, QStringLiteral("refuses a band it may not transmit on"));
    } else if (mode == QLatin1String("cal")) {
        radio.gain = 0.8;                                      // gives 80 % of the power it should
        engine.setPowerCalibration(true, {});
        int saved = 0;
        QObject::connect(&engine, &WsprRxEngine::powerLearned, [&](const WsprPowerCalMap& m) { saved = int(m.size()); });
        double shown[2] = {}, sw = 0;
        int drives[2] = {};
        for (int i = 0; i < 2; ++i) {
            tone(2, shown[i], sw);
            drives[i] = radio.drive;
            engine.disarmTx(QStringLiteral("test"));
        }
        check(shown[0] < 1.5 && std::fabs(shown[1] / 2 - 1) < 0.15 && saved == 1,
              QStringLiteral("second tone corrected (%1 W, then %2 W)").arg(shown[0]).arg(shown[1]));
        const auto lim = wsprPowerLimits(model, 2);
        check(drives[1] > drives[0] && drives[1] <= AetherSDR::anan::AnanBackend::driveByteForPercent(int(lim.high)),
              QStringLiteral("drive raised within its limit (%1, then %2)").arg(drives[0]).arg(drives[1]));
        check(wsprPowerCalKey(model, QStringLiteral("40m"), 2) == QLatin1String("anan-7000dle/40m/2")
                  && wsprPowerCalKey(QStringLiteral("sunsdr"), QStringLiteral("40m"), 2) == QLatin1String("sunsdr/40m/2")
                  && wsprPowerCalKey(QStringLiteral("hl2"), QStringLiteral("40m"), 2) == QLatin1String("hl2/40m/2"),
              QStringLiteral("calibration kept apart for each radio"));
    } else if (mode == QLatin1String("meter")) {
        double shown = 0, sw = 0;
        tone(5, shown, sw);
        check(std::fabs(shown / putOut - 1) < 0.1,
              QStringLiteral("8000DLE shows what the radio put out (%1 W, %2 W)").arg(shown).arg(putOut));
        check(radio.drive == driveByte(model, 5), QStringLiteral("drive %1 for 5 W").arg(radio.drive));
        engine.disarmTx(QStringLiteral("test"));
    } else if (mode == QLatin1String("over")) {
        radio.gain = 10.0;                                     // a fault: ten times the power
        roomInSlot(15);
        engine.armTx(2, 0, 1520.0, {QStringLiteral("40m")});
        engine.tuneTx(true);
        check(waitFor([&] { return radio.keyed.load(); }, 1000), QStringLiteral("keys"));
        check(waitFor([&] { return !radio.keyed; }, 6000), QStringLiteral("stops within a few seconds"));
        waitFor([] { return false; }, 300);
        check(state == WsprRxEngine::TxOff, QStringLiteral("transmit is off afterwards"));
        check(log.join(' ').contains(QStringLiteral("far more power than you set")), QStringLiteral("says why"));
        for (const auto& s : wsprPowerSteps(model))
            check(wsprTxLevel(model, QStringLiteral("40m"), s.watts).percent <= wsprAnanModel(model)->maxPercent
                      && int(wsprPowerLimits(model, s.watts).high) <= wsprAnanModel(model)->maxPercent,
                  QStringLiteral("%1 W never above the G2-1K's %2 % drive (%3 %)").arg(s.watts)
                      .arg(wsprAnanModel(model)->maxPercent).arg(wsprTxLevel(model, QStringLiteral("40m"), s.watts).percent));
    } else {
        const bool bad = mode == QLatin1String("swr");
        if (bad) radio.reflection = 0.6;                       // SWR 4
        engine.armTx(5, 0, 1480.0, {QStringLiteral("40m")});
        engine.requestTxNext(true);
        check(waitFor([&] { return radio.keyed.load(); }, 125000), QStringLiteral("keys at the next slot"));
        check(waitFor([&] { return !radio.keyed; }, 118000), QStringLiteral("unkeys"));
        waitFor([] { return false; }, 500);
        const double secs = double(radio.iq.size()) / kIqRate;
        const double start = std::fmod(radio.keyedAtMs, 120000.0) / 1000.0;
        std::fprintf(stderr, "      keyed %.2f s into the slot, for %.2f s\n", start, secs);
        check(radio.ducLost == 0, QStringLiteral("no I/Q packet lost on the way (%1)").arg(radio.ducLost.load()));
        check(radio.keyUps == 1, QStringLiteral("keyed once"));
        if (bad) {
            check(secs > 3 && secs < 9, QStringLiteral("stopped within a few seconds"));
            check(state == WsprRxEngine::TxOff, QStringLiteral("transmit is off afterwards"));
            check(log.join(' ').contains(QStringLiteral("SWR is 4.0")), QStringLiteral("says why"));
        } else {
            check(state == WsprRxEngine::TxArmed, QStringLiteral("finished normally"));
            check(log.filter(QStringLiteral("Transmission finished; radio reported")).join(' ').contains(QStringLiteral(" on 7.040080 MHz")),
                  QStringLiteral("the log gives the power and frequency"));
            // A dropped or late packet of audio shows as a hole in a constant signal.
            const auto first = std::size_t(std::max(0.0, 1.2 - start) * kIqRate);
            const auto last = std::min(radio.iq.size(), std::size_t((111.4 - start) * kIqRate));
            double typical = 0;
            for (std::size_t i = first; i < last; i += 997) typical = std::max(typical, double(std::abs(radio.iq[i])));
            std::size_t hole = 0, worst = 0;
            for (std::size_t i = first; i < last; ++i) {
                hole = std::abs(radio.iq[i]) < 0.5 * typical ? hole + 1 : 0;
                worst = std::max(worst, hole);
            }
            // A dropped or empty packet is a break of 60 samples or more. Shorter dips are
            // counted and shown: the ANAN transmit processing (in ArtemisSDR-NXT, not here)
            // was seen to make about 35 of about 0.25 ms in a slot, which wsprd decodes
            // through. They want checking on a real radio.
            std::size_t dips = 0, lastDip = 0;
            for (std::size_t i = first; i < last; ++i)
                if (std::abs(radio.iq[i]) < 0.5 * typical) {
                    dips += i > lastDip + 200;
                    lastDip = i;
                }
            std::fprintf(stderr, "      %zu short dips in the signal, the longest %.2f ms\n", dips, double(worst) / kIqRate * 1000);
            check(typical > 0.1 && worst < 30,
                  QStringLiteral("no break in the signal (%1 samples, level %2)").arg(worst).arg(typical));

            // What a receiver on the same dial would hear, placed by UTC, plus noise.
            std::vector<float> rx(std::size_t(114 * 12000));
            std::mt19937 rng(1);
            std::normal_distribution<float> noise(0.0f, 0.05f);
            const auto skip = std::ptrdiff_t(std::llround(start * kIqRate));
            for (std::size_t i = 0; i < rx.size(); ++i) {
                float v = 0;
                for (int k = 0; k < 4; ++k) {
                    const std::ptrdiff_t j = std::ptrdiff_t(4 * i) + k - skip;
                    if (j >= 0 && std::size_t(j) < radio.iq.size()) v += radio.iq[std::size_t(j)].real() / 4;
                }
                rx[i] = std::clamp(float(0.5 / typical) * v + noise(rng), -1.0f, 1.0f);
            }
            bool decoded = false;
            QEventLoop loop;
            auto* job = new WsprDecodeJob(a.at(1), a.at(2));
            QObject::connect(job, &WsprDecodeJob::finished, &loop, [&](const QList<WsprDecodeJob::Spot>& spots) {
                for (const auto& s : spots) {
                    std::fprintf(stderr, "      %s  SNR %d  DT %.1f  %.6f MHz\n",
                                 qPrintable(s.message), s.snr, s.dt, s.freqMHz);
                    decoded |= s.message.simplified() == QLatin1String("K1ABC FN42 37")
                        && std::fabs(s.dt) < 0.4 && std::fabs(s.freqMHz * 1e6 - dial - 1480.0) < 3.0;
                }
                loop.quit();
            });
            QObject::connect(job, &WsprDecodeJob::failed, &loop, [&](const QString& e) {
                std::fprintf(stderr, "%s\n", qPrintable(e)); loop.quit(); });
            QTimer::singleShot(60000, &loop, &QEventLoop::quit);
            job->start(rx, QDateTime::fromSecsSinceEpoch(1700000040 / 120 * 120, Qt::UTC), dial, false);
            loop.exec();
            check(decoded, QStringLiteral("wsprd decodes it with the right text, time and frequency"));
        }
    }

    engine.stop();
    waitFor([] { return false; }, 300);
    check(!radio.keyed, QStringLiteral("ends unkeyed"));
    QMetaObject::invokeMethod(&radio, [&] { radio.close(); }, Qt::BlockingQueuedConnection);
    radioThread.quit();
    radioThread.wait();
    std::fprintf(stderr, g_failures ? "FAIL (%d)\n" : "PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
