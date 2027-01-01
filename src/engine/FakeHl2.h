#pragma once
// A Hermes-Lite 2 simulated on 127.0.0.1, for the offline tests. Included by one .cpp per test.
#include "WsprEncoder.h"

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
    int slowStartMs = 0;                       // ignore every start for this long after the first
    std::atomic<int> startsIgnored{0};
    std::atomic<quint32> m_rxHz{0};            // where it was told to receive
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
            if (p[2] == 0x04) {
                const bool start = p[3] & 1;
                if (start && !m_firstStart.isValid()) m_firstStart.start();
                if (start && slowStartMs > 0 && m_firstStart.elapsed() < slowStartMs) ++startsIgnored;
                else m_streaming = start;
            }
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
            const double hz = heardHz + heard[symbol] * 12000.0 / 8192.0 - double(m_rxHz.load());
            m_phase = std::fmod(m_phase + 2.0 * kPi * hz / kIqRate, 2.0 * kPi);
            v += std::polar(1e-4, -m_phase);           // the radio's I/Q is mirrored
        }
        return v;
    }

    QUdpSocket* m_socket = nullptr;
    bool m_streaming = false;
    QElapsedTimer m_firstStart;
    quint32 m_seq = 0;
    int m_turn = 0, m_forward = 0;
    qint64 m_sample = -1;
    double m_phase = 0;
    std::mt19937 m_rng{5};
    // In 2500 Hz the noise is 10*log10(48000/2500) = 12.8 dB below its total, so with
    // this level the station is at -20 dB, as WSPR counts it.
    std::normal_distribution<double> m_noise{0.0, 1e-4 * std::sqrt(0.5 * 48000.0 / 2500.0 * 100.0)};
};
} // namespace
