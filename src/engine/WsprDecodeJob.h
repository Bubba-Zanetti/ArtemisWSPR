#pragma once
#include <QObject>
#include <QString>
#include <QList>
#include <QDateTime>
#include <vector>

class QProcess;

namespace artemiswspr {

// One slot's decode: write the 12 kHz/16-bit WAV, run the wsprd executable over
// it, parse the spots from its stdout. Asynchronous (QProcess); self-deletes
// after emitting finished() or failed().
class WsprDecodeJob : public QObject {
    Q_OBJECT
public:
    struct Spot {
        QDateTime slotUtc;   // slot start (even UTC minute)
        QString   hhmm;      // "HHMM" as wsprd reported it
        int       snr = 0;   // dB
        double    dt = 0;    // s
        double    freqMHz = 0;
        int       drift = 0; // Hz/min
        QString   message;   // "CALL GRID DBM" (or hashed/compound forms)
        QString   band;      // "40m"; filled in by the engine
    };

    WsprDecodeJob(QString wsprdExe, QString workDir, QObject* parent = nullptr);

    // Keep the slot WAV after decoding instead of deleting it (debugging).
    void setKeepWav(bool keep) { m_keepWav = keep; }

    // Writes the slot WAV and starts wsprd. dialHz is the USB dial (so reported
    // spot frequencies are absolute). Takes ownership of its own QProcess.
    void start(const std::vector<float>& samples12k,
               const QDateTime& slotStartUtc, double dialHz, bool deep);

signals:
    void finished(const QList<artemiswspr::WsprDecodeJob::Spot>& spots);
    void failed(const QString& reason);

private:
    bool writeWav(const QString& path, const std::vector<float>& samples);
    QList<Spot> parseStdout(const QString& out, const QDateTime& slotUtc) const;

    QString   m_wsprdExe;
    QString   m_workDir;
    QString   m_wavPath;
    QDateTime m_slotUtc;
    QProcess* m_proc = nullptr;
    bool      m_keepWav = false;
    qint64    m_startedMs = 0;
};

} // namespace artemiswspr

Q_DECLARE_METATYPE(artemiswspr::WsprDecodeJob::Spot)
