#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <vector>

#include "WsprConfig.h"

namespace artemiswspr {

// Plans a WSPR transmit slot: composes the message, encodes it and synthesises
// the audio. It has no access to a radio and cannot key one. Keying lives in
// WsprRxEngine::beginTx(), behind the operator's arm switch, and is metered out
// by WsprTxSession.
class WsprTxEngine : public QObject {
    Q_OBJECT
public:
    explicit WsprTxEngine(WsprConfig cfg, QObject* parent = nullptr);

    // Everything one slot's transmission is made of. No radio involved.
    struct Plan {
        bool        valid = false;
        QString     error;
        QString     message;         // "CALL GRID DBM"
        double      dialHz = 0;       // USB dial
        int         powerPercent = 0;
        int         filterLowHz = 0;
        int         filterHighHz = 0;
        double      sampleRateHz = 0;
        double      durationSec = 0;  // keyed burst length
        float       peak = 0;         // mono peak, sanity check
        std::vector<float> mono;      // synthesised audio (mono)
        QByteArray  txAudio;          // int16 interleaved stereo for submitTxAudio
        QStringList sequence;         // human-readable backend verb sequence
    };

    // Compose the message from the config (call/grid/dBm) and build the slot for
    // `dialHz`. Pure: encodes + synthesises, touches no radio.
    // `sequence` counts transmissions and picks which of messages() is sent.
    Plan planSlot(double dialHz, double baseToneHz = 1500.0, int sequence = 0) const;

    // What this station sends, in turn. Usually one message. A call with a prefix or
    // suffix leaves no room for the grid, so the 6-character grid goes in a second
    // message, sent every other time (as WSJT-X does).
    QStringList messages() const;

    // A steady tone with soft edges, for adjusting an antenna tuner.
    static std::vector<float> tuneTone(double toneHz, double seconds, double sampleRateHz,
                                       double amplitude = 0.5);

private:
    WsprConfig m_cfg;
};

} // namespace artemiswspr
