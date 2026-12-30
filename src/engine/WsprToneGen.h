#pragma once
#include "WsprEncoder.h"

#include <QByteArray>
#include <array>
#include <cstdint>
#include <vector>

namespace artemiswspr {

// Parameters for synthesising a WSPR transmit burst.
struct WsprTxAudioParams {
    double sampleRateHz = 24000.0;  // backend TX-audio rate (HL2/SunSDR = 24 kHz)
    double baseToneHz   = 1500.0;   // audio frequency of symbol 0 (USB passband)
    double amplitude    = 0.5;      // peak as a fraction of full scale (headroom!)
    double leadInSec    = 1.0;      // silence before the first symbol (DT, ~1 s)
    double totalSec     = 0.0;      // pad/truncate to this length; 0 = burst only
};

// WSPR 4-FSK continuous-phase synthesis. The four tones are spaced by the baud
// rate (12000/8192 Hz) and each symbol lasts one baud period; the phase is
// carried across symbol boundaries so there are no spectral splatter steps —
// exactly what the live transmitter must feed the modulator.
class WsprToneGen {
public:
    // Tone spacing == symbol rate == 12000/8192 Hz ≈ 1.46484 Hz.
    static constexpr double kBaud = 12000.0 / 8192.0;

    // Mono float audio in [-1, 1] for the 162 symbols. Signal sits at
    // baseToneHz..baseToneHz+3*kBaud, offset by leadInSec of silence.
    static std::vector<float> synthMono(
        const std::array<uint8_t, WsprEncoder::kNumSymbols>& symbols,
        const WsprTxAudioParams& p);

    // Samples per symbol at a given rate: round(rate * 8192 / 12000). Integer at
    // 12 kHz (8192) and 24 kHz (16384), the two rates we actually use.
    static std::size_t samplesPerSymbol(double sampleRateHz);

    // Pack mono float [-1, 1] into int16 interleaved stereo (L = R), the shape
    // IRadioBackend::submitTxAudio() expects.
    static QByteArray toInt16Stereo(const std::vector<float>& mono);
};

} // namespace artemiswspr
