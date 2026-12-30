// ArtemisWSPR -- offline TRANSMIT self-test (Milestone 4).
//
// Proves the engine's own TX chain end to end WITHOUT keying a radio:
//
//   message -> WsprEncoder (162 channel symbols)
//           -> WsprToneGen (continuous-phase 4-FSK, 12 kHz mono)
//           -> + a little noise, padded to a 114 s slot
//           -> WsprDecodeJob (WAV + wsprd + parser)
//           -> recovered message
//
// If the message comes back, the encoder and tone generator produce a signal
// the standard decoder reads — i.e. the bytes we would feed the transmitter are
// correct. This is the closed loop that lets TX be built and trusted before any
// RF, which is the whole point of dummy-load-first bring-up.
//
// Usage: wspr-tx-selftest <wsprd.exe> <workdir> "CALL GRID DBM"
//
// GPLv3 (links the vendored encoder + decoder chain).

#include "WsprEncoder.h"
#include "WsprToneGen.h"
#include "WsprDecodeJob.h"
#include "WsprMessage.h"
#include "WsprTxEngine.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cstdio>
#include <random>
#include <vector>

using namespace artemiswspr;

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() < 4) {
        std::fprintf(stderr,
            "usage: %s <wsprd.exe> <workdir> \"CALL GRID DBM\"\n",
            qPrintable(a.value(0)));
        return 2;
    }
    // 0) What gets sent, in turn, for each kind of station.
    auto msgs = [](const char* call, const char* grid, bool six) {
        WsprConfig c;
        c.reporterCall = call; c.reporterGrid = grid; c.txReportDbm = 30; c.txSixCharGrid = six;
        return WsprTxEngine(c).messages().join('|');
    };
    const bool planOk = msgs("vk3abc", "qf22lc", false) == "VK3ABC QF22 30"
        && msgs("VK3ABC", "QF22lc", true) == "VK3ABC QF22 30|<VK3ABC> QF22LC 30"
        && msgs("VK/W1ABC", "QF22", false) == "VK/W1ABC 30"
        && msgs("VK/W1ABC", "QF22lc", false) == "VK/W1ABC 30|<VK/W1ABC> QF22LC 30"
        && wsprCallValid("E73AB") && wsprCallValid("K1A") && wsprCallValid("VK/W1ABC")
        && wsprCallValid("W1ABC/7") && wsprCallValid("W1ABC/12") && !wsprCallValid("")
        && !wsprCallValid("ABCDEF") && !wsprCallValid("VK3ABCD") && !wsprCallValid("ABCD/W1ABC")
        && !wsprCallValid("W1ABC/QRP");
    const std::vector<float> tone = WsprTxEngine::tuneTone(1500.0, 10.0, 24000.0);
    const bool toneOk = tone.size() == 240000 && std::abs(tone.front()) < 0.01f && std::abs(tone.back()) < 0.01f
        && *std::max_element(tone.begin(), tone.end()) <= 0.5f;
    std::fprintf(stderr, "txselftest: message plan %s, tuning tone %s\n", planOk ? "ok" : "WRONG", toneOk ? "ok" : "WRONG");
    if (!planOk || !toneOk) return 6;

    const QString wsprd   = a.at(1);
    const QString workDir = a.at(2);
    const QString message = a.at(3).trimmed().toUpper();

    // 1) Encode.
    std::array<uint8_t, WsprEncoder::kNumSymbols> symbols{};
    if (!WsprEncoder::encode(message, symbols)) {
        std::fprintf(stderr, "txselftest: FAIL -- could not encode \"%s\"\n",
                     qPrintable(message));
        return 3;
    }
    std::fprintf(stderr, "txselftest: encoded %d symbols for \"%s\"\n",
                 WsprEncoder::kNumSymbols, qPrintable(message));

    // 2) Synthesise a 12 kHz mono burst in a full 114 s slot (what wsprd reads).
    WsprTxAudioParams p;
    p.sampleRateHz = 12000.0;
    p.baseToneHz   = 1500.0;   // WSPR audio window centre
    p.amplitude    = 0.5;
    p.leadInSec    = 1.0;      // DT ~ 1 s
    p.totalSec     = 114.0;
    std::vector<float> mono = WsprToneGen::synthMono(symbols, p);

    // 3) A touch of Gaussian noise: a perfectly clean tone over silence breaks
    //    the decoder's SNR/sync statistics (see wsprgen.c). ~0.02 RMS is plenty.
    std::mt19937 rng(1);
    std::normal_distribution<float> noise(0.0f, 0.02f);
    for (float& s : mono) s = std::clamp(s + noise(rng), -1.0f, 1.0f);

    std::fprintf(stderr, "txselftest: synthesised %zu samples @ 12 kHz (%.1f s)\n",
                 mono.size(), mono.size() / 12000.0);

    // 4) Decode through the real job (WAV writer + wsprd + parser).
    int exitCode = 1;
    auto* job = new WsprDecodeJob(wsprd, workDir);
    QObject::connect(job, &WsprDecodeJob::finished, &app,
        [&](const QList<WsprDecodeJob::Spot>& spots) {
            std::fprintf(stderr, "txselftest: wsprd returned %d spot(s)\n",
                         int(spots.size()));
            for (const auto& s : spots) {
                std::fprintf(stderr, "  %s  SNR %d  %.6f MHz  %s\n",
                             qPrintable(s.hhmm), s.snr, s.freqMHz,
                             qPrintable(s.message));
                if (s.message.trimmed().toUpper() == message)
                    exitCode = 0;
            }
            std::fprintf(stderr, exitCode == 0
                ? "txselftest: PASS -- \"%s\" round-tripped encode->tonegen->wsprd\n"
                : "txselftest: FAIL -- \"%s\" not recovered\n",
                qPrintable(message));
            app.quit();
        });
    QObject::connect(job, &WsprDecodeJob::failed, &app,
        [&](const QString& why) {
            std::fprintf(stderr, "txselftest: FAIL -- decode job failed: %s\n",
                         qPrintable(why));
            exitCode = 4;
            app.quit();
        });
    QTimer::singleShot(120000, &app, [&] {
        std::fprintf(stderr, "txselftest: FAIL -- timed out\n");
        exitCode = 5;
        app.quit();
    });

    job->start(mono, QDateTime::currentDateTimeUtc(), 14095600.0, /*deep=*/false);
    app.exec();
    return exitCode;
}
