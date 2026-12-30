// ArtemisWSPR -- offline live-RX pipeline self-test (Milestone 2).
//
// Proves the NEW M2 receive path end to end WITHOUT a radio:
//
//   wsprgen WAV (12 kHz mono, known message)
//       -> linear-upsample to 24 kHz   (mimics the SunSDR/HL2 slice-audio feed)
//       -> WsprSlotBuffer::addSamples   (the real 24k->12k decimating FIR + slot
//                                         accumulation used by WsprRxEngine)
//       -> WsprSlotBuffer::takeSlot      (zero-pad/truncate to kSlotSamples)
//       -> WsprDecodeJob                 (the real WAV writer + wsprd + parser)
//       -> spots
//
// If the known callsign comes back, every piece of code that runs live (apart
// from the backend socket I/O itself) is exercised against a known-good signal.
// This lets us validate the pipeline before the user spends time at the radio.
//
// Usage: wspr-pipe-selftest <in12k.wav> <wsprd.exe> <workdir> <expected-call> [level]
// level multiplies the audio: a real radio with AGC off can be a millionth of full scale.
// Below 1, a thump a thousand times louder is added at the start, as when changing band.
//
// This is ArtemisWSPR code and links the GPLv3 decode chain, so it is GPLv3.

#include "WsprSlotBuffer.h"
#include "WsprDecodeJob.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTimer>
#include <QFile>
#include <QtGlobal>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using artemiswspr::WsprSlotBuffer;
using artemiswspr::WsprDecodeJob;

// Minimal 16-bit PCM mono WAV reader. Returns samples as float in [-1,1] and
// the sample rate via *rateHz. Good enough for wsprgen's canonical output.
static bool readPcm16MonoWav(const QString& path, std::vector<float>& out, uint32_t* rateHz)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "selftest: cannot open %s\n", qPrintable(path));
        return false;
    }
    const QByteArray all = f.readAll();
    const auto* p = reinterpret_cast<const uint8_t*>(all.constData());
    const int n = all.size();
    if (n < 44 || std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0) {
        std::fprintf(stderr, "selftest: %s is not a RIFF/WAVE file\n", qPrintable(path));
        return false;
    }
    auto rdU32 = [&](int off) {
        return uint32_t(p[off]) | (uint32_t(p[off + 1]) << 8) |
               (uint32_t(p[off + 2]) << 16) | (uint32_t(p[off + 3]) << 24);
    };
    auto rdU16 = [&](int off) { return uint16_t(p[off]) | (uint16_t(p[off + 1]) << 8); };

    uint16_t channels = 1, bits = 16;
    uint32_t sampleRate = 12000;
    int dataOff = -1, dataLen = 0;
    int off = 12; // first chunk after "WAVE"
    while (off + 8 <= n) {
        const uint32_t id = rdU32(off);
        const uint32_t sz = rdU32(off + 4);
        const int body = off + 8;
        if (std::memcmp(p + off, "fmt ", 4) == 0 && body + 16 <= n) {
            channels   = rdU16(body + 2);
            sampleRate = rdU32(body + 4);
            bits       = rdU16(body + 14);
        } else if (std::memcmp(p + off, "data", 4) == 0) {
            dataOff = body;
            dataLen = int(qMin<uint32_t>(sz, uint32_t(n - body)));
            break;
        }
        off = body + int(sz) + (int(sz) & 1); // chunks are word-aligned
    }
    if (dataOff < 0 || channels != 1 || bits != 16) {
        std::fprintf(stderr, "selftest: need 16-bit mono PCM (got ch=%u bits=%u)\n",
                     unsigned(channels), unsigned(bits));
        return false;
    }
    const int count = dataLen / 2;
    out.resize(size_t(count));
    const auto* s = reinterpret_cast<const int16_t*>(p + dataOff);
    for (int i = 0; i < count; ++i)
        out[size_t(i)] = float(s[i]) / 32768.0f;
    if (rateHz) *rateHz = sampleRate;
    return true;
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() < 5) {
        std::fprintf(stderr,
            "usage: %s <in12k.wav> <wsprd.exe> <workdir> <expected-call>\n",
            qPrintable(a.value(0)));
        return 2;
    }
    const QString inWav   = a.at(1);
    const QString wsprd   = a.at(2);
    const QString workDir = a.at(3);
    const QString expect  = a.at(4).toUpper();

    std::vector<float> in;
    uint32_t rate = 0;
    if (!readPcm16MonoWav(inWav, in, &rate)) return 2;
    std::fprintf(stderr, "selftest: read %zu samples @ %u Hz from %s\n",
                 in.size(), unsigned(rate), qPrintable(inWav));
    if (rate != 12000)
        std::fprintf(stderr, "selftest: WARNING input is %u Hz, expected 12000\n", unsigned(rate));

    const float level = a.size() > 5 ? a.at(5).toFloat() : 1.0f;
    for (size_t i = 0; i < in.size(); ++i)
        in[i] = level * (level < 1.0f && i < 600 ? (i % 40 < 20 ? 1000.0f : -1000.0f) : in[i]);

    // Linear-upsample 12 kHz -> 24 kHz to mimic the backend's slice-audio rate,
    // then run it straight back through the real decimating slot buffer.
    WsprSlotBuffer slot;
    std::vector<float> frame;          // feed in ~20 ms frames like a live stream
    frame.reserve(960);
    const size_t N = in.size();
    for (size_t i = 0; i < N; ++i) {
        const float cur = in[i];
        const float nxt = (i + 1 < N) ? in[i + 1] : cur;
        frame.push_back(cur);                    // sample at 24k phase 0
        frame.push_back(0.5f * (cur + nxt));     // interpolated 24k phase 1
        if (frame.size() >= 960) {
            slot.addSamples(frame.data(), frame.size());
            frame.clear();
        }
    }
    if (!frame.empty())
        slot.addSamples(frame.data(), frame.size());

    std::vector<float> slot12k = slot.takeSlot();
    std::fprintf(stderr, "selftest: slot buffer produced %zu samples @ 12 kHz (want %zu)\n",
                 slot12k.size(), size_t(WsprSlotBuffer::kSlotSamples));

    int exitCode = 1; // assume fail until we see the expected call
    auto* job = new WsprDecodeJob(wsprd, workDir);

    QObject::connect(job, &WsprDecodeJob::finished, &app,
        [&](const QList<WsprDecodeJob::Spot>& spots) {
            std::fprintf(stderr, "selftest: wsprd returned %d spot(s)\n", int(spots.size()));
            for (const auto& s : spots) {
                std::fprintf(stderr, "  %s  SNR %d  dt %.1f  %.6f MHz  drift %d  %s\n",
                             qPrintable(s.hhmm), s.snr, s.dt, s.freqMHz, s.drift,
                             qPrintable(s.message));
                if (s.message.toUpper().contains(expect))
                    exitCode = 0;
            }
            std::fprintf(stderr, exitCode == 0
                ? "selftest: PASS -- expected call '%s' decoded through the live pipeline\n"
                : "selftest: FAIL -- expected call '%s' not found in decoded spots\n",
                qPrintable(expect));
            app.quit();
        });
    QObject::connect(job, &WsprDecodeJob::failed, &app,
        [&](const QString& why) {
            std::fprintf(stderr, "selftest: FAIL -- decode job failed: %s\n", qPrintable(why));
            exitCode = 3;
            app.quit();
        });

    // A real slot is ~2 min of audio; wsprd on one slot is seconds. Guard anyway.
    QTimer::singleShot(120000, &app, [&] {
        std::fprintf(stderr, "selftest: FAIL -- timed out waiting for wsprd\n");
        exitCode = 4;
        app.quit();
    });

    // dialHz is arbitrary here: it only scales reported absolute frequency, not
    // the message decode. Use a plausible 20 m WSPR dial.
    job->start(slot12k, QDateTime::currentDateTimeUtc(), 14095600.0, /*deep=*/false);

    app.exec();
    return exitCode;
}
