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
//
// Usage: wspr-hl2-selftest <wsprd.exe> <workdir> tune|swr|rx|wspr

#include "WsprBands.h"
#include "WsprDecodeJob.h"
#include "WsprEncoder.h"
#include "WsprRxEngine.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QThread>
#include <QTimer>
#include <QUdpSocket>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

using namespace artemiswspr;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kIqRate = 48000.0;
int g_failures = 0;

void check(bool ok, const QString& what)
{
    std::fprintf(stderr, "  [%s] %s\n", ok ? "ok" : "FAIL", qPrintable(what));
    if (!ok) ++g_failures;
}

bool waitFor(const std::function<bool()>& done, int ms)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) {
        QEventLoop loop;
        QTimer::singleShot(20, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return done();
}

// Lives in its own thread so its timing does not depend on the test's.
class FakeHl2 : public QObject {
public:
    std::atomic<double> gain{1.0};             // output voltage compared with nominal
    std::atomic<double> reflection{0.05};      // reflected/forward voltage
    std::atomic<bool> keyed{false};
    std::array<uint8_t, WsprEncoder::kNumSymbols> heard{};   // set before connecting
    double heardHz = 0;                        // its lowest tone; 0 = nothing on the band
    std::atomic<int> keyUps{0};
    std::atomic<quint16> port{0};
    // Read these only when unkeyed.
    std::vector<std::complex<float>> iq;       // everything sent while keyed, one per 1/48000 s
    double keyedAtMs = 0;                      // UTC of the first of them
    quint32 txHz = 0;
    int drive = 0, filters = 0;
    bool pa = false;

    void open()
    {
        m_socket = new QUdpSocket(this);
        m_socket->bind(QHostAddress(QHostAddress::LocalHost), 0);
        port = m_socket->localPort();
        connect(m_socket, &QUdpSocket::readyRead, this, [this] { read(); });
    }

private:
    static quint32 be32(const quint8* p)
    { return quint32(p[0]) << 24 | quint32(p[1]) << 16 | quint32(p[2]) << 8 | p[3]; }

    void read()
    {
        while (m_socket->hasPendingDatagrams()) {
            QByteArray d(int(m_socket->pendingDatagramSize()), 0);
            QHostAddress from;
            quint16 fromPort = 0;
            m_socket->readDatagram(d.data(), d.size(), &from, &fromPort);
            const auto* p = reinterpret_cast<const quint8*>(d.constData());
            if (d.size() < 4 || p[0] != 0xEF || p[1] != 0xFE) continue;
            if (p[2] == 0x04) m_streaming = p[3] & 1;
            if (d.size() == 1032 && p[2] == 0x01 && p[3] == 0x02) {
                control(p + 8);
                control(p + 8 + 512);
            }
            // One packet back for each one received: both carry 126 samples at 48 kHz.
            if (m_streaming) m_socket->writeDatagram(reply(), from, fromPort);
        }
    }

    void control(const quint8* f)
    {
        const bool mox = f[3] & 1;
        switch (f[3] & 0xFE) {
        case 0x00: filters = f[5] >> 1; break;
        case 0x02: txHz = be32(f + 4); break;
        case 0x04: m_rxHz = be32(f + 4); break;
        case 0x12: drive = f[4]; pa = f[5] & 0x08; break;
        }
        if (mox && !keyed) {
            iq.clear();
            iq.reserve(std::size_t(120 * kIqRate));
            keyedAtMs = double(QDateTime::currentMSecsSinceEpoch());
            ++keyUps;
        }
        keyed = mox;
        double sum = 0;
        if (mox) {
            for (int k = 0; k < 63; ++k) {
                const quint8* s = f + 8 + 8 * k + 4;
                const std::complex<float> v(qint16(s[0] << 8 | s[1]) / 32768.0f,
                                            qint16(s[2] << 8 | s[3]) / 32768.0f);
                iq.push_back(v);
                sum += std::norm(v);
            }
        }
        // Counts follow voltage. 3383 counts is 5 W on the backend's own curve.
        const double amp = std::sqrt(sum / 63.0) / 0.84;
        m_forward = pa ? int(3383.0 * gain * amp * double(drive >> 4) / 15.0) : 0;
    }

    QByteArray reply()
    {
        QByteArray d(1032, 0);
        auto* b = reinterpret_cast<quint8*>(d.data());
        b[0] = 0xEF; b[1] = 0xFE; b[2] = 0x01; b[3] = 0x06;
        for (int i = 0; i < 4; ++i) b[4 + i] = quint8(m_seq >> (24 - 8 * i));
        ++m_seq;
        for (int f = 0; f < 2; ++f) {
            quint8* fr = b + 8 + 512 * f;
            fr[0] = fr[1] = fr[2] = 0x7F;
            const int addr = m_turn++ % 3;
            fr[3] = quint8(addr << 3);
            quint32 data = 0;
            if (addr == 0) data = 0x02000000u | 74u;                       // transmit permitted
            if (addr == 1) data = 1080u << 16 | quint32(m_forward);        // about 36 degrees C
            if (addr == 2) data = quint32(m_forward * reflection) << 16;
            for (int i = 0; i < 4; ++i) fr[4 + i] = quint8(data >> (24 - 8 * i));
            if (heardHz > 0)
                for (int k = 0; k < 63; ++k) {
                    const auto v = antenna();
                    put24(fr + 8 + 8 * k, v.real());
                    put24(fr + 8 + 8 * k + 3, v.imag());
                }
        }
        return d;
    }

    static void put24(quint8* p, double v)
    {
        const auto n = qint32(std::lround(v * 8388607.0));
        p[0] = quint8(n >> 16); p[1] = quint8(n >> 8); p[2] = quint8(n);
    }

    // One received I/Q sample: noise, and a station that starts 1 s into each slot.
    std::complex<double> antenna()
    {
        std::complex<double> v(m_noise(m_rng), m_noise(m_rng));
        if (m_sample < 0) {
            const double inSlot = double(QDateTime::currentMSecsSinceEpoch() % 120000) / 1000.0;
            if (inSlot >= 1.0 && inSlot < 1.2) { m_sample = 0; m_phase = 0; }
        }
        if (m_sample >= 0) {
            const auto symbol = std::size_t(double(m_sample++) * (12000.0 / 8192.0) / kIqRate);
            if (symbol >= heard.size()) { m_sample = -1; return v; }
            const double hz = heardHz + heard[symbol] * 12000.0 / 8192.0 - double(m_rxHz);
            m_phase = std::fmod(m_phase + 2.0 * kPi * hz / kIqRate, 2.0 * kPi);
            v += std::polar(1e-4, -m_phase);           // the radio's I/Q is mirrored
        }
        return v;
    }

    QUdpSocket* m_socket = nullptr;
    bool m_streaming = false;
    quint32 m_seq = 0;
    int m_turn = 0, m_forward = 0;
    quint32 m_rxHz = 0;
    qint64 m_sample = -1;
    double m_phase = 0;
    std::mt19937 m_rng{5};
    // In 2500 Hz the noise is 10*log10(48000/2500) = 12.8 dB below its total, so with
    // this level the station is at -20 dB, as WSPR counts it.
    std::normal_distribution<double> m_noise{0.0, 1e-4 * std::sqrt(0.5 * 48000.0 / 2500.0 * 100.0)};
};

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
    if (a.size() < 4) { std::fprintf(stderr, "usage: %s <wsprd> <workdir> tune|swr|rx|wspr\n", argv[0]); return 2; }
    const QString mode = a.at(3);

    QThread radioThread;
    FakeHl2 radio;
    const bool listen = mode == QLatin1String("rx");
    if (listen) {
        if (!WsprEncoder::encode(QStringLiteral("K1ABC FN42 30"), radio.heard)) return 3;
        radio.heardHz = wsprDialForBand(QStringLiteral("40m")) + 1455.0;
    }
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
