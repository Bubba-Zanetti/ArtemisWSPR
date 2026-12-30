// ArtemisWSPR -- offline test of WsprTxSession (key / paced audio / unkey).
//
// A simulated clock and a simulated radio stand in for the hardware. The radio
// model has the SunSDR's limits: a 127-packet (650 ms) queue that drops what does
// not fit, silence when it runs dry, and no audio accepted while unkeyed. What
// would have gone on the air is recorded and then decoded with wsprd.
//
// Usage: wspr-txsession-selftest <wsprd.exe> <workdir> "CALL GRID DBM"

#include "WsprEncoder.h"
#include "WsprToneGen.h"
#include "WsprTxEngine.h"
#include "WsprTxSession.h"
#include "WsprDecodeJob.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>
#include <vector>

using namespace artemiswspr;

namespace {
constexpr double kRate = 24000.0;
int g_failures = 0;

void check(bool ok, const char* what)
{
    std::fprintf(stderr, "  [%s] %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_failures;
}

struct FakeRadio {
    double now = 0;
    double keyDelay = 0;          // how long key(true) blocks
    bool keyed = false;
    int keyUps = 0, keyDowns = 0;
    double keyedAt = -1, unkeyedAt = -1;
    std::size_t dropped = 0, submittedUnkeyed = 0, gaps = 0, maxDepth = 0;
    std::deque<float> queue;
    std::vector<float> air = std::vector<float>(std::size_t(120 * kRate), 0.0f);
    bool sawAudio = false;
    std::size_t airPos = 0;
    double queueSec = 127 * 0.00512;   // SunSDR; the HL2 holds 0.25 s and drops the oldest

    WsprTxSession::Port port()
    {
        WsprTxSession::Port p;
        p.clock = [this] { return now; };
        p.key = [this](bool on) {
            if (on) { ++keyUps; keyed = true; keyedAt = now; advance(keyDelay); }
            else { ++keyDowns; keyed = false; unkeyedAt = now; queue.clear(); }
        };
        p.audio = [this](const QByteArray& pcm) {
            const auto* s = reinterpret_cast<const qint16*>(pcm.constData());
            const std::size_t n = std::size_t(pcm.size()) / 4;
            if (!keyed) { submittedUnkeyed += n; return; }
            const auto cap = std::size_t(queueSec * kRate);
            for (std::size_t i = 0; i < n; ++i) {
                if (queue.size() >= cap) { ++dropped; continue; }
                queue.push_back(float(s[2 * i]) / 32768.0f);
            }
            maxDepth = std::max(maxDepth, queue.size());
            if (n) sawAudio = true;
        };
        return p;
    }
    void advance(double dt)
    {
        now += dt;
        const auto to = std::min(air.size(), std::size_t(now * kRate));
        for (; airPos < to; ++airPos) {
            if (!keyed) continue;
            if (queue.empty()) { if (sawAudio) ++gaps; continue; }
            air[airPos] = queue.front();
            queue.pop_front();
        }
    }
};

std::vector<float> burst(const QString& msg, double tone)
{
    std::array<uint8_t, WsprEncoder::kNumSymbols> sym{};
    if (!WsprEncoder::encode(msg, sym)) return {};
    WsprTxAudioParams p;
    p.sampleRateHz = kRate; p.baseToneHz = tone; p.amplitude = 0.5; p.leadInSec = 1.0;
    return WsprToneGen::synthMono(sym, p);
}
} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() < 4) { std::fprintf(stderr, "usage: %s <wsprd> <workdir> \"MSG\"\n", argv[0]); return 2; }
    const QString message = a.at(3).trimmed().toUpper();
    const std::vector<float> mono = burst(message, 1460.0);
    if (mono.empty()) { std::fprintf(stderr, "could not encode message\n"); return 3; }
    QString why;

    std::fprintf(stderr, "normal transmission (irregular ticks, slow key-up):\n");
    FakeRadio r;
    r.keyDelay = 0.18;
    r.advance(0.05);
    {
        WsprTxSession s(r.port(), kRate);
        check(s.start(mono, 1.0, &why), "starts at the beginning of a slot");
        std::mt19937 rng(7);
        std::uniform_real_distribution<double> step(0.010, 0.120);
        auto res = WsprTxSession::Result::Running;
        while (res == WsprTxSession::Result::Running && r.now < 119) {
            r.advance(step(rng));
            res = s.tick(&why);
        }
        check(res == WsprTxSession::Result::Finished, "finishes by itself");
    }
    check(r.keyUps == 1 && r.keyDowns == 1, "keyed once, unkeyed once");
    check(!r.keyed, "ends unkeyed");
    check(r.dropped == 0, "radio queue never overflowed");
    check(r.submittedUnkeyed == 0, "no audio sent while unkeyed");
    check(r.unkeyedAt > 111.5 && r.unkeyedAt < 113.0, "unkeys just after the last symbol");
    std::size_t tail = 0;
    for (std::size_t i = std::size_t(1.1 * kRate); i < std::size_t(111.4 * kRate); ++i)
        tail = (r.air[i] == 0.0f) ? tail + 1 : (tail > 40 ? tail : 0);
    check(tail <= 40, "no break in the signal");
    std::fprintf(stderr, "      keyed %.2f..%.2f s, deepest queue %.0f ms\n",
                 r.keyedAt, r.unkeyedAt, r.maxDepth / kRate * 1000);

    std::fprintf(stderr, "tuning tone:\n");
    { FakeRadio q; q.keyDelay = 0.18; WsprTxSession s(q.port(), kRate);
      check(s.start(WsprTxEngine::tuneTone(1500.0, 10.0, kRate), 0.0, &why), "starts");
      auto res = WsprTxSession::Result::Running;
      while (res == WsprTxSession::Result::Running && q.now < 30) { q.advance(0.02); res = s.tick(&why); }
      check(res == WsprTxSession::Result::Finished && !q.keyed && q.keyUps == 1 && q.keyDowns == 1
            && q.unkeyedAt > 10.0 && q.unkeyedAt < 11.0, "stops by itself after 10 s");
      check(q.dropped == 0 && q.submittedUnkeyed == 0, "none of it lost"); }

    std::fprintf(stderr, "Hermes-Lite 2 queue (250 ms):\n");
    { FakeRadio q; q.queueSec = 0.25; q.keyDelay = 0.05; WsprTxSession s(q.port(), kRate, 0.15);
      check(s.start(mono, 1.0, &why), "starts");
      std::mt19937 rng(9);
      std::uniform_real_distribution<double> step(0.015, 0.060);
      auto res = WsprTxSession::Result::Running;
      while (res == WsprTxSession::Result::Running && q.now < 119) { q.advance(step(rng)); res = s.tick(&why); }
      check(res == WsprTxSession::Result::Finished && q.dropped == 0 && q.maxDepth < 0.22 * kRate,
            "never overfills it"); }
    { FakeRadio q, ref; q.queueSec = ref.queueSec = 0.25;
      WsprTxSession s(q.port(), kRate, 0.15), t(ref.port(), kRate, 0.15);
      s.start(mono, 1.0, &why); t.start(mono, 1.0, &why);
      for (int i = 0; i < 1000; ++i) {
          ref.advance(0.02); t.tick(&why);
          if (i < 500 || i >= 520) { q.advance(i == 520 ? 0.42 : 0.02); s.tick(&why); }
      }
      double same = 0, all = 0;                 // the rest must line up with an undisturbed one
      for (std::size_t i = std::size_t(12 * kRate); i < std::size_t(19 * kRate); ++i) {
          same += q.air[i] * ref.air[i]; all += ref.air[i] * ref.air[i]; }
      check(q.keyed && q.dropped == 0 && all > 0 && same > 0.95 * all, "a short stall leaves the rest in step");
      s.abort(); t.abort(); }

    std::fprintf(stderr, "stop button:\n");
    { FakeRadio q; WsprTxSession s(q.port(), kRate); s.start(mono, 1.0, &why);
      for (int i = 0; i < 200; ++i) { q.advance(0.02); s.tick(&why); }
      s.abort();
      check(!q.keyed && q.keyDowns == 1, "unkeys immediately");
      s.tick(&why); q.advance(1); s.abort();
      check(q.keyUps == 1 && q.keyDowns == 1 && q.submittedUnkeyed == 0, "stays off afterwards"); }

    std::fprintf(stderr, "faults:\n");
    { FakeRadio q; { WsprTxSession s(q.port(), kRate); s.start(mono, 1.0, &why); }
      check(!q.keyed && q.keyDowns == 1, "unkeys if destroyed mid-transmission"); }
    { FakeRadio q; q.advance(3.0); WsprTxSession s(q.port(), kRate);
      check(!s.start(mono, 1.0, &why) && q.keyUps == 0, "never keys late in a slot"); }
    { FakeRadio q; q.keyDelay = 4.0; WsprTxSession s(q.port(), kRate);
      check(!s.start(mono, 1.0, &why) && !q.keyed, "gives up if keying is too slow"); }
    { FakeRadio q; WsprTxSession s(q.port(), kRate); s.start(mono, 1.0, &why);
      for (int i = 0; i < 100; ++i) { q.advance(0.02); s.tick(&why); }
      q.advance(5.0);
      check(s.tick(&why) == WsprTxSession::Result::Failed && !q.keyed, "unkeys after a stall"); }
    { FakeRadio q; WsprTxSession s(q.port(), kRate);
      check(!s.start(std::vector<float>(std::size_t(300 * kRate), 0.1f), 1.0, &why)
            && q.keyUps == 0, "refuses an over-long transmission"); }

    std::fprintf(stderr, "decode what went on the air:\n");
    std::vector<float> rx(std::size_t(114 * 12000));
    std::mt19937 rng(1);
    std::normal_distribution<float> noise(0.0f, 0.02f);
    for (std::size_t i = 0; i < rx.size(); ++i)
        rx[i] = std::clamp(0.5f * (r.air[2 * i] + r.air[2 * i + 1]) + noise(rng), -1.0f, 1.0f);
    bool decoded = false;
    auto* job = new WsprDecodeJob(a.at(1), a.at(2));
    QObject::connect(job, &WsprDecodeJob::finished, &app, [&](const QList<WsprDecodeJob::Spot>& spots) {
        for (const auto& s : spots) {
            std::fprintf(stderr, "      %s  SNR %d  DT %.1f  %.6f MHz\n",
                         qPrintable(s.message), s.snr, s.dt, s.freqMHz);
            if (s.message.trimmed().toUpper() == message && std::fabs(s.dt) < 0.4
                && std::fabs(s.freqMHz - (7.0386 + 1462.2e-6)) < 3e-6) decoded = true;
        }
        app.quit();
    });
    QObject::connect(job, &WsprDecodeJob::failed, &app, [&](const QString& e) {
        std::fprintf(stderr, "%s\n", qPrintable(e)); app.quit(); });
    QTimer::singleShot(60000, &app, [&] { app.quit(); });
    job->start(rx, QDateTime::fromSecsSinceEpoch(1700000040 / 120 * 120, Qt::UTC), 7038600.0, false);
    app.exec();
    check(decoded, "wsprd decodes it with the right text, time and frequency");

    std::fprintf(stderr, g_failures ? "FAIL (%d)\n" : "PASS\n", g_failures);
    return g_failures ? 1 : 0;
}
