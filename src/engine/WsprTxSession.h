#pragma once
#include <QByteArray>
#include <QString>
#include <cstddef>
#include <functional>
#include <vector>

namespace artemiswspr {

// One keyed WSPR transmission: key, feed the audio in real time, unkey.
//
// The radio backends hold only a fraction of a second of transmit audio (the
// SunSDR queue is 128 packets of 5.12 ms, about 650 ms) and discard anything
// submitted before they are keyed, so a 111 s burst cannot be handed over in one
// call. This class meters it out against a clock, keeping `leadSec` queued. The
// Hermes-Lite 2 queue holds only 250 ms, so it needs a shorter lead.
//
// It owns no radio and no timer. Everything it touches comes in through Port, so
// a test can drive it with a simulated clock and a simulated radio queue. The
// guarantee it exists to keep: once key(true) has been called, key(false) is
// called on every path out -- finished, aborted, stalled, over time, destroyed.
class WsprTxSession {
public:
    struct Port {
        std::function<double()> clock;                  // seconds since the slot began, monotonic
        std::function<void(bool)> key;
        std::function<void(const QByteArray&)> audio;   // int16 interleaved stereo
        std::function<void(const float*, std::size_t)> monitor;  // optional: same samples, mono
    };
    enum class Result { Running, Finished, Failed };

    static constexpr double kLatestStartSec = 1.5;   // WSPR nominal start is 1.0
    static constexpr double kLeadSec        = 0.30;  // audio kept queued ahead of the air
    static constexpr double kMaxStallSec    = 1.0;   // a longer gap is not worth finishing
    static constexpr double kDrainSec       = 0.35;  // DSP latency allowance before unkey
    static constexpr double kMaxKeyedSec    = 115.0; // hard limit, whatever else happens

    WsprTxSession(Port port, double sampleRateHz, double leadSec = kLeadSec);
    ~WsprTxSession();
    WsprTxSession(const WsprTxSession&) = delete;
    WsprTxSession& operator=(const WsprTxSession&) = delete;

    // `mono` begins at the slot boundary and includes the lead-in silence;
    // `leadInSec` says how much of it may be skipped if we key a little late.
    bool start(std::vector<float> mono, double leadInSec, QString* why);
    Result tick(QString* why);
    void abort();
    bool active() const { return m_keyed; }

private:
    void unkey();

    Port m_port;
    double m_rate;
    double m_lead;
    std::vector<float> m_mono;
    std::size_t m_pos = 0;
    double m_epoch = 0;      // clock time at which sample 0 goes on air
    double m_keyedAt = 0;
    double m_lastTick = 0;
    bool m_keyed = false;
};

} // namespace artemiswspr
