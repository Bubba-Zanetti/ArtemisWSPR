#include "WsprRxEngine.h"
#include "DebugLog.h"
#include "WsprBands.h"
#include "WsprnetUploader.h"
#include "WsprTxEngine.h"
#include "WsprTxScheduler.h"
#include "WsprTxSession.h"

#include "core/backends/sunsdr/SunSdrBackend.h"
#include "core/backends/hl2/Hl2Backend.h"
#include "core/backends/anan/AnanBackend.h"
#include "core/backends/IRadioBackend.h"

#include <QTimer>
#include <QDir>
#include <QRandomGenerator>
#include <algorithm>

#include <fftw3.h>
#include <cmath>

namespace artemiswspr {

using AetherSDR::IRadioBackend;
using AetherSDR::RadioConnectRequest;

namespace {
// 24 kHz slice audio. A 16384-point FFT gives 1.46 Hz bins (the WSPR tone
// spacing), plenty for a waterfall. The width leaves room to drag the passband edges.
constexpr std::size_t kFftSize = 16384;
constexpr double      kSpecRateHz = 24000.0;
constexpr int         kSpecIntervalMs = 400;
constexpr double      kSpecLoHz = 1200.0;
constexpr double      kSpecHiHz = 1800.0;

constexpr double kHl2LeadSec = 0.15;       // its transmit queue holds only 250 ms
constexpr double kAnanLeadSec = 0.06;      // the ANAN backend's holds 80 ms and drops what doesn't fit
constexpr double kMaxSwr = 3.0;            // stop a transmission above this (radios that report it)
constexpr double kAudioTimeoutSec = 0.65;
} // namespace

WsprRxEngine::WsprRxEngine(WsprConfig cfg, QObject* parent)
    : QObject(parent), m_cfg(std::move(cfg))
{
    if (m_cfg.workDir.isEmpty())
        m_cfg.workDir = QDir::currentPath();
    QDir().mkpath(m_cfg.workDir);

    m_uploader = new WsprnetUploader(this);
    m_uploader->setReporter(m_cfg.reporterCall, m_cfg.reporterGrid);
    m_uploader->setEnabled(m_cfg.uploadToWsprnet);
    connect(m_uploader, &WsprnetUploader::uploaded, this, [this](int n) {
        emit logLine(QStringLiteral("  wsprnet: %1 spot(s) uploaded").arg(n));
    });
    connect(m_uploader, &WsprnetUploader::uploadError, this, [this](const QString& e) {
        emit logLine(QStringLiteral("  wsprnet: upload problem: %1").arg(e));
    });

    m_band = m_cfg.bands.value(0);
    if (wsprDialForBand(m_band) <= 0) m_band = QStringLiteral("20m");
    if (m_cfg.bandHop) m_hop = m_cfg.hopBands.isEmpty() ? m_cfg.bands : m_cfg.hopBands;

    initSpectrum();
}

WsprRxEngine::~WsprRxEngine()
{
    if (m_tx) m_tx->abort();     // while the backend still exists
    m_tx.reset();
    if (m_fftPlan) fftw_destroy_plan(static_cast<fftw_plan>(m_fftPlan));
    if (m_fftIn)   fftw_free(m_fftIn);
    if (m_fftOut)  fftw_free(m_fftOut);
}

double WsprRxEngine::currentDialHz() const { return wsprDialForBand(m_band); }

// A radio whose clock runs slow (ppm below 0) has to be told a higher frequency.
double WsprRxEngine::radioDialHz() const { return currentDialHz() * (1.0 - m_cfg.freqCorrectionPpm * 1e-6); }

void WsprRxEngine::setFrequencyCorrection(double ppm)
{
    if (ppm == m_cfg.freqCorrectionPpm) return;
    disarmTx(QStringLiteral("frequency correction changed"));      // Settings is locked while it is on anyway
    m_cfg.freqCorrectionPpm = ppm;
    const double shift = radioDialHz() - currentDialHz();
    emit logLine(QStringLiteral("Frequency correction %1 ppm: the radio is now tuned %2 Hz %3 on %4, for receive and transmit.")
        .arg(ppm, 0, 'f', 3).arg(std::abs(shift), 0, 'f', 1)
        .arg(shift < 0 ? QStringLiteral("lower") : QStringLiteral("higher"), m_band));
    if (!m_connected || !m_backend) return;
    tuneRadio();
    resetSpectrum();
    m_slot.reset();
    m_currentSlotIndex = -1;
    m_slotPartial = true;
}

QString WsprRxEngine::band() const { return m_band; }

QString WsprRxEngine::radioDisplayName() const
{
    if (m_cfg.radio.compare(QStringLiteral("hl2"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("Hermes-Lite 2");
    if (const WsprAnanModel* m = wsprAnanModel(m_cfg.radio))
        return QString::fromLatin1(m->name);
    return QStringLiteral("SunSDR2 DX");
}

void WsprRxEngine::start()
{
    // No QObject parent on the backend: the unique_ptr is the sole owner.
    IRadioBackend* backend = nullptr;
    const bool useHl2 = wsprIsHl2(m_cfg.radio);

    if (wsprIsAnan(m_cfg.radio)) {
        // Its DSP setup takes place inside connectRadio(), so it reports no progress.
        backend = new AetherSDR::anan::AnanBackend();
    } else if (useHl2) {
        auto* hl2 = new AetherSDR::hl2::Hl2Backend();
        backend = hl2;
        connect(hl2, &AetherSDR::hl2::Hl2Backend::dspSetupProgress, this,
                &WsprRxEngine::dspProgress);
    } else {
        auto* sun = new AetherSDR::sunsdr::SunSdrBackend();
        backend = sun;
        connect(sun, &AetherSDR::sunsdr::SunSdrBackend::dspSetupProgress, this,
                &WsprRxEngine::dspProgress);
    }
    m_backend.reset(backend);

    connect(backend, &IRadioBackend::connected, this, &WsprRxEngine::onConnected);
    connect(backend, &IRadioBackend::disconnected, this, &WsprRxEngine::onDisconnected);
    connect(backend, &IRadioBackend::connectionError, this, &WsprRxEngine::onConnectionError);
    connect(backend, &IRadioBackend::sliceAudioFrameReady, this, &WsprRxEngine::onSliceAudio);
    connect(backend, &IRadioBackend::meterUpdate, this, &WsprRxEngine::onMeter);
    connect(backend, &IRadioBackend::sliceChanged, this,
            [this](int slice, const AetherSDR::SliceDelta& d) {
        if (slice == 0 && d.frequency) m_radioHz = *d.frequency * 1e6;
    });

    m_txTimer = new QTimer(this);
    m_txTimer->setTimerType(Qt::PreciseTimer);
    m_txTimer->setInterval(20);
    connect(m_txTimer, &QTimer::timeout, this, &WsprRxEngine::onTxTick);

    m_slotTimer = new QTimer(this);
    m_slotTimer->setInterval(1000);
    connect(m_slotTimer, &QTimer::timeout, this,
            [this]{ checkSlotBoundary(QDateTime::currentDateTimeUtc()); });
    m_slotTimer->start();

    RadioConnectRequest req;
    req.host = m_cfg.radioHost;
    req.port = m_cfg.radioPort;
    req.serial = m_cfg.radioSerial;
    // Protocol 2 puts the radio's streams on the ports after its command port
    // (1024, then 1025 on). A port set here moves them all, as the tests need.
    if (wsprIsAnan(m_cfg.radio) && m_cfg.radioPort != 0)
        req.params.insert(QStringLiteral("anan.portBase"), int(m_cfg.radioPort) + 1);

    emit logLine(QStringLiteral("Connecting to %1 at %2 ...")
                     .arg(radioDisplayName(), m_cfg.radioHost));
    m_connectRetries = 0;
    m_connectAgain = [this, req] { if (m_backend && !m_connected) m_backend->connectRadio(req); };
    if (!m_retryTimer) {
        m_retryTimer = new QTimer(this);
        m_retryTimer->setSingleShot(true);
        m_retryTimer->setInterval(1500);            // let the backend finish stopping
        connect(m_retryTimer, &QTimer::timeout, this, [this] { if (m_connectAgain) m_connectAgain(); });
    }
    backend->connectRadio(req);
}

void WsprRxEngine::stop()
{
    disarmTx(QStringLiteral("disconnecting"));
    if (m_retryTimer) m_retryTimer->stop();
    m_connectAgain = nullptr;
    if (m_slotTimer) m_slotTimer->stop();
    if (m_backend) m_backend->disconnectRadio();
    m_connected = false;
    m_configured = false;
}

void WsprRxEngine::setBand(const QString& bandName)
{
    disarmTx(QStringLiteral("band changed"));
    m_hop.clear();
    tuneToBand(bandName);
    m_slot.reset();
    m_currentSlotIndex = -1;
    m_slotPartial = true;
}

void WsprRxEngine::setHopping(const QStringList& bands)
{
    disarmTx(QStringLiteral("band hopping changed"));
    m_hop = bands;
    emit logLine(bands.isEmpty()
        ? QStringLiteral("Band hopping off; staying on %1.").arg(m_band)
        : QStringLiteral("Band hopping over %1, starting with the next slot.")
              .arg(bands.join(QStringLiteral(", "))));
    emit bandChanged(m_band, receiving());
}

QString WsprRxEngine::receiving() const
{
    const QString s = QStringLiteral("%1 \u00b7 %2 MHz \u00b7 USB")
        .arg(m_band, QString::number(currentDialHz() / 1e6, 'f', 6));
    return m_hop.isEmpty() ? s : s + QStringLiteral(" \u00b7 hopping");
}

void WsprRxEngine::tuneToBand(const QString& bandName)
{
    if (wsprDialForBand(bandName) <= 0) return;
    m_band = bandName;
    emit logLine(QStringLiteral("Band -> %1 (dial %2 MHz)")
                     .arg(m_band, QString::number(currentDialHz() / 1e6, 'f', 6)));
    if (m_connected && m_backend) {
        tuneRadio();
        resetSpectrum();
    }
    emit bandChanged(m_band, receiving());
}

void WsprRxEngine::tuneRadio()
{
    m_radioHz = 0;
    m_backend->setSliceFrequency(0, radioDialHz());
    if (DebugLog::on())
        DebugLog::write(QStringLiteral("tune"), QStringLiteral(
            "%1: dial %2 Hz, correction %3 ppm = %4 Hz, radio told %5 Hz, radio confirmed %6 Hz")
            .arg(m_band).arg(currentDialHz(), 0, 'f', 1).arg(m_cfg.freqCorrectionPpm, 0, 'f', 3)
            .arg(radioDialHz() - currentDialHz(), 0, 'f', 1).arg(radioDialHz(), 0, 'f', 1).arg(m_radioHz, 0, 'f', 1));
    if (!radioOnFrequency())
        emit logLine(QStringLiteral("The radio has not confirmed %1 yet; it will not transmit until it does.")
                         .arg(m_band));
}

bool WsprRxEngine::radioOnFrequency() const
{
    return std::abs(m_radioHz - radioDialHz()) < 2.0;
}

void WsprRxEngine::hopIfDue(qint64 slotIndex)
{
    const QString next = wsprHopBand(slotIndex, m_hop);
    if (!next.isEmpty() && next != m_band) tuneToBand(next);
}

void WsprRxEngine::setUploadEnabled(bool on)
{
    m_cfg.uploadToWsprnet = on;
    if (m_uploader) m_uploader->setEnabled(on);
    emit logLine(on ? QStringLiteral("wsprnet upload: ON")
                    : QStringLiteral("wsprnet upload: off"));
}

void WsprRxEngine::setStation(const QString& call, const QString& grid)
{
    m_cfg.reporterCall = call;
    m_cfg.reporterGrid = grid;
    if (m_uploader) m_uploader->setReporter(call, grid);
}

void WsprRxEngine::onConnected()
{
    m_connected = true;
    m_connectRetries = 0;
    configureSlice();
    const QString detail = receiving();
    emit connectionChanged(true, detail);
    emit logLine(QStringLiteral("Connected to %1. Receiving WSPR on %2.")
                     .arg(radioDisplayName(), detail));
}

void WsprRxEngine::configureSlice()
{
    if (!m_backend) return;
    const int slice = 0;
    m_backend->setSliceMode(slice, QStringLiteral("USB"));
    m_backend->setSliceFilter(slice, m_cfg.audioLowHz, m_cfg.audioHighHz);
    m_backend->setSliceAgc(slice, m_cfg.agcMode, m_cfg.agcThresholdDb);
    tuneRadio();
    m_configured = true;
    m_slot.reset();
    m_currentSlotIndex = -1;
    m_slotPartial = true;
}

// Receive only: the transmit filter is separate.
void WsprRxEngine::setPassband(int lowHz, int highHz)
{
    if (lowHz >= highHz || (lowHz == m_cfg.audioLowHz && highHz == m_cfg.audioHighHz)) return;
    m_cfg.audioLowHz = lowHz;
    m_cfg.audioHighHz = highHz;
    if (m_backend && m_configured) m_backend->setSliceFilter(0, lowHz, highHz);
    emit logLine(QStringLiteral("Passband %1 to %2 Hz.%3").arg(lowHz).arg(highHz)
        .arg(lowHz > 1400 || highHz < 1600
             ? QStringLiteral(" This cuts off part of the WSPR window, 1400 to 1600 Hz.") : QString()));
}

void WsprRxEngine::onDisconnected()
{
    disarmTx(QStringLiteral("radio disconnected"));
    m_connected = false;
    emit connectionChanged(false, QStringLiteral("disconnected"));
    emit logLine(QStringLiteral("Radio disconnected."));
    emit stopped();
}

void WsprRxEngine::onConnectionError(const QString& reason)
{
    // The backend reports a failed key-up here too. This can arrive from inside
    // key(true), so only unkey now; onTxTick()/beginTx() clean up afterwards.
    if (m_tx || m_txStarting) {
        m_txFault = reason;
        if (m_tx) m_tx->abort();
        return;
    }
    // A Hermes-Lite 2 that has not started streaming within the backend's 2 s is
    // often still busy from the last program that used it; asking again usually
    // works, which is what the operator had to do by hand.
    if (wsprIsHl2(m_cfg.radio) && !m_connected && m_connectAgain && m_retryTimer
        && reason.contains(QLatin1String("no IQ stream")) && m_connectRetries < kHl2ConnectRetries) {
        ++m_connectRetries;
        emit logLine(QStringLiteral("The Hermes-Lite 2 did not start sending within 2 seconds. "
                                    "Trying again (%1 of %2) ...").arg(m_connectRetries).arg(kHl2ConnectRetries));
        m_retryTimer->start();
        return;
    }
    disarmTx(QStringLiteral("radio error"));
    m_connected = false;
    emit connectionChanged(false, QStringLiteral("error: %1").arg(reason));
    emit logLine(QStringLiteral("Connection error: %1").arg(reason));
    emit stopped();
}

void WsprRxEngine::onSliceAudio(int sliceId, const QByteArray& pcm)
{
    if (!m_configured || sliceId != 0 || m_tx) return;

    const int frames = pcm.size() / int(2 * sizeof(float));
    if (frames <= 0) return;
    const float* f = reinterpret_cast<const float*>(pcm.constData());
    m_mono.resize(std::size_t(frames));
    for (int i = 0; i < frames; ++i)
        m_mono[std::size_t(i)] = f[2 * i];

    feedSpectrum(m_mono.data(), m_mono.size());

    const QDateTime now = QDateTime::currentDateTimeUtc();
    checkSlotBoundary(now);
    m_slot.addSamples(m_mono.data(), m_mono.size());
}

qint64 WsprRxEngine::slotIndexFor(const QDateTime& utc)
{
    return utc.toSecsSinceEpoch() / 120;
}

void WsprRxEngine::checkSlotBoundary(const QDateTime& nowUtc)
{
    const qint64 idx = slotIndexFor(nowUtc);
    if (m_currentSlotIndex < 0) {
        m_currentSlotIndex = idx;
        m_slotPartial = true;
        m_slot.reset();
        return;
    }
    if (idx == m_currentSlotIndex) return;

    if (!m_slotPartial)
        flushSlot(m_currentSlotIndex);
    m_slot.reset();
    m_currentSlotIndex = idx;
    m_slotPartial = false;

    if (!m_tx) hopIfDue(idx);

    if (m_txArmed && !m_tx) {
        const bool here = m_txBands.contains(m_band);     // keep "TX next" for a band we may use
        if (here && (m_txNext || wsprAutoTransmit(idx, m_txFraction, m_lastTxSlot,
                                                  quint32(qHash(m_cfg.reporterCall))))) {
            m_txNext = false;
            if (beginTx(idx)) m_slotPartial = true;   // nothing to decode from this slot
        }
    }
}

// ---- transmit ----

void WsprRxEngine::publishTxState()
{
    const int s = m_tx ? (m_tuning ? TxTuning : TxOnAir) : !m_txArmed ? TxOff : m_txNext ? TxQueued : TxArmed;
    emit txStateChanged(s, m_txToneHz + kTxCentreOffsetHz);
}

void WsprRxEngine::armTx(double watts, int fractionPercent, double txHz, const QStringList& bands)
{
    auto refuse = [this](const QString& why) {
        emit logLine(QStringLiteral("Transmit not enabled: %1").arg(why));
        m_txArmed = false;
        publishTxState();
    };
    if (m_tx) return;
    if (!m_connected || !m_backend) return refuse(QStringLiteral("no radio connected"));
    if (!m_backend->capabilities().canTransmit)
        return refuse(QStringLiteral("this radio connection is receive-only"));
    if (bands.isEmpty()) return refuse(QStringLiteral("no band to transmit on"));
    for (const QString& b : bands)
        if (!wsprTxAllowed(b)) return refuse(QStringLiteral("%1 is receive-only in this app").arg(b));
    if (m_hop.isEmpty() && !bands.contains(m_band))
        return refuse(QStringLiteral("the radio is on %1").arg(m_band));
    const int dbm = wsprDbmForWatts(m_cfg.radio, watts);
    if (dbm < 0) return refuse(QStringLiteral("unsupported power level"));

    m_txWatts = watts;
    applyPowerSetting();
    m_cfg.txReportDbm = dbm;
    const bool picked = txHz <= 0;
    if (picked) txHz = 1420.0 + QRandomGenerator::global()->bounded(161);
    if (txHz < 1403.0 || txHz > 1597.0)                      // the whole signal stays in the window
        return refuse(QStringLiteral("the transmit frequency must be 1403 to 1597 Hz"));
    m_txToneHz = txHz - kTxCentreOffsetHz;
    const WsprTxEngine tx(m_cfg);
    const QStringList messages = tx.messages();
    for (int i = 0; i < messages.size(); ++i) {
        const WsprTxEngine::Plan plan = tx.planSlot(currentDialHz(), m_txToneHz, i);
        if (!plan.valid) return refuse(plan.error);
    }
    m_txBands = bands;
    m_txCount = 0;

    m_txFraction = std::clamp(fractionPercent, 0, 50);
    m_txArmed = true;
    m_txNext = false;
    emit logLine(QStringLiteral("Transmit ENABLED: \"%1\", %2 W, %3 Hz above the dial%4 on %5, %6")
        .arg(messages.join(QStringLiteral("\" then \""))).arg(watts).arg(txHz, 0, 'f', 0)
        .arg(picked ? QStringLiteral(" (picked at random)") : QString())
        .arg(bands.join(QStringLiteral(", ")),
             m_txFraction ? QStringLiteral("automatic in about %1% of slots").arg(m_txFraction)
                          : QStringLiteral("only when you press TX next cycle")));
    publishTxState();
}

void WsprRxEngine::setPowerCalibration(bool on, const WsprPowerCalMap& learned)
{
    m_cfg.powerCalibrate = on;
    m_cfg.powerCal = learned;
}

void WsprRxEngine::applyPowerSetting()
{
    const WsprTxLevel level = wsprCalibratedLevel(m_cfg.radio, m_band, m_txWatts,
                                                  m_cfg.powerCalibrate ? m_cfg.powerCal : WsprPowerCalMap{});
    m_cfg.txPowerPercent = level.percent;
    m_cfg.txAmplitude = level.amplitude;
}

// Call before endTx(). Needs about 3 s of readings, and a fair match: into a high SWR
// the forward reading does not say much.
bool WsprRxEngine::learnPower()
{
    if (!m_cfg.powerCalibrate || m_fwdCount < 10 || m_txClock.elapsed() < 5000 || m_swrMax > 2.0) return false;
    const WsprPowerResult r = wsprLearnPower(m_cfg.radio, m_band, m_txWatts, m_fwdSum / m_fwdCount, m_cfg.powerCal);
    if (r == WsprPowerResult::Changed) {
        emit powerLearned(m_cfg.powerCal);
        emit logLine(QStringLiteral("    Power calibration for %1 W on %2 adjusted. It takes effect next time.")
                         .arg(m_txWatts).arg(m_band));
        return true;
    }
    if (r == WsprPowerResult::AtLimit) {
        emit logLine(QStringLiteral("    Power calibration for %1 W on %2 has reached its limit.")
                         .arg(m_txWatts).arg(m_band));
        return true;
    }
    return false;
}

void WsprRxEngine::disarmTx(const QString& reason)
{
    const bool was = m_txArmed || m_tx;
    m_txArmed = false;
    m_txNext = false;
    if (m_tx) {
        m_tx->abort();
        endTx();
    }
    if (was) {
        emit logLine(QStringLiteral("Transmit off: %1.").arg(reason));
        publishTxState();
    }
}

void WsprRxEngine::requestTxNext(bool on)
{
    m_txNext = on && m_txArmed;
    if (!m_tx) publishTxState();
}

// Shared by WSPR transmissions and tuning. Only here is the radio keyed, and only
// while armed.
bool WsprRxEngine::startSession(std::vector<float> mono, double sampleRateHz, double leadInSec,
                                int filterLowHz, int filterHighHz, QString* why)
{
    if (!m_txArmed || !m_backend || !m_txBands.contains(m_band)) {
        *why = QStringLiteral("transmit is not enabled on %1").arg(m_band);
        return false;
    }
    if (!radioOnFrequency()) {
        *why = QStringLiteral("the radio has not confirmed it is on %1").arg(m_band);
        return false;
    }
    m_txFault.clear();
    m_audioOwedSince = -1;
    m_swr = m_swrMax = 0;
    m_swrHighSince = -1;
    m_fwdSum = m_fwdMax = 0;
    m_fwdCount = 0;
    m_fwdHighSince = -1;
    resetSpectrum();

    IRadioBackend* radio = m_backend.get();
    radio->setTxSlice(0);
    radio->setTxFilter(filterLowHz, filterHighHz);
    radio->setSpeechProcessor(false, 0);
    radio->setExternalPaEnabled(false);
    radio->setTxPower(m_cfg.txPowerPercent);
    // The ANAN backend takes setTxPower as provisional and keys at the drive it is
    // given here; without it, it logs a warning and uses the same figure.
    if (wsprIsAnan(m_cfg.radio))
        radio->invokeExtension(QStringLiteral("anan"), QStringLiteral("txHardwareDrivePercent"), 0,
                               m_cfg.txPowerPercent);

    m_txClock.start();                     // monotonic: a clock correction can't disturb it
    WsprTxSession::Port port;
    port.clock = [this] { return m_txClockBase + double(m_txClock.nsecsElapsed()) * 1e-9; };
    port.key = [radio](bool on) {
        DebugLog::write(QStringLiteral("tx"), QStringLiteral("%1 at %2 s into the slot")
            .arg(on ? QStringLiteral("key down") : QStringLiteral("key up"))
            .arg(double(QDateTime::currentMSecsSinceEpoch() % 120000) / 1000.0, 0, 'f', 3));
        radio->setKeying(on);
    };
    if (DebugLog::on())
        DebugLog::write(QStringLiteral("tx"), QStringLiteral(
            "%1: dial %2 Hz + %3 Hz audio = %4 Hz on the air; radio told %5 Hz; %6 W asked, power setting %7 %, audio level %8")
            .arg(m_band).arg(currentDialHz(), 0, 'f', 1).arg(m_txToneHz + kTxCentreOffsetHz, 0, 'f', 1)
            .arg(currentDialHz() + m_txToneHz + kTxCentreOffsetHz, 0, 'f', 1).arg(radioDialHz(), 0, 'f', 1)
            .arg(m_txWatts).arg(m_cfg.txPowerPercent).arg(m_cfg.txAmplitude, 0, 'f', 3));
    // On the HL2 the level of the audio sets the power, so tell the backend not to
    // raise it (its "client leveled" flag).
    const bool hl2 = wsprIsHl2(m_cfg.radio);
    port.audio = [this, radio, hl2, rate = int(sampleRateHz)](const QByteArray& pcm) {
        if (m_audioOwedSince < 0)           // onMeter() clears it as the audio is consumed
            m_audioOwedSince = double(m_txClock.elapsed()) / 1000.0;
        radio->submitTxAudio(pcm, rate, hl2);
    };
    port.monitor = [this](const float* audio, std::size_t n) { feedSpectrum(audio, n); };

    m_tx = std::make_unique<WsprTxSession>(std::move(port), sampleRateHz,
                                           hl2 ? kHl2LeadSec
                                               : wsprIsAnan(m_cfg.radio) ? kAnanLeadSec
                                                                          : WsprTxSession::kLeadSec);
    m_txStarting = true;
    const bool ok = m_tx->start(std::move(mono), leadInSec, why) && m_txFault.isEmpty();
    m_txStarting = false;
    if (ok) {
        m_txTimer->start();
        return true;
    }
    m_tx->abort();
    endTx();
    if (!m_txFault.isEmpty()) *why = m_txFault;
    return false;
}

bool WsprRxEngine::beginTx(qint64 slotIndex)
{
    applyPowerSetting();
    const WsprTxEngine::Plan plan = WsprTxEngine(m_cfg).planSlot(currentDialHz(), m_txToneHz, m_txCount);
    QString why = plan.error;
    m_tuning = false;
    m_txClockBase = double(QDateTime::currentMSecsSinceEpoch() - slotIndex * 120000) / 1000.0;
    if (!plan.valid || !startSession(plan.mono, plan.sampleRateHz, m_cfg.txLeadInMs / 1000.0,
                                     plan.filterLowHz, plan.filterHighHz, &why)) {
        m_txArmed = false;
        emit logLine(QStringLiteral("Transmit failed and is now off: %1").arg(why));
        publishTxState();
        return false;
    }
    ++m_txCount;
    m_lastTxSlot = slotIndex;
    emit logLine(QStringLiteral(">>> TRANSMITTING \"%1\" at %2 W on %3 MHz")
        .arg(plan.message).arg(m_txWatts)
        .arg(txMHz()));
    publishTxState();
    return true;
}

void WsprRxEngine::tuneTx(bool on)
{
    if (!on) {
        if (!m_tx || !m_tuning) return;
        m_tx->abort();
        const QString power = txPowerSummary();
        endTx();
        emit logLine(QStringLiteral("<<< Tuning stopped; %1.").arg(power));
        learnPower();
        publishTxState();
        return;
    }
    if (m_tx || !m_txArmed) { publishTxState(); return; }
    const double inSlot = double(QDateTime::currentMSecsSinceEpoch() % 120000) / 1000.0;
    QString why;
    if (inSlot > 120.0 - kTuneSec - 3.0) {
        why = QStringLiteral("the next cycle is about to start");
    } else {
        constexpr double rate = 24000.0;
        m_tuning = true;
        m_txClockBase = 0;
        applyPowerSetting();
        if (startSession(WsprTxEngine::tuneTone(m_txToneHz + kTxCentreOffsetHz, kTuneSec, rate, m_cfg.txAmplitude),
                         rate, 0.0, 100, 3000, &why)) {
            m_slotPartial = true;          // receiving stopped, so this slot can't be decoded
            emit logLine(QStringLiteral(">>> TUNING: steady tone, %1 W, %2 s on %3 MHz")
                             .arg(m_txWatts).arg(int(kTuneSec)).arg(txMHz()));
        } else {
            m_tuning = false;
            m_txArmed = false;
        }
    }
    if (!why.isEmpty()) emit logLine(QStringLiteral("Tuning not started: %1.").arg(why));
    publishTxState();
}

// The middle of our signal.
QString WsprRxEngine::txMHz() const
{
    return QString::number((currentDialHz() + m_txToneHz + kTxCentreOffsetHz) / 1e6, 'f', 6);
}

QString WsprRxEngine::txPowerSummary() const
{
    QString power = m_fwdCount
        ? QStringLiteral("radio reported %1 W average, %2 W peak")
              .arg(m_fwdSum / m_fwdCount, 0, 'g', 2).arg(m_fwdMax, 0, 'g', 2)
        : QStringLiteral("the radio reported no power reading");
    power += QStringLiteral(" on %1 MHz").arg(txMHz());
    if (m_swrMax > 0) power += QStringLiteral(", SWR %1").arg(m_tuning ? m_swr : m_swrMax, 0, 'f', 1);
    if (m_paTempC > 0) power += QStringLiteral(", %1 \u00b0C").arg(m_paTempC, 0, 'f', 0);
    return power;
}

void WsprRxEngine::endTx()
{
    if (m_txTimer) m_txTimer->stop();
    m_tx.reset();
    m_tuning = false;
    resetSpectrum();
}

void WsprRxEngine::onTxTick()
{
    if (!m_tx) { m_txTimer->stop(); return; }
    QString why;
    WsprTxSession::Result r = m_tx->tick(&why);
    const double now = m_txClock.elapsed() / 1000.0;
    // The last part-block of a transmission is never consumed, but it ends sooner than this.
    if (r == WsprTxSession::Result::Running && m_audioOwedSince >= 0
        && now - m_audioOwedSince > WsprTxSession::kDrainSec + kAudioTimeoutSec) {
        why = QStringLiteral("the radio stopped accepting audio");
        r = WsprTxSession::Result::Failed;
    }
    // A drive or calibration fault should not be left running for two minutes.
    if (r == WsprTxSession::Result::Running && m_fwdHighSince >= 0
        && now - m_fwdHighSince > 1.0) {
        why = QStringLiteral("the radio reports far more power than you set (%1 W)")
                  .arg(m_fwdMax, 0, 'f', 1);
        r = WsprTxSession::Result::Failed;
    }
    // Not while tuning: a high SWR is what the operator is tuning out.
    if (r == WsprTxSession::Result::Running && !m_tuning && m_swrHighSince >= 0
        && now - m_swrHighSince > 3.0) {
        why = QStringLiteral("SWR is %1, above the limit of %2. Check the antenna")
                  .arg(m_swr, 0, 'f', 1).arg(kMaxSwr, 0, 'f', 0);
        r = WsprTxSession::Result::Failed;
    }
    if (r == WsprTxSession::Result::Running) return;

    m_tx->abort();
    if (!m_txFault.isEmpty()) why = m_txFault;
    const double average = m_fwdCount ? m_fwdSum / m_fwdCount : 0;
    const QString power = txPowerSummary();
    const QString what = m_tuning ? QStringLiteral("Tuning") : QStringLiteral("Transmission");
    endTx();
    if (r == WsprTxSession::Result::Finished) {
        emit logLine(QStringLiteral("<<< %1 finished; %2.").arg(what, power));
        if (!m_fwdCount || m_fwdMax < 0.1 * m_txWatts)
            emit logLine(QStringLiteral("    Little or no output was measured. Check the transmitter."));
        else if (learnPower()) {}
        else if (average > 1.6 * m_txWatts || average < m_txWatts / 1.6)
            emit logLine(QStringLiteral("    That is well away from the %1 W your message reports. "
                                        "Check it with a power meter.").arg(m_txWatts));
    } else {
        m_txArmed = false;
        m_txNext = false;
        emit logLine(QStringLiteral("<<< %1 STOPPED and transmit is now off: %2; %3.")
                         .arg(what, why, power));
    }
    publishTxState();
}

void WsprRxEngine::onMeter(const QString& meterId, double value)
{
    if (DebugLog::on()) {                  // once a second while transmitting, otherwise once a minute
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        qint64& last = m_meterLogged[meterId];
        if (now - last >= (m_tx ? 1000 : 60000)) {
            last = now;
            DebugLog::write(QStringLiteral("meter"), QStringLiteral("%1 = %2").arg(meterId).arg(value));
        }
    }
    if (meterId == QLatin1String("RAD:PATEMP")) { m_paTempC = value; return; }
    if (!m_tx && !m_txStarting) return;
    const double t = m_txClock.elapsed() / 1000.0;
    // Each backend reports the audio level as it consumes transmit audio.
    if (meterId == QLatin1String("TX:MIC") || meterId == QLatin1String("TX:MICPEAK")) {
        m_audioOwedSince = -1;
    } else if (meterId == QLatin1String("TX:SWR")) {
        m_swr = value;
        if (t < 2.0) return;
        m_swrMax = std::max(m_swrMax, value);
        if (value > kMaxSwr) { if (m_swrHighSince < 0) m_swrHighSince = t; }
        else m_swrHighSince = -1;
    } else if (meterId == QLatin1String("TX:FWDPWR")) {
        if (wsprIsHl2(m_cfg.radio)) value = std::pow(10.0, value / 10.0) / 1000.0;   // sent in dBm
        if (const WsprAnanModel* m = wsprAnanModel(m_cfg.radio)) value *= m->meterScale;
        emit txPowerWatts(value, m_swr);
        if (t < 2.0) return;                    // before the tones have settled
        m_fwdSum += value;
        ++m_fwdCount;
        m_fwdMax = std::max(m_fwdMax, value);
        if (value > 2.0 * m_txWatts + 3.0) { if (m_fwdHighSince < 0) m_fwdHighSince = t; }
        else m_fwdHighSince = -1;
    }
}

void WsprRxEngine::resetSpectrum()
{
    m_specPos = 0;
    m_specFilled = 0;
}

void WsprRxEngine::flushSlot(qint64 slotIndex)
{
    const std::size_t got = m_slot.bufferedOut();
    std::vector<float> samples = m_slot.takeSlot();
    const QDateTime slotUtc =
        QDateTime::fromSecsSinceEpoch(slotIndex * 120, Qt::UTC);
    if (DebugLog::on())
        DebugLog::write(QStringLiteral("slot"), QStringLiteral("%1 UTC on %2: %3 s of audio, closed %4 s after it ended")
            .arg(slotUtc.toString(QStringLiteral("HH:mm")), m_band).arg(double(got) / 12000.0, 0, 'f', 2)
            .arg(double(slotUtc.msecsTo(QDateTime::currentDateTimeUtc())) / 1000.0 - 120.0, 0, 'f', 2));

    auto* job = new WsprDecodeJob(m_cfg.wsprdExe, m_cfg.workDir, this);
    job->setKeepWav(m_cfg.keepSlotWav);
    connect(job, &WsprDecodeJob::finished, this,
            [this, band = m_band, dial = currentDialHz()](const QList<WsprDecodeJob::Spot>& spots) {
        onSpots(spots, band, dial);        // the radio may be on another band by now
    });
    connect(job, &WsprDecodeJob::failed, this, [this](const QString& r) {
        emit logLine(QStringLiteral("Decode error: %1").arg(r));
    });
    emit decodingSlot(slotUtc);
    emit logLine(QStringLiteral("Decoding %1 UTC on %2 ...")
                     .arg(slotUtc.toString(QStringLiteral("hh:mm")), m_band));
    job->start(samples, slotUtc, currentDialHz(), m_cfg.deepDecode);
}

void WsprRxEngine::onSpots(QList<WsprDecodeJob::Spot> spots, const QString& band, double dialHz)
{
    for (auto& s : spots) s.band = band;
    emit spotsReady(spots);
    emit logLine(spots.isEmpty() ? QStringLiteral("  no stations decoded")
                                 : QStringLiteral("  %1 station(s) decoded").arg(spots.size()));
    for (const auto& s : spots) {
        emit logLine(QStringLiteral("  %1  SNR %2 dB  DT %3  %4 MHz  drift %5  %6")
            .arg(s.slotUtc.toString(QStringLiteral("hh:mm")))
            .arg(s.snr, 3).arg(QString::number(s.dt, 'f', 1))
            .arg(QString::number(s.freqMHz, 'f', 6)).arg(s.drift).arg(s.message));
    }
    m_uploader->reportSlot(spots, {dialHz, m_txToneHz + kTxCentreOffsetHz,
                                   m_txArmed ? m_txFraction : 0, m_cfg.txReportDbm});
}

// ---- live spectrum ----

void WsprRxEngine::initSpectrum()
{
    m_specRing.assign(kFftSize, 0.0);
    m_specWindow.resize(kFftSize);
    for (std::size_t n = 0; n < kFftSize; ++n)
        m_specWindow[n] = 0.5 - 0.5 * std::cos(2.0 * M_PI * double(n) / double(kFftSize - 1));

    m_fftIn  = fftw_malloc(sizeof(double) * kFftSize);
    m_fftOut = fftw_malloc(sizeof(fftw_complex) * (kFftSize / 2 + 1));
    m_fftPlan = fftw_plan_dft_r2c_1d(int(kFftSize),
                                     static_cast<double*>(m_fftIn),
                                     static_cast<fftw_complex*>(m_fftOut),
                                     FFTW_ESTIMATE);
    m_specPos = 0;
    m_specFilled = 0;
    m_specClock.start();
}

void WsprRxEngine::feedSpectrum(const float* mono24k, std::size_t count)
{
    for (std::size_t i = 0; i < count; ++i) {
        m_specRing[m_specPos] = double(mono24k[i]);
        m_specPos = (m_specPos + 1) % kFftSize;
        if (m_specFilled < kFftSize) ++m_specFilled;
    }
    if (m_specFilled >= kFftSize && m_specClock.elapsed() >= kSpecIntervalMs)
        emitSpectrum();
}

void WsprRxEngine::emitSpectrum()
{
    if (!m_fftPlan) return;
    auto* in  = static_cast<double*>(m_fftIn);
    // Read the ring oldest-first and apply the window.
    for (std::size_t n = 0; n < kFftSize; ++n) {
        const std::size_t idx = (m_specPos + n) % kFftSize;
        in[n] = m_specRing[idx] * m_specWindow[n];
    }
    fftw_execute(static_cast<fftw_plan>(m_fftPlan));
    auto* out = static_cast<fftw_complex*>(m_fftOut);

    const double binHz = kSpecRateHz / double(kFftSize);
    const int lo = int(kSpecLoHz / binHz);
    const int hi = int(kSpecHiHz / binHz);
    QVector<float> mags;
    mags.reserve(hi - lo + 1);
    for (int k = lo; k <= hi; ++k) {
        const double re = out[k][0], im = out[k][1];
        const double p = re * re + im * im;
        mags.push_back(float(10.0 * std::log10(p + 1e-12)));
    }
    if (m_tx) emit txSpectrumReady(mags, lo * binHz, binHz);
    else      emit spectrumReady(mags, lo * binHz, binHz);
    m_specClock.restart();
}

} // namespace artemiswspr
