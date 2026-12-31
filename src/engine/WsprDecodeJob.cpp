#include "WsprDecodeJob.h"
#include "DebugLog.h"

#include <QProcess>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDataStream>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace artemiswspr {

WsprDecodeJob::WsprDecodeJob(QString wsprdExe, QString workDir, QObject* parent)
    : QObject(parent)
{
    // Resolve to absolute paths up front. start() runs wsprd with its working
    // directory set to m_workDir and passes the slot WAV as an argument; if that
    // argument were relative it would be resolved a SECOND time against wsprd's
    // cwd (workDir/workDir/...), so wsprd would not find the file and report no
    // spots. Absolute paths make the job independent of the caller's cwd. (A
    // bare command name with no matching file is left alone for PATH lookup.)
    const QFileInfo exeInfo(wsprdExe);
    m_wsprdExe = exeInfo.exists() ? exeInfo.absoluteFilePath() : wsprdExe;
    m_workDir  = QDir(workDir).absolutePath();
}

static void putU32(QByteArray& b, quint32 v)
{
    b.append(char(v & 0xff)); b.append(char((v >> 8) & 0xff));
    b.append(char((v >> 16) & 0xff)); b.append(char((v >> 24) & 0xff));
}
static void putU16(QByteArray& b, quint16 v)
{
    b.append(char(v & 0xff)); b.append(char((v >> 8) & 0xff));
}

// With the receiver's AGC off, a quiet band is far below one step of a 16-bit file, and
// rounding would leave the decoder silence. One gain for the whole slot brings the typical
// (median) sample to 1000 steps. Going by the median, a click or a retuning thump
// can't hold the gain down; it just clips.
static float slotGain(const std::vector<float>& samples)
{
    std::vector<float> size;
    size.reserve(samples.size());
    for (float s : samples)
        if (s != 0.0f && std::isfinite(s)) size.push_back(std::fabs(s));   // skip padding
    if (size.empty()) return 1.0f;
    const auto mid = size.begin() + std::ptrdiff_t(size.size() / 2);
    std::nth_element(size.begin(), mid, size.end());
    return (1000.0f / 32767.0f) / std::max(*mid, 1e-20f);
}

// How loud the slot was, and what the 16-bit file did to it.
static QString describeAudio(const std::vector<float>& samples, float gain)
{
    const double n = double(std::max<std::size_t>(1, samples.size()));
    double peak = 0, sum = 0;
    std::size_t none = 0, lostRaw = 0, lost = 0, clipped = 0, bad = 0;
    for (const float s : samples) {
        if (!std::isfinite(s)) { ++bad; continue; }
        const double a = std::fabs(double(s));
        peak = std::max(peak, a);
        sum += a * a;
        if (a == 0) { ++none; continue; }
        if (a * 32767 < 0.5) ++lostRaw;
        if (a * gain * 32767 < 0.5) ++lost;
        if (a * gain > 1) ++clipped;
    }
    auto db = [](double v) { return QString::number(20 * std::log10(std::max(v, 1e-20)), 'f', 1); };
    auto share = [n](std::size_t k) { return QString::number(100.0 * double(k) / n, 'f', 2); };
    return QStringLiteral("peak %1 dBFS, rms %2 dBFS, raised %3 dB; %4 % exactly zero, %5 % rounded to silence "
                          "(%6 % without raising), %7 % clipped, %8 bad samples")
        .arg(db(peak), db(std::sqrt(sum / n)), db(gain), share(none), share(lost), share(lostRaw), share(clipped)).arg(bad);
}

bool WsprDecodeJob::writeWav(const QString& path, const std::vector<float>& samples)
{
    const quint32 rate = 12000;
    const quint32 dataLen = quint32(samples.size()) * 2; // 16-bit mono
    QByteArray hdr;
    hdr.append("RIFF"); putU32(hdr, 36 + dataLen);
    hdr.append("WAVE"); hdr.append("fmt "); putU32(hdr, 16);
    putU16(hdr, 1);           // PCM
    putU16(hdr, 1);           // mono
    putU32(hdr, rate);
    putU32(hdr, rate * 2);    // byte rate
    putU16(hdr, 2);           // block align
    putU16(hdr, 16);          // bits/sample
    hdr.append("data"); putU32(hdr, dataLen);

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(hdr);

    QByteArray pcm;
    pcm.resize(int(samples.size()) * 2);
    char* p = pcm.data();
    const float gain = slotGain(samples);
    if (DebugLog::on()) DebugLog::write(QStringLiteral("audio"), describeAudio(samples, gain));
    for (float s : samples) {
        if (!std::isfinite(s)) s = 0.0f;
        int v = int(std::lround(std::clamp(s * gain, -1.0f, 1.0f) * 32767.0f));
        v = std::clamp(v, -32768, 32767);
        *p++ = char(v & 0xff);
        *p++ = char((v >> 8) & 0xff);
    }
    f.write(pcm);
    f.close();
    return true;
}

void WsprDecodeJob::start(const std::vector<float>& samples12k,
                          const QDateTime& slotStartUtc, double dialHz, bool deep)
{
    m_slotUtc = slotStartUtc;
    // wsprd parses date/time from the 11 chars (YYMMDD_HHMM) before ".wav".
    const QString stem = slotStartUtc.toString(QStringLiteral("yyMMdd_hhmm"));
    QDir().mkpath(m_workDir);   // created lazily; harmless if it already exists
    m_wavPath = QDir(m_workDir).filePath(stem + QStringLiteral(".wav"));

    if (!writeWav(m_wavPath, samples12k)) {
        emit failed(QStringLiteral("could not write %1").arg(m_wavPath));
        deleteLater();
        return;
    }

    m_proc = new QProcess(this);
    m_proc->setWorkingDirectory(m_workDir);
    QStringList args;
    args << QStringLiteral("-f") << QString::number(dialHz / 1.0e6, 'f', 6);
    // The settings WSJT-X uses for its Normal and Deep decoding. -o 4 turns on the
    // weak-signal stage, which only accepts stations already in hashtable.txt.
    args << QStringLiteral("-C") << QStringLiteral("500") << QStringLiteral("-o") << QStringLiteral("4");
    if (deep) args << QStringLiteral("-d");
    args << m_wavPath;

    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        emit failed(QStringLiteral("wsprd failed: %1").arg(m_proc->errorString()));
        QFile::remove(m_wavPath);
        deleteLater();
    });
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus status) {
        if (status != QProcess::NormalExit || code != 0) {
            // A crash also raises errorOccurred, which has already reported it.
            if (status == QProcess::NormalExit) {
                emit failed(QStringLiteral("wsprd stopped with code %1: %2").arg(code)
                    .arg(QString::fromUtf8(m_proc->readAllStandardError()).simplified().left(200)));
                if (!m_keepWav) QFile::remove(m_wavPath);
                deleteLater();
            }
            return;
        }
        const QString out = QString::fromUtf8(m_proc->readAllStandardOutput());
        const QList<Spot> spots = parseStdout(out, m_slotUtc);
        if (DebugLog::on()) {
            std::vector<double> dts;
            for (const Spot& s : spots) dts.push_back(s.dt);
            std::sort(dts.begin(), dts.end());
            DebugLog::write(QStringLiteral("decode"), QStringLiteral("%1 UTC: %2 stations in %3 s%4")
                .arg(m_slotUtc.toString(QStringLiteral("HH:mm"))).arg(spots.size())
                .arg(double(QDateTime::currentMSecsSinceEpoch() - m_startedMs) / 1000.0, 0, 'f', 1)
                .arg(dts.empty() ? QString() : QStringLiteral(", middle DT %1 s").arg(dts[dts.size() / 2], 0, 'f', 1)));
        }
        if (!m_keepWav)
            QFile::remove(m_wavPath);   // 2.7 MB/slot; don't accumulate on disk
        emit finished(spots);
        deleteLater();
    });

    m_startedMs = QDateTime::currentMSecsSinceEpoch();
    DebugLog::write(QStringLiteral("decode"), QStringLiteral("wsprd %1").arg(args.join(QLatin1Char(' '))));
    m_proc->start(m_wsprdExe, args);
}

QList<WsprDecodeJob::Spot> WsprDecodeJob::parseStdout(const QString& out,
                                                      const QDateTime& slotUtc) const
{
    // Typical wsprd line: "0000  27 -0.0   0.001502  0  K9AN EN50 33"
    //                      HHMM snr  dt     freqMHz  drift  message...
    QList<Spot> spots;
    const QRegularExpression ws(QStringLiteral("\\s+"));
    const auto lines = out.split('\n', Qt::SkipEmptyParts);
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('<')) continue; // <DecodeFinished>
        const QStringList t = line.split(ws, Qt::SkipEmptyParts);
        if (t.size() < 6) continue;
        bool okT = false, okSnr = false, okDt = false, okF = false, okDr = false;
        const QString hhmm = t[0];
        // HHMM must be 4 digits.
        if (hhmm.size() != 4) continue;
        hhmm.toInt(&okT);
        const int    snr   = t[1].toInt(&okSnr);
        const double dt    = t[2].toDouble(&okDt);
        const double freq  = t[3].toDouble(&okF);
        const int    drift = t[4].toInt(&okDr);
        if (!(okT && okSnr && okDt && okF && okDr)) continue;

        Spot s;
        s.slotUtc = slotUtc;
        s.hhmm = hhmm;
        s.snr = snr;
        s.dt = dt;
        s.freqMHz = freq;
        s.drift = drift;
        s.message = t.mid(5).join(' ');
        spots.append(s);
    }
    return spots;
}

} // namespace artemiswspr
