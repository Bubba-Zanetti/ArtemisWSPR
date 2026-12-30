#include "WsprSlotBuffer.h"

// NOTE: _USE_MATH_DEFINES (for M_PI under MSVC) must be set before any header
// pulls in <cmath>. WsprSlotBuffer.h includes <vector>, which on MSVC drags in
// <cmath> transitively -- so defining it here would be too late. It is set on
// the command line instead (target_compile_definitions in CMakeLists.txt).
#include <cmath>
#include <algorithm>

namespace artemiswspr {

namespace {
// Windowed-sinc low-pass, designed once. 31 taps, cutoff fc relative to the
// 24 kHz input. fc = 5000 Hz -> normalized 5000/24000 ~= 0.208, giving a stop
// band comfortably below the 6 kHz output Nyquist while passing the WSPR window.
constexpr int    kNumTaps = 31;
constexpr double kCutoffHz = 5000.0;

std::vector<float> designLowpass()
{
    std::vector<float> h(kNumTaps);
    const double fc = kCutoffHz / WsprSlotBuffer::kInRateHz; // cycles/sample
    const int    M  = kNumTaps - 1;
    double sum = 0.0;
    for (int n = 0; n < kNumTaps; ++n) {
        const double k = n - M / 2.0;
        double sinc = (std::abs(k) < 1e-9) ? 2.0 * fc
                                           : std::sin(2.0 * M_PI * fc * k) / (M_PI * k);
        // Hamming window
        const double w = 0.54 - 0.46 * std::cos(2.0 * M_PI * n / M);
        h[n] = static_cast<float>(sinc * w);
        sum += h[n];
    }
    for (float& v : h) v /= static_cast<float>(sum); // unity DC gain
    return h;
}
} // namespace

WsprSlotBuffer::WsprSlotBuffer()
    : m_taps(designLowpass()), m_hist(static_cast<std::size_t>(kNumTaps), 0.0f)
{
    m_out.reserve(kSlotSamples + 24000);
}

void WsprSlotBuffer::addSamples(const float* in24k, std::size_t count)
{
    const std::size_t N = m_taps.size();
    for (std::size_t i = 0; i < count; ++i) {
        // Push newest input into the circular history.
        m_hist[m_histPos] = in24k[i];
        m_histPos = (m_histPos + 1) % N;

        // Emit a filtered output for every 2nd input sample (24k -> 12k).
        m_phase ^= 1;
        if (m_phase != 0) continue;

        float acc = 0.0f;
        // Convolve: tap[0] multiplies the OLDEST sample. After the increment,
        // m_histPos points at the oldest entry.
        std::size_t idx = m_histPos;
        for (std::size_t t = 0; t < N; ++t) {
            acc += m_taps[t] * m_hist[idx];
            idx = (idx + 1) % N;
        }
        m_out.push_back(acc);
    }
}

std::vector<float> WsprSlotBuffer::takeSlot()
{
    std::vector<float> slot(kSlotSamples, 0.0f);
    const std::size_t n = std::min(m_out.size(), kSlotSamples);
    std::copy_n(m_out.begin(), n, slot.begin());
    m_out.clear();
    return slot;
}

void WsprSlotBuffer::reset()
{
    m_out.clear();
    std::fill(m_hist.begin(), m_hist.end(), 0.0f);
    m_histPos = 0;
    m_phase = 0;
}

} // namespace artemiswspr
