#include "WsprTxEngine.h"
#include "WsprEncoder.h"
#include "WsprMessage.h"
#include "WsprToneGen.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace artemiswspr {

WsprTxEngine::WsprTxEngine(WsprConfig cfg, QObject* parent)
    : QObject(parent), m_cfg(std::move(cfg))
{
}

QStringList WsprTxEngine::messages() const
{
    // The dBm must equal the real power; it is the operator's figure, not a reading.
    const QString call = m_cfg.reporterCall.trimmed().toUpper();
    const QString grid = m_cfg.reporterGrid.trimmed().toUpper();
    const QString dbm  = QString::number(m_cfg.txReportDbm);
    const bool compound = call.contains('/');
    QStringList out{compound ? QStringLiteral("%1 %2").arg(call, dbm)
                             : QStringLiteral("%1 %2 %3").arg(call, grid.left(4), dbm)};
    if (grid.size() == 6 && (compound || m_cfg.txSixCharGrid))
        out << QStringLiteral("<%1> %2 %3").arg(call, grid, dbm);
    return out;
}

std::vector<float> WsprTxEngine::tuneTone(double toneHz, double seconds, double sampleRateHz,
                                          double amplitude)
{
    constexpr double kPi = 3.14159265358979323846;
    std::vector<float> out(std::size_t(seconds * sampleRateHz));
    const double edge = 0.02 * sampleRateHz;
    for (std::size_t n = 0; n < out.size(); ++n) {
        const double fromEnd = std::min(double(n), double(out.size() - 1 - n));
        const double env = fromEnd >= edge ? 1.0 : 0.5 - 0.5 * std::cos(kPi * fromEnd / edge);
        out[n] = float(amplitude * env * std::sin(2.0 * kPi * std::fmod(toneHz * double(n) / sampleRateHz, 1.0)));
    }
    return out;
}

WsprTxEngine::Plan WsprTxEngine::planSlot(double dialHz, double baseToneHz, int sequence) const
{
    Plan plan;
    const QStringList all = messages();
    plan.message      = all.at(sequence % int(all.size()));
    plan.dialHz       = dialHz;
    plan.powerPercent = std::clamp(m_cfg.txPowerPercent, 0, 100);
    plan.filterLowHz  = 100;     // the backends' normal SSB transmit passband; the
    plan.filterHighHz = 3000;    // receive passband setting must not shape transmit
    plan.sampleRateHz = 24000.0; // backend TX-audio rate (HL2/SunSDR)

    if (m_cfg.reporterCall.trimmed().isEmpty() ||
        m_cfg.reporterGrid.trimmed().isEmpty()) {
        plan.error = QStringLiteral("call and grid are required to transmit");
        return plan;
    }

    if (!wsprCallValid(m_cfg.reporterCall)) {
        plan.error = QStringLiteral("%1 can't be sent as a WSPR call sign").arg(m_cfg.reporterCall.trimmed());
        return plan;
    }
    if (!wsprGridValid(m_cfg.reporterGrid)) {
        plan.error = QStringLiteral("%1 is not a grid square").arg(m_cfg.reporterGrid.trimmed());
        return plan;
    }

    std::array<uint8_t, WsprEncoder::kNumSymbols> symbols{};
    if (!WsprEncoder::encode(plan.message, symbols)) {
        plan.error = QStringLiteral("message \"%1\" is not a valid WSPR message")
                         .arg(plan.message);
        return plan;
    }

    WsprTxAudioParams p;
    p.sampleRateHz = plan.sampleRateHz;
    p.baseToneHz   = baseToneHz;
    p.amplitude    = std::clamp(m_cfg.txAmplitude, 0.0, 0.9);
    p.leadInSec    = m_cfg.txLeadInMs / 1000.0;
    p.totalSec     = 0.0;                    // burst only; the scheduler owns slot timing
    plan.mono      = WsprToneGen::synthMono(symbols, p);
    plan.txAudio   = WsprToneGen::toInt16Stereo(plan.mono);
    plan.durationSec = double(plan.mono.size()) / p.sampleRateHz;
    for (float v : plan.mono) plan.peak = std::max(plan.peak, std::abs(v));

    plan.sequence = QStringList{
        QStringLiteral("setTxSlice(0)"),
        QStringLiteral("setSliceMode(0, USB)"),
        QStringLiteral("setSliceFrequency(0, %1 Hz)").arg(dialHz, 0, 'f', 0),
        QStringLiteral("setTxFilter(%1, %2)").arg(plan.filterLowHz).arg(plan.filterHighHz),
        QStringLiteral("setTxPower(%1%)").arg(plan.powerPercent),
        QStringLiteral("setKeying(true)"),
        QStringLiteral("submitTxAudio(%1 bytes int16 stereo @ %2 Hz total, fed in real time)")
            .arg(plan.txAudio.size()).arg(plan.sampleRateHz, 0, 'f', 0),
        QStringLiteral("  ... %1 s burst ...").arg(plan.durationSec, 0, 'f', 1),
        QStringLiteral("setKeying(false)")
    };

    plan.valid = true;
    return plan;
}

} // namespace artemiswspr
