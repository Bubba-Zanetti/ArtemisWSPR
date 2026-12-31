#pragma once
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <atomic>

namespace artemiswspr {

// An optional, detailed log for finding faults: one file a UTC day, kept for a week, in
// debug-logs under the work folder. Off until switched on in Settings. It stays on this
// computer. Any thread may write.
class DebugLog {
public:
    static DebugLog& instance() { static DebugLog log; return log; }
    static bool on() { return instance().m_on; }

    static void write(const QString& area, const QString& text) {
        if (on()) instance().append(area, text);
    }

    // An empty folder switches it off. Returns false if the file can't be written.
    bool setFolder(const QString& folder) {
        QMutexLocker lock(&m_mutex);
        if (folder == m_folder) return true;
        m_file.close();
        m_day.clear();
        m_folder = folder;
        m_on = false;
        if (folder.isEmpty()) return true;
        if (!m_handling) { m_handling = true; s_previous = qInstallMessageHandler(fromQt); }
        m_on = QDir().mkpath(folder) && openFor(QDateTime::currentDateTimeUtc());
        if (!m_on) m_folder.clear();
        return m_on;
    }

    // The newest lines, for a bug report.
    QStringList tail(int lines) {
        QMutexLocker lock(&m_mutex);
        if (!m_file.isOpen()) return {};
        QFile f(m_file.fileName());
        if (!f.open(QIODevice::ReadOnly)) return {};
        constexpr qint64 most = 256 * 1024;
        if (f.size() > most) { f.seek(f.size() - most); f.readLine(); }
        QStringList all = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        return all.mid(std::max<qsizetype>(0, all.size() - lines));
    }

    static constexpr int kKeepDays = 7;
    static constexpr qint64 kMaxBytes = 30 * 1024 * 1024;      // a day's file stops growing here

private:
    bool openFor(const QDateTime& now) {
        const QString day = now.toString(QStringLiteral("yyyyMMdd"));
        if (m_file.isOpen() && day == m_day) return true;
        m_file.close();
        m_day = day;
        // Only files this class names itself are ever removed.
        static const QRegularExpression name(QStringLiteral("^debug-(\\d{8})\\.log$"));
        const QString oldest = now.addDays(1 - kKeepDays).toString(QStringLiteral("yyyyMMdd"));
        QDir dir(m_folder);
        for (const QString& f : dir.entryList({QStringLiteral("debug-*.log")}, QDir::Files)) {
            const auto m = name.match(f);
            if (m.hasMatch() && m.captured(1) < oldest) dir.remove(f);
        }
        m_file.setFileName(dir.filePath(QStringLiteral("debug-%1.log").arg(day)));
        return m_file.open(QIODevice::Append);
    }

    void append(const QString& area, const QString& text) {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QMutexLocker lock(&m_mutex);
        if (!m_on || !openFor(now) || m_file.size() > kMaxBytes) return;
        QString one = text;
        one.replace(QLatin1Char('\n'), QLatin1String(" | ")).remove(QLatin1Char('\r'));
        m_file.write(QStringLiteral("%1 %2 %3\n")
            .arg(now.toString(QStringLiteral("HH:mm:ss.zzz")), area.leftJustified(8), one).toUtf8());
        m_file.flush();
    }

    // The radio code reports through Qt's own logging.
    static void fromQt(QtMsgType type, const QMessageLogContext& c, const QString& text) {
        if (type != QtDebugMsg)
            write(QStringLiteral("radio"), QStringLiteral("%1: %2").arg(QString::fromLatin1(c.category ? c.category : ""), text));
        if (s_previous) s_previous(type, c, text);
    }

    inline static QtMessageHandler s_previous = nullptr;
    QMutex m_mutex;
    QFile m_file;
    QString m_folder, m_day;
    bool m_handling = false;
    std::atomic<bool> m_on{false};
};

} // namespace artemiswspr
