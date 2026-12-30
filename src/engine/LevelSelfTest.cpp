// ArtemisWSPR -- how strongly the SunSDR transmit chain drives the radio. Runs the
// real transmit processing with no radio and prints the level it would send.
// Exit 0 = the level wsprTxLevel() in WsprBands.h was worked out for.
// 1.0 = what the radio's power setting assumes (Artemis's own tune tone).
#include "core/backends/sunsdr/SunSdrTxDsp.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

using namespace AetherSDR::sunsdr;

struct Level { double early = 0, late = 0, peak = 0; };

static Level run(double amplitude, double toneHz, double seconds, std::string* error)
{
    SunSdrTxDsp dsp;
    Level r;
    if (!dsp.configure(SunSdrTxMode::Usb, {100.0, 3000.0}, error) || !dsp.setMicrophoneGain(1.0)) return r;
    double sum = 0; long n = 0, total = 0;
    const long rate = long(kTxWireRateHz);
    dsp.setPacketHandler([&](std::span<const std::complex<float>> packet) {
        for (const auto& s : packet) {
            const double m = std::abs(s);
            ++total;
            r.peak = std::max(r.peak, m);
            sum += m * m;
            if (++n == rate / 2) {                       // half-second averages
                const double rms = std::sqrt(sum / n);
                if (total <= rate * 3 / 2 && total > rate) r.early = rms;
                r.late = rms;
                sum = 0; n = 0;
            }
        }
    });
    if (!dsp.beginSession()) { *error = "session"; return r; }
    std::array<float, SunSdrTxDsp::kInputSamples> mic{};
    const long blocks = long(seconds * SunSdrTxDsp::kInputRateHz / mic.size());
    double phase = 0;
    for (long b = 0; b < blocks; ++b) {
        for (float& s : mic) { s = float(amplitude * std::sin(phase)); phase = std::fmod(phase + 6.283185307179586 * toneHz / SunSdrTxDsp::kInputRateHz, 6.283185307179586); }
        if (!dsp.processMicrophone(mic) && dsp.errors()) { *error = "processing"; return r; }
    }
    return r;
}

int main()
{
    int bad = 0;
    for (double a : {0.3, 0.5, 0.85}) {
        std::string error;
        const Level l = run(a, 1500.0, 6.0, &error);
        if (!error.empty()) { std::fprintf(stderr, "FAIL %s\n", error.c_str()); return 1; }
        const bool ok = std::abs(l.late - 0.894) < 0.02 && std::abs(l.early - l.late) < 0.01 && l.peak <= 1.0;
        if (!ok) ++bad;
        std::printf("  [%s] audio %.2f -> level after 1 s %.3f, settled %.3f, peak %.3f, power %.0f%%\n",
                    ok ? "ok" : "FAIL", a, l.early, l.late, l.peak, 100 * l.late * l.late);
    }
    std::puts(bad ? "levelselftest: FAIL" : "levelselftest: PASS");
    return bad ? 1 : 0;
}
