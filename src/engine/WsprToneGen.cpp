#include "WsprToneGen.h"

// _USE_MATH_DEFINES (for M_PI under MSVC) is set on the command line by the
// wspr-encode target, before any header pulls in <cmath> (QByteArray drags it
// in transitively), so it is intentionally not #defined here.
#include <algorithm>
#include <cmath>

namespace artemiswspr {

std::size_t WsprToneGen::samplesPerSymbol(double sampleRateHz)
{
    // One baud period = 8192/12000 s. At 12 kHz -> 8192, at 24 kHz -> 16384.
    return static_cast<std::size_t>(std::lround(sampleRateHz * 8192.0 / 12000.0));
}

std::vector<float> WsprToneGen::synthMono(
    const std::array<uint8_t, WsprEncoder::kNumSymbols>& symbols,
    const WsprTxAudioParams& p)
{
    const std::size_t sps = samplesPerSymbol(p.sampleRateHz);
    const std::size_t leadIn =
        static_cast<std::size_t>(std::lround(p.leadInSec * p.sampleRateHz));
    const std::size_t burst = sps * WsprEncoder::kNumSymbols;

    std::size_t total = leadIn + burst;
    if (p.totalSec > 0.0) {
        const std::size_t want =
            static_cast<std::size_t>(std::lround(p.totalSec * p.sampleRateHz));
        total = want; // pad with trailing silence or truncate
    }

    std::vector<float> out(total, 0.0f);

    // Continuous-phase 4-FSK across the 162 symbols.
    double phase = 0.0;
    const std::size_t end = std::min(total, leadIn + burst);
    for (std::size_t n = leadIn; n < end; ++n) {
        const std::size_t symIdx = (n - leadIn) / sps;
        if (symIdx >= WsprEncoder::kNumSymbols) break;
        const double freq =
            p.baseToneHz + static_cast<double>(symbols[symIdx]) * kBaud;
        phase += 2.0 * M_PI * freq / p.sampleRateHz;
        if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
        // 20 ms raised-cosine rise and fall: no key click at either end.
        const double ramp = 0.020 * p.sampleRateHz;
        const double edge = std::min({1.0, double(n - leadIn) / ramp,
                                      double(leadIn + burst - 1 - n) / ramp});
        const double env = 0.5 - 0.5 * std::cos(M_PI * edge);
        out[n] = static_cast<float>(p.amplitude * env * std::sin(phase));
    }
    return out;
}

QByteArray WsprToneGen::toInt16Stereo(const std::vector<float>& mono)
{
    QByteArray pcm;
    pcm.resize(static_cast<int>(mono.size()) * 2 * static_cast<int>(sizeof(qint16)));
    auto* s = reinterpret_cast<qint16*>(pcm.data());
    for (float v : mono) {
        const float c = std::clamp(v, -1.0f, 1.0f);
        auto iv = static_cast<int>(std::lround(c * 32767.0f));
        iv = std::clamp(iv, -32768, 32767);
        *s++ = static_cast<qint16>(iv); // left
        *s++ = static_cast<qint16>(iv); // right
    }
    return pcm;
}

} // namespace artemiswspr
