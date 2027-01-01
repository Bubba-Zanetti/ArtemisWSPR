#pragma once
#include <QHash>
#include <QObject>
#include <QString>
#include <QDateTime>
#include <QList>
#include <QVector>
#include <QElapsedTimer>
#include <functional>
#include <memory>
#include <vector>

#include "WsprConfig.h"
#include "WsprSlotBuffer.h"
#include "WsprDecodeJob.h"

class QTimer;

namespace AetherSDR { class IRadioBackend; }

namespace artemiswspr {

class WsprnetUploader;
class WsprTxSession;

// The live-RX engine. Owns a radio backend (SunSDR2 DX or Hermes-Lite 2), tunes
// slice 0 to a WSPR band in USB, taps its pre-mute demodulated audio, slices it
// into 2-minute UTC slots, decodes each slot with wsprd, and (optionally)
// uploads the spots to wsprnet.
//
// It is UI-agnostic: it reports everything through signals (log lines, spots,
// connection state, per-slot timing, and a periodic WSPR-window spectrum for a
// waterfall). The console front-end prints them; the GUI front-end renders them.
class WsprRxEngine : public QObject {
    Q_OBJECT
public:
    explicit WsprRxEngine(WsprConfig cfg, QObject* parent = nullptr);
    ~WsprRxEngine() override;

    // Instantiate the backend and begin connecting.
    void start();
    // Disconnect the radio and stop timers (safe to call if never started).
    void stop();

    // Runtime controls (safe before or after connect).
    void setBand(const QString& band);        // stay on this band (turns hopping off)
    void setHopping(const QStringList& bands); // a new band each slot; empty = stay put
    void setDeepDecode(bool on) { m_cfg.deepDecode = on; }   // from the next decode
    void setFrequencyCorrection(double ppm);  // at once; the slot in progress is not decoded
    void setPassband(int lowHz, int highHz);  // at once, and kept for the next connection
    void setUploadEnabled(bool on);           // toggle wsprnet upload
    void setStation(const QString& call, const QString& grid);

    // Transmit. Nothing keys the radio unless the operator has armed it with
    // armTx() in this session; any fault, disconnect or manual band change disarms.
    // While hopping it transmits only on the bands named when it was armed.
    enum TxState { TxOff = 0, TxArmed, TxQueued, TxOnAir, TxTuning };
    // fraction 0 = only when asked; txHz = middle of the signal above the dial, 0 = pick one.
    void armTx(double watts, int fractionPercent, double txHz, const QStringList& bands);
    void setPowerCalibration(bool on, const WsprPowerCalMap& learned);
    void tuneTx(bool on);                         // a steady tone, stops by itself
    void disarmTx(const QString& reason);         // also stops a transmission at once
    void requestTxNext(bool on);                  // transmit in the next slot

    bool    isConnected() const { return m_connected; }
    QString band() const;
    QString receiving() const;                // "40m · 7.038600 MHz · USB", and whether hopping
    double  dialHz() const { return currentDialHz(); }
    static constexpr double kTxCentreOffsetHz = 1.5 * 12000.0 / 8192.0;   // lowest tone to middle
    static constexpr double kTuneSec = 10.0;

signals:
    void stopped();                           // fatal error or disconnect
    void logLine(const QString& text);        // human-readable status line
    void connectionChanged(bool connected, const QString& detail);
    // After every band or hopping change. detail is the text for the status bar.
    void bandChanged(const QString& band, const QString& detail);
    void decodingSlot(const QDateTime& slotUtc);
    void spotsReady(const QList<artemiswspr::WsprDecodeJob::Spot>& spots);
    void dspProgress(const QString& stage, int done, int total);
    // WSPR-window power spectrum for the waterfall: magsDb[i] is the level at
    // startHz + i*binHz. Emitted a few times a second while connected.
    void spectrumReady(const QVector<float>& magsDb, double startHz, double binHz);
    // Same shape, but of the audio being sent to the transmitter.
    void txSpectrumReady(const QVector<float>& magsDb, double startHz, double binHz);
    void txStateChanged(int state, double txHz);     // TxState; middle of the signal, above the dial
    void powerLearned(const artemiswspr::WsprPowerCalMap& learned);
    void txPowerWatts(double watts, double swr);     // as the radio reports them; swr 0 = not known

private slots:
    void onConnected();
    void onDisconnected();
    void onConnectionError(const QString& reason);
    void onSliceAudio(int sliceId, const QByteArray& pcm);
    void onMeter(const QString& meterId, double value);
    void onTxTick();

private:
    void onSpots(QList<WsprDecodeJob::Spot> spots, const QString& band, double dialHz);
    void tuneToBand(const QString& band);
    void tuneRadio();                      // to the current band's dial frequency
    bool radioOnFrequency() const;         // has the radio confirmed it?
    void hopIfDue(qint64 slotIndex);
    bool beginTx(qint64 slotIndex);
    bool startSession(std::vector<float> mono, double sampleRateHz, double leadInSec,
                      int filterLowHz, int filterHighHz, QString* why);
    void endTx();
    QString txPowerSummary() const;
    QString txMHz() const;
    void applyPowerSetting();              // for the band we are on
    bool learnPower();                     // from the transmission just ended; true = said something
    void publishTxState();
    void resetSpectrum();
    QString radioDisplayName() const;
    void configureSlice();
    void checkSlotBoundary(const QDateTime& nowUtc);
    void flushSlot(qint64 slotIndex);
    static qint64 slotIndexFor(const QDateTime& utc);   // floor(epochSec/120)
    double currentDialHz() const;
    double radioDialHz() const;            // what the radio is told, to land on the dial frequency

    // --- live spectrum (waterfall) ---
    void initSpectrum();
    void feedSpectrum(const float* mono24k, std::size_t count);
    void emitSpectrum();

    WsprConfig m_cfg;
    std::unique_ptr<AetherSDR::IRadioBackend> m_backend;
    WsprnetUploader* m_uploader = nullptr;
    WsprSlotBuffer m_slot;
    std::vector<float> m_mono;          // scratch: de-interleaved left channel
    QTimer* m_slotTimer = nullptr;

    qint64 m_currentSlotIndex = -1;
    bool   m_slotPartial = true;
    QString m_band;                     // the band we are on now
    QStringList m_hop;                  // bands to hop over; empty = not hopping
    double m_radioHz = 0;                  // last frequency the radio backend confirmed
    bool   m_configured = false;
    bool   m_connected = false;
    // A Hermes-Lite 2 that is slow to start streaming is asked again, up to
    // kHl2ConnectRetries times, before the error is shown.
    static constexpr int kHl2ConnectRetries = 2;
    int    m_connectRetries = 0;
    std::function<void()> m_connectAgain;
    QTimer* m_retryTimer = nullptr;

    // --- transmit ---
    std::unique_ptr<WsprTxSession> m_tx;   // exists only around a transmission
    QTimer* m_txTimer = nullptr;
    QElapsedTimer m_txClock;
    double  m_txClockBase = 0;             // seconds into the slot when m_txClock started
    bool    m_txArmed = false;
    bool    m_txNext = false;
    bool    m_txStarting = false;
    double  m_txWatts = 1;
    int     m_txFraction = 0;
    double  m_txToneHz = 1500;             // lowest of the four tones
    QStringList m_txBands;                 // confirmed when armed
    int     m_txCount = 0;                 // transmissions made; picks the message
    qint64  m_lastTxSlot = -1;
    bool    m_tuning = false;              // m_tx is a tuning tone, not a WSPR transmission
    QString m_txFault;                     // set if the radio complains while transmitting
    double  m_audioOwedSince = -1;         // when we sent audio the radio has not yet taken
    double  m_swr = 0, m_swrMax = 0, m_swrHighSince = -1;   // HL2 only
    QHash<QString, qint64> m_meterLogged;  // debug log: when each was last written
    double  m_paTempC = 0;                 // HL2 only
    double  m_fwdSum = 0, m_fwdMax = 0, m_fwdHighSince = -1;
    int     m_fwdCount = 0;

    // Spectrum state (24 kHz input FFT over a rolling window).
    std::vector<double> m_specRing;     // last kFftSize input samples
    std::size_t m_specPos = 0;
    std::size_t m_specFilled = 0;
    std::vector<double> m_specWindow;   // Hann window
    void* m_fftIn = nullptr;            // double[kFftSize]
    void* m_fftOut = nullptr;           // fftw_complex[kFftSize/2+1]
    void* m_fftPlan = nullptr;          // fftw_plan
    QElapsedTimer m_specClock;
};

} // namespace artemiswspr
