// ArtemisWSPR -- offline test of Hermes-Lite 2 transmit.
//
// The real engine and the real HL2 backend, talking over UDP to a simulated radio
// inside this program. The simulated radio only ever exists on 127.0.0.1, and that
// address is fixed below, so this test cannot key a real transmitter. It records the
// I/Q the backend sends while keyed, which is what an HL2 would have transmitted.
//
//   cal    short: power calibration from the radio's reading
//   tune   short: tuning tone at three power levels, frequency, sideband, unkeying
//   swr    a transmission into a bad antenna must stop by itself
//   rx     a weak station the simulated radio hears must be decoded (2 to 4 minutes)
//   wspr   a whole transmission in a real 2-minute slot, then decoded with wsprd
//   slowstart  a radio that does not start streaming at first must be asked again
//              until it does, and one that never starts must be reported once
//
// Usage: wspr-hl2-selftest <wsprd.exe> <workdir> tune|swr|rx|wspr|slowstart

#include "WsprBands.h"
#include "WsprDecodeJob.h"
#include "WsprEncoder.h"
#include "WsprRxEngine.h"

#include "DebugLog.h"
#include "FakeHl2.h"
#include <QDir>

namespace {
// Level at a frequency relative to the transmit frequency, 1.0 = a full-scale tone.
// The radio's I/Q is mirrored, so a positive offset turns the other way.
double level(const std::vector<std::complex<float>>& iq, std::size_t from, std::size_t n, double hz)
{
    std::complex<double> sum = 0;
    for (std::size_t i = 0; i < n; ++i)
        sum += std::conj(std::complex<double>(iq[from + i]))
             * std::polar(1.0, -2.0 * kPi * std::fmod(hz * double(i) / kIqRate, 1.0));
    return std::abs(sum) / double(n);
}
} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("wspr-hl2-selftest"));
    const QStringList a = app.arguments();
    if (a.size() < 4) { std::fprintf(stderr, "usage: %s <wsprd> <workdir> tune|swr|rx|wspr|slowstart\n", argv[0]); return 2; }
    const QString mode = a.at(3);

    QThread radioThread;
    FakeHl2 radio;
    const bool listen = mode == QLatin1String("rx");
    if (listen) {
        if (!WsprEncoder::encode(QStringLiteral("K1ABC FN42 30"), radio.heard)) return 3;
        radio.heardHz = wsprDialForBand(QStringLiteral("40m")) + 1455.0;
    }
    const bool slow = mode == QLatin1String("slowstart");
    if (slow) radio.slowStartMs = 2500;                  // the first connect attempt times out
    radio.moveToThread(&radioThread);
    radioThread.start();
    QMetaObject::invokeMethod(&radio, [&] { radio.open(); }, Qt::BlockingQueuedConnection);

    WsprConfig cfg;
    cfg.radio = QStringLiteral("hl2");
    cfg.radioHost = QStringLiteral("127.0.0.1");          // never anything else: this test keys
    cfg.radioPort = radio.port;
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
    QStringList errors;
    QObject::connect(&engine, &WsprRxEngine::connectionChanged, [&](bool up, const QString& d) {
        if (!up && d.startsWith(QLatin1String("error"))) errors << d;
    });
    engine.start();
    check(waitFor([&] { return engine.isConnected(); }, slow ? 15000 : 90000), QStringLiteral("connects"));
    if (slow) {
        check(radio.startsIgnored > 0, QStringLiteral("the first start was ignored (%1 times)").arg(radio.startsIgnored.load()));
        check(!log.filter(QStringLiteral("Trying again (1 of 2)")).isEmpty(), QStringLiteral("says it is trying again"));
        check(errors.isEmpty(), QStringLiteral("shows no error"));
        engine.stop();
        waitFor([] { return false; }, 2000);

        // A radio that never starts: two more tries, then one error.
        QThread deafThread;
        FakeHl2 deaf;
        deaf.slowStartMs = 600000;
        deaf.moveToThread(&deafThread);
        deafThread.start();
        QMetaObject::invokeMethod(&deaf, [&] { deaf.open(); }, Qt::BlockingQueuedConnection);
        WsprConfig c2 = cfg;
        c2.radioPort = deaf.port;
        WsprRxEngine e2(c2);
        QStringList log2, errors2;
        bool stopped = false;
        QObject::connect(&e2, &WsprRxEngine::logLine, [&](const QString& s) {
            log2 << s;
            std::fprintf(stderr, "      | %s\n", qPrintable(s));
        });
        QObject::connect(&e2, &WsprRxEngine::connectionChanged, [&](bool up, const QString& d) {
            if (!up && d.startsWith(QLatin1String("error"))) errors2 << d;
        });
        QObject::connect(&e2, &WsprRxEngine::stopped, [&] { stopped = true; });
        e2.start();
        check(waitFor([&] { return !errors2.isEmpty(); }, 20000), QStringLiteral("a radio that never starts is reported"));
        waitFor([] { return false; }, 4000);
        check(errors2.size() == 1 && stopped && !e2.isConnected(), QStringLiteral("once, and the engine stops"));
        check(!log2.filter(QStringLiteral("Trying again (2 of 2)")).isEmpty()
                  && log2.filter(QStringLiteral("Trying again (3")).isEmpty(), QStringLiteral("after two more tries"));
        e2.stop();
        deafThread.quit();
        deafThread.wait();
        radioThread.quit();
        radioThread.wait();
        std::fprintf(stderr, g_failures ? "FAIL (%d)\n" : "PASS\n", g_failures);
        return g_failures ? 1 : 0;
    }
    if (g_failures) return 1;
    waitFor([] { return false; }, 1000);
    check(!radio.keyed && radio.keyUps == 0, QStringLiteral("does not key by itself"));

    // Not within reach of a slot boundary: the engine refuses to tune there.
    auto roomInSlot = [&](double seconds) {
        waitFor([&] { return double(QDateTime::currentMSecsSinceEpoch() % 120000) / 1000.0 < 120.0 - seconds; },
                125000);
    };
    const double dial = wsprDialForBand(QStringLiteral("40m"));

    if (listen) {
        QList<WsprDecodeJob::Spot> spots;
        bool done = false;
        QObject::connect(&engine, &WsprRxEngine::spotsReady,
                         [&](const QList<WsprDecodeJob::Spot>& s) { spots = s; done = true; });
        check(waitFor([&] { return done; }, 270000), QStringLiteral("decodes the first whole slot"));
        bool right = false;
        for (const auto& s : spots)
            right |= s.message.simplified() == QLatin1String("K1ABC FN42 30")
                && std::fabs(s.freqMHz * 1e6 - dial - 1457.2) < 2.0 && std::fabs(s.dt) < 0.6
                && std::abs(s.snr + 20) <= 3;
        check(right && spots.size() == 1, QStringLiteral("the station, at the right frequency, time and strength"));
        check(radio.keyUps == 0, QStringLiteral("never keyed"));
        const QStringList lines = DebugLog::instance().tail(60);
        for (const char* text : {"s of audio, closed", "rounded to silence", ": 1 stations in"}) {
            const QStringList found = lines.filter(QString::fromLatin1(text));
            check(!found.isEmpty(), QStringLiteral("debug log: %1").arg(found.isEmpty() ? QString::fromLatin1(text) : found.last()));
        }
    } else if (mode == QLatin1String("cal")) {
        radio.gain = 0.8;                                      // gives 64 % of the power it should
        engine.setPowerCalibration(true, {});
        int saved = 0;
        QObject::connect(&engine, &WsprRxEngine::powerLearned, [&](const WsprPowerCalMap& m) { saved = int(m.size()); });
        double shown[2] = {};
        for (double& s : shown) {
            roomInSlot(15);
            engine.armTx(1, 0, 1520.0, {QStringLiteral("40m")});
            engine.tuneTx(true);
            check(waitFor([&] { return radio.keyed.load(); }, 1000), QStringLiteral("keys"));
            waitFor([] { return false; }, 6000);
            s = watts;
            engine.tuneTx(false);                              // stopped early: still counts
            check(waitFor([&] { return !radio.keyed; }, 2000), QStringLiteral("stops"));
            engine.disarmTx(QStringLiteral("test"));
            waitFor([] { return false; }, 300);
        }
        check(shown[0] < 0.8 && std::fabs(shown[1] - 1) < 0.15 && saved == 1,
              QStringLiteral("second tone corrected (%1 W, then %2 W)").arg(shown[0]).arg(shown[1]));
    } else if (mode == QLatin1String("tune")) {
        engine.tuneTx(true);
        waitFor([] { return false; }, 300);
        check(radio.keyUps == 0, QStringLiteral("Tune does nothing until transmit is enabled"));
        for (const double w : {5.0, 1.0, 0.2}) {
            std::fprintf(stderr, "tuning tone at %g W:\n", w);
            roomInSlot(15);
            const int before = radio.keyUps;
            engine.armTx(w, 0, 1520.0, {QStringLiteral("40m")});
            engine.tuneTx(true);
            check(waitFor([&] { return radio.keyed.load(); }, 1000), QStringLiteral("keys"));
            waitFor([] { return false; }, 5000);
            const double shown = watts, shownSwr = swr;
            check(waitFor([&] { return !radio.keyed; }, 8000), QStringLiteral("stops by itself"));
            waitFor([] { return false; }, 300);
            check(log.last().contains(QStringLiteral("Tuning finished; radio reported")) && log.last().contains(QStringLiteral(" on 7.040120 MHz")),
                  QStringLiteral("the log gives the power and frequency"));
            check(radio.keyUps == before + 1 && state == WsprRxEngine::TxArmed, QStringLiteral("keyed once"));
            check(radio.txHz == quint32(dial), QStringLiteral("transmit frequency is the dial"));
            check(radio.pa && radio.drive == 255, QStringLiteral("power amplifier on, full drive"));
            check(radio.filters != 0, QStringLiteral("filter board set (0x%1)").arg(radio.filters, 0, 16));
            // Loose: the simulated detector is linear, the backend's curve is not at low power.
            check(std::fabs(shown / w - 1) < 0.25, QStringLiteral("shows about %1 W (%2)").arg(w).arg(shown));
            check(std::fabs(shownSwr - 1.105) < 0.05, QStringLiteral("shows SWR 1.1 (%1)").arg(shownSwr));
            const std::size_t from = std::size_t(2 * kIqRate), n = std::size_t(5 * kIqRate);
            if (radio.iq.size() < from + n) { check(false, QStringLiteral("enough was sent")); break; }
            const double want = 0.84 * std::sqrt(w / 5.0);
            const double tone = level(radio.iq, from, n, 1520.0);
            check(std::fabs(tone / want - 1) < 0.05,
                  QStringLiteral("tone 1520 Hz above the dial at the right level (%1, want %2)").arg(tone).arg(want));
            check(level(radio.iq, from, n, -1520.0) < 0.003 * want && level(radio.iq, from, n, 0) < 0.003 * want,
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
        waitFor([&] { return !radio.keyed; }, 2000);
        check(std::abs(double(radio.txHz) - (dial + 11.6)) <= 1.0,
              QStringLiteral("-1.650 ppm moves transmit up 11.6 Hz on 40m (%1)").arg(double(radio.txHz) - dial));
        engine.disarmTx(QStringLiteral("test"));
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
            std::size_t hole = 0, worst = 0;
            const auto first = std::size_t((1.2 - start) * kIqRate);
            const auto last = std::min(radio.iq.size(), std::size_t((111.4 - start) * kIqRate));
            for (std::size_t i = first; i < last; ++i) {
                hole = std::abs(radio.iq[i]) < 0.5f ? hole + 1 : 0;
                worst = std::max(worst, hole);
            }
            check(worst == 0, QStringLiteral("no break in the signal (%1 samples)").arg(worst));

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
                rx[i] = std::clamp(0.5f * v + noise(rng), -1.0f, 1.0f);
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
    radioThread.quit();
    radioThread.wait();
    std::fprintf(stderr, g_failures ? "FAIL (%d)\n" : "PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
