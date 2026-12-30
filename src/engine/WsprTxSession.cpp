#include "WsprTxSession.h"
#include "WsprToneGen.h"

#include <algorithm>
#include <utility>

namespace artemiswspr {

WsprTxSession::WsprTxSession(Port port, double sampleRateHz, double leadSec)
    : m_port(std::move(port)), m_rate(sampleRateHz), m_lead(leadSec)
{
}

WsprTxSession::~WsprTxSession() { unkey(); }

void WsprTxSession::unkey()
{
    if (!m_keyed) return;
    m_keyed = false;
    m_port.key(false);
}

void WsprTxSession::abort() { unkey(); }

bool WsprTxSession::start(std::vector<float> mono, double leadInSec, QString* why)
{
    auto deny = [&](const QString& r) { if (why) *why = r; return false; };
    if (m_keyed) return deny(QStringLiteral("already transmitting"));
    if (mono.empty()) return deny(QStringLiteral("no audio"));
    if (double(mono.size()) / m_rate + kDrainSec > kMaxKeyedSec)
        return deny(QStringLiteral("transmission is longer than a WSPR slot allows"));

    const double now = m_port.clock();
    if (now < 0.0 || now > kLatestStartSec)
        return deny(QStringLiteral("too late to start in this slot (%1 s in)")
                        .arg(now, 0, 'f', 1));

    m_mono = std::move(mono);
    m_keyed = true;              // before the call: a throw or early exit must still unkey
    m_keyedAt = now;
    m_port.key(true);

    // Keying builds the modulator and can take a moment, so read the clock again
    // and drop that much of the lead-in: the first symbol stays on time.
    const double after = m_port.clock();
    if (!m_keyed) return deny(QStringLiteral("the radio refused to key"));
    if (after > kLatestStartSec) {
        unkey();
        return deny(QStringLiteral("the radio took too long to key"));
    }
    m_pos = std::size_t(std::clamp(after, 0.0, leadInSec) * m_rate);
    m_epoch = after - double(m_pos) / m_rate;
    m_lastTick = after;
    tick(nullptr);
    return true;
}

WsprTxSession::Result WsprTxSession::tick(QString* why)
{
    if (!m_keyed) return Result::Failed;
    const double now = m_port.clock();

    if (now - m_keyedAt > kMaxKeyedSec) {
        unkey();
        if (why) *why = QStringLiteral("time limit reached");
        return Result::Failed;
    }
    // A long gap leaves too little to decode, so stop occupying the frequency.
    if (now - m_lastTick > kMaxStallSec && m_pos < m_mono.size()) {
        unkey();
        if (why) *why = QStringLiteral("the computer stalled and the audio was interrupted");
        return Result::Failed;
    }
    m_lastTick = now;

    // After a short stall the radio's queue has run dry. Skip what should already
    // have gone out, so the rest stays in step with the slot.
    const double onAir = std::max(0.0, (now - m_epoch) * m_rate);
    m_pos = std::min(m_mono.size(), std::max(m_pos, std::size_t(onAir)));

    const double due = std::max(0.0, (now - m_epoch + m_lead) * m_rate);
    const std::size_t end = std::min(m_mono.size(), std::size_t(due));
    if (end > m_pos) {
        const std::vector<float> chunk(m_mono.begin() + std::ptrdiff_t(m_pos),
                                       m_mono.begin() + std::ptrdiff_t(end));
        m_pos = end;
        m_port.audio(WsprToneGen::toInt16Stereo(chunk));
        if (m_port.monitor) m_port.monitor(chunk.data(), chunk.size());
        if (!m_keyed) return Result::Failed;     // aborted from inside the call
    }

    if (m_pos >= m_mono.size()
        && now >= m_epoch + double(m_mono.size()) / m_rate + kDrainSec) {
        unkey();
        return Result::Finished;
    }
    return Result::Running;
}

} // namespace artemiswspr
