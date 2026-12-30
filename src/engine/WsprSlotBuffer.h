#pragma once
#include <vector>
#include <cstddef>

namespace artemiswspr {

// Accumulates one WSPR slot's worth of receive audio, decimating the backend's
// 24 kHz demodulated USB audio to the 12 kHz the decoder reads.
//
// The caller (WsprRxEngine) owns slot timing: it feeds 24 kHz mono samples as
// they arrive and, at each even-UTC-minute boundary, calls takeSlot() to pull
// the accumulated 12 kHz samples (padded/truncated to the decoder's fixed
// length) and start the next slot.
class WsprSlotBuffer {
public:
    static constexpr double kInRateHz  = 24000.0;
    static constexpr double kOutRateHz = 12000.0;
    // The decoder reads exactly 114 s at 12 kHz.
    static constexpr std::size_t kSlotSamples = 114 * 12000; // 1,368,000

    WsprSlotBuffer();

    // Feed one channel of 24 kHz demodulated audio.
    void addSamples(const float* in24k, std::size_t count);

    // How many 12 kHz samples are buffered for the current slot.
    std::size_t bufferedOut() const { return m_out.size(); }

    // Pull the current slot as exactly kSlotSamples of 12 kHz audio (zero-padded
    // if short, truncated if long) and reset for the next slot.
    std::vector<float> takeSlot();

    // Drop the current slot without emitting (e.g. at startup or on band change).
    void reset();

private:
    // 2:1 decimating low-pass FIR. Cutoff well below the 6 kHz output Nyquist;
    // the WSPR window (1300-1700 Hz) sits far inside it.
    std::vector<float> m_taps;
    std::vector<float> m_hist;   // circular history of last N input samples
    std::size_t m_histPos = 0;
    int m_phase = 0;             // emit an output every 2nd input sample

    std::vector<float> m_out;    // decimated 12 kHz samples for this slot
};

} // namespace artemiswspr
