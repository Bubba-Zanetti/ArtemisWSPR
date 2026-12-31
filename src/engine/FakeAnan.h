#pragma once
// An ANAN radio (openHPSDR Protocol 2) simulated on 127.0.0.1, for the offline tests.
// Included by one .cpp per test. Modelled on ArtemisSDR-NXT's tests/anan_backend_test.cpp
// fake radio, with a transmitter, a power and SWR bridge and a station to hear added.
#include "WsprEncoder.h"
#include "core/backends/anan/AnanProtocol.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QNetworkDatagram>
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
#include <mutex>
#include <random>
#include <vector>

using namespace artemiswspr;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kIqRate = 48000.0;          // what is recorded of the transmit I/Q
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
class FakeAnan : public QObject {
public:
    // What the simulated radio is: its output at full drive and full DUC level, and the
    // bridge figure its power detector really has (0.12 V on a 7000DLE or G2, 0.08 V on an 8000DLE).
    double fullWatts = 225.0;
    double bridgeVolt = 0.12;
    std::atomic<double> gain{1.0};             // output power compared with nominal
    std::atomic<double> reflection{0.05};      // reflected/forward voltage
    std::atomic<bool> keyed{false};
    std::array<uint8_t, WsprEncoder::kNumSymbols> heard{};   // set before connecting
    double heardHz = 0;                        // its lowest tone; 0 = nothing on the band
    std::atomic<int> keyUps{0};
    std::atomic<int> drive{0};                 // the high-priority drive byte, 0..255
    std::atomic<double> watts{0};              // what it is putting out now
    std::atomic<quint32> rxHz{0};              // DDC2, the receiver
    std::atomic<quint32> txHz{0};              // the DUC
    std::atomic<bool> pa{false};
    std::atomic<bool> paWhileKeyed{false};     // the PA was on while there was signal
    quint16 generalPort = 0;
    // Read these only when unkeyed.
    std::vector<std::complex<float>> iq;       // everything sent while keyed, one per 1/48000 s
    double keyedAtMs = 0;                      // UTC of the first of them
    std::atomic<int> ducLost{0};               // DUC packets missing from the sequence
    double ducPeak = 0;                        // the largest DUC sample seen, full scale 1.0

    // On its own thread, before that thread ends: timers and sockets belong to it.
    void close()
    {
        m_running = false;
        qDeleteAll(findChildren<QObject*>(QString(), Qt::FindDirectChildrenOnly));
        m_timer = nullptr;
    }

    bool open()
    {
        for (int base = 31000 + 40 * int(QCoreApplication::applicationPid() % 500); base < 60000; base += 20)
            if (tryBind(base)) {
                m_timer = new QTimer(this);
                m_timer->setTimerType(Qt::PreciseTimer);
                m_timer->setInterval(2);
                connect(m_timer, &QTimer::timeout, this, [this] { tick(); });
                m_timer->start();
                m_clock.start();
                return true;
            }
        return false;
    }

private:
    bool tryBind(int base)
    {
        auto bind = [](QUdpSocket*& s, int port, QObject* parent) {
            s = new QUdpSocket(parent);
            return s->bind(QHostAddress(QHostAddress::LocalHost), quint16(port));
        };
        QObject holder;
        QUdpSocket *general = nullptr, *ddc2 = nullptr;
        std::array<QUdpSocket*, 5> streams{};
        bool ok = bind(general, base - 1, this) && bind(ddc2, base + 12, this);
        for (int i = 0; ok && i < 5; ++i) ok = bind(streams[std::size_t(i)], base + i, this);
        if (!ok) {
            delete general; delete ddc2;
            for (auto* s : streams) delete s;
            return false;
        }
        m_general = general; m_ddc2 = ddc2; m_streams = streams;
        generalPort = quint16(base - 1);
        connect(m_general, &QUdpSocket::readyRead, this, [this] { drain(m_general, 0); });
        connect(m_streams[2], &QUdpSocket::readyRead, this, [this] { drain(m_streams[2], 2); });
        connect(m_streams[4], &QUdpSocket::readyRead, this, [this] { drain(m_streams[4], 4); });
        // Nothing to do with the rest, but they must be read.
        for (int i : {0, 1, 3})
            connect(m_streams[std::size_t(i)], &QUdpSocket::readyRead, this,
                    [this, i] { drain(m_streams[std::size_t(i)], -1); });
        return true;
    }

    static quint32 be32(const quint8* p)
    { return quint32(p[0]) << 24 | quint32(p[1]) << 16 | quint32(p[2]) << 8 | p[3]; }
    static double be24(const quint8* p)
    {
        qint32 v = qint32(p[0]) << 16 | qint32(p[1]) << 8 | p[2];
        if (v & 0x800000) v -= 0x1000000;
        return double(v) / 8388608.0;
    }
    static double phaseWordHz(quint32 w) { return double(w) * AetherSDR::anan::kMasterClockHz / 4294967296.0; }

    void drain(QUdpSocket* s, int kind)
    {
        while (s->hasPendingDatagrams()) {
            const QNetworkDatagram d = s->receiveDatagram();
            m_client = d.senderAddress();
            m_clientPort = quint16(d.senderPort());
            const QByteArray b = d.data();
            const auto* p = reinterpret_cast<const quint8*>(b.constData());
            if (kind == 0 && b.size() >= 60) pa = p[58] & 0x01;
            if (kind == 2 && b.size() >= 1444) highPriority(p);
            if (kind == 4 && b.size() == 1444) duc(p);
        }
    }

    void highPriority(const quint8* p)
    {
        m_running = p[4] & 0x01;
        const bool mox = p[4] & 0x02;
        rxHz = quint32(std::llround(phaseWordHz(be32(p + 17))));
        txHz = quint32(std::llround(phaseWordHz(be32(p + 329))));
        drive = p[345];
        if (mox && !keyed) {
            std::lock_guard<std::mutex> lock(m_txMutex);
            iq.clear();
            iq.reserve(std::size_t(120 * kIqRate));
            m_ducAcc = 0;
            m_ducFill = 0;
            m_ducSum = 0;
            m_ducCount = 0;
            ducPeak = 0;
            keyedAtMs = double(QDateTime::currentMSecsSinceEpoch());
            ++keyUps;
        }
        if (!mox) watts = 0;
        keyed = mox;
    }

    // 240 samples at 192 kHz; four at a time are averaged down to 48 kHz.
    void duc(const quint8* p)
    {
        const quint32 seq = be32(p);
        if (m_ducSeqSeen && seq != m_ducSeq + 1) ducLost += int(seq - m_ducSeq - 1);
        m_ducSeq = seq;
        m_ducSeqSeen = true;
        if (!keyed) return;
        std::lock_guard<std::mutex> lock(m_txMutex);
        for (int s = 0; s < 240; ++s) {
            const std::complex<double> v(be24(p + 4 + 6 * s), be24(p + 7 + 6 * s));
            ducPeak = std::max(ducPeak, std::abs(v));
            m_ducSum += std::norm(v);
            ++m_ducCount;
            m_ducAcc += v;
            if (++m_ducFill == 4) {
                iq.push_back(std::complex<float>(m_ducAcc / 4.0));
                m_ducAcc = 0;
                m_ducFill = 0;
            }
        }
        // About 20 ms of signal for each power reading. Voltage goes with the drive
        // byte and the DUC level; a full-scale tone at full drive is full power.
        if (m_ducCount >= 3840) {
            const double rms = std::sqrt(m_ducSum / double(m_ducCount));
            const double d = drive / 255.0;
            watts = pa ? fullWatts * gain * d * d * rms * rms : 0.0;
            if (pa) paWhileKeyed = true;
            m_ducSum = 0;
            m_ducCount = 0;
        }
    }

    // Every 2 ms: the DDC2 samples owed (384 kHz, 238 to a packet) and a status packet.
    void tick()
    {
        if (!m_running || m_clientPort == 0) { m_clock.restart(); m_sent = 0; return; }
        const qint64 owed = qint64(double(m_clock.nsecsElapsed()) * 1e-9 * 384000.0 / 238.0);
        for (; m_sent < owed; ++m_sent) sendIq();
        if (++m_statusTurn % 5 == 0) sendStatus();
    }

    void sendIq()
    {
        std::array<quint8, AetherSDR::anan::kDdcIqPacketSize> raw{};
        raw[0] = quint8(m_seq >> 24); raw[1] = quint8(m_seq >> 16); raw[2] = quint8(m_seq >> 8); raw[3] = quint8(m_seq);
        ++m_seq;
        raw[13] = 24; raw[15] = 238;
        if (heardHz > 0)
            for (int s = 0; s < 238; ++s) {
                const auto v = antenna();
                put24(raw.data() + 16 + 6 * s, v.real());
                put24(raw.data() + 19 + 6 * s, v.imag());
            }
        m_ddc2->writeDatagram(reinterpret_cast<const char*>(raw.data()), qint64(raw.size()), m_client, m_clientPort);
    }

    void sendStatus()
    {
        QByteArray st(60, 0);
        auto* b = reinterpret_cast<quint8*>(st.data());
        b[0] = quint8(m_statusSeq >> 24); b[1] = quint8(m_statusSeq >> 16);
        b[2] = quint8(m_statusSeq >> 8); b[3] = quint8(m_statusSeq);
        ++m_statusSeq;
        // A detector reads volts = sqrt(watts * bridge), 4095 counts to 5 V, above its zero.
        auto adc = [](double w, double bridge, int zero) {
            return quint16(std::clamp(zero + std::lround(std::sqrt(std::max(w, 0.0) * bridge) / 5.0 * 4095.0), 0L, 4095L));
        };
        const double fwd = watts;
        const double rev = fwd * reflection * reflection;
        const quint16 f = adc(fwd, bridgeVolt, 12);
        const quint16 r = adc(rev, 0.15, 7);              // the backend's reflected figure
        b[4] = keyed ? 0x01 : 0x00;
        b[14] = quint8(f >> 8); b[15] = quint8(f);
        b[22] = quint8(r >> 8); b[23] = quint8(r);
        m_streams[0]->writeDatagram(st, m_client, m_clientPort);
    }

    static void put24(quint8* p, double v)
    {
        const auto n = qint32(std::lround(std::clamp(v, -1.0, 1.0) * 8388607.0));
        p[0] = quint8(n >> 16); p[1] = quint8(n >> 8); p[2] = quint8(n);
    }

    // One received I/Q sample at 384 kHz: noise, and a station that starts 1 s into each slot.
    std::complex<double> antenna()
    {
        std::complex<double> v(m_noise(m_rng), m_noise(m_rng));
        if (m_sample < 0) {
            const double inSlot = double(QDateTime::currentMSecsSinceEpoch() % 120000) / 1000.0;
            if (inSlot >= 1.0 && inSlot < 1.2) { m_sample = 0; m_phase = 0; }
        }
        if (m_sample >= 0) {
            const auto symbol = std::size_t(double(m_sample++) * (12000.0 / 8192.0) / 384000.0);
            if (symbol >= heard.size()) { m_sample = -1; return v; }
            const double hz = heardHz + heard[symbol] * 12000.0 / 8192.0 - double(rxHz.load());
            m_phase = std::fmod(m_phase + 2.0 * kPi * hz / 384000.0, 2.0 * kPi);
            v += std::polar(1e-4, -m_phase);           // openHPSDR I/Q is mirrored
        }
        return v;
    }

    QUdpSocket* m_general = nullptr;
    QUdpSocket* m_ddc2 = nullptr;
    std::array<QUdpSocket*, 5> m_streams{};
    QTimer* m_timer = nullptr;
    QElapsedTimer m_clock;
    QHostAddress m_client;
    quint16 m_clientPort = 0;
    bool m_running = false;
    qint64 m_sent = 0;
    quint32 m_seq = 0, m_statusSeq = 0;
    int m_statusTurn = 0;
    std::mutex m_txMutex;
    std::complex<double> m_ducAcc = 0;
    int m_ducFill = 0;
    double m_ducSum = 0;
    int m_ducCount = 0;
    qint64 m_sample = -1;
    double m_phase = 0;
    quint32 m_ducSeq = 0;
    bool m_ducSeqSeen = false;
    std::mt19937 m_rng{5};
    // In 2500 Hz the noise is 10*log10(384000/2500) = 21.9 dB below its total, so with
    // this level the station is at -20 dB, as WSPR counts it.
    std::normal_distribution<double> m_noise{0.0, 1e-4 * std::sqrt(0.5 * 384000.0 / 2500.0 * 100.0)};
};
} // namespace
