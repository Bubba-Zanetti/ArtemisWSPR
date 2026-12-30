#include "WsprnetUploader.h"
#include "WsprMessage.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>

namespace artemiswspr {

WsprnetUploader::WsprnetUploader(QObject* parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)), m_retry(new QTimer(this)),
      m_url(QStringLiteral("http://wsprnet.org/post/"))
{
    m_nam->setTransferTimeout(30000);
    m_retry->setSingleShot(true);
    connect(m_retry, &QTimer::timeout, this, &WsprnetUploader::sendNext);
}

void WsprnetUploader::setReporter(const QString& call, const QString& grid)
{
    m_call = call.trimmed().toUpper();
    m_grid = grid.trimmed().toUpper();
}

void WsprnetUploader::setEnabled(bool on)
{
    m_enabled = on;
    if (on) return;
    m_queue.clear();
    m_retry->stop();
    m_busy = false;
    m_sent = 0;
    ++m_generation;
}

void WsprnetUploader::reportSlot(const QList<WsprDecodeJob::Spot>& spots, const Station& st)
{
    if (!m_enabled || m_call.isEmpty() || m_grid.isEmpty()) return;

    auto mhz = [](double hz) { return QString::number(hz / 1e6, 'f', 6); };
    auto common = [&](QUrlQuery& q) {
        q.addQueryItem(QStringLiteral("rcall"), m_call);
        q.addQueryItem(QStringLiteral("rgrid"), m_grid);
        q.addQueryItem(QStringLiteral("rqrg"), mhz(st.dialHz + 1500.0));   // middle of the window
        q.addQueryItem(QStringLiteral("version"), QStringLiteral("ArtemisWSPR-" ARTEMISWSPR_VERSION));
        q.addQueryItem(QStringLiteral("mode"), QStringLiteral("2"));
    };

    int reported = 0;
    for (const WsprDecodeJob::Spot& s : spots) {
        const WsprMessage m = parseWsprMessage(s.message);
        if (!m.type || m.call.isEmpty()) continue;       // sender not known: nobody to credit
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("function"), QStringLiteral("wspr"));
        q.addQueryItem(QStringLiteral("date"), s.slotUtc.toString(QStringLiteral("yyMMdd")));
        q.addQueryItem(QStringLiteral("time"), s.slotUtc.toString(QStringLiteral("hhmm")));
        q.addQueryItem(QStringLiteral("sig"), QString::number(s.snr));
        q.addQueryItem(QStringLiteral("dt"), QString::number(s.dt, 'f', 1));
        q.addQueryItem(QStringLiteral("drift"), QString::number(s.drift));
        q.addQueryItem(QStringLiteral("tqrg"), QString::number(s.freqMHz, 'f', 6));
        q.addQueryItem(QStringLiteral("tcall"), m.call);
        q.addQueryItem(QStringLiteral("tgrid"), m.grid);
        q.addQueryItem(QStringLiteral("dbm"), QString::number(m.dbm));
        common(q);
        add(q, true);
        ++reported;
    }
    if (!reported) {
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("function"), QStringLiteral("wsprstat"));
        q.addQueryItem(QStringLiteral("tpct"), QString::number(st.txPercent));
        q.addQueryItem(QStringLiteral("tqrg"), mhz(st.dialHz + st.txAudioHz));
        q.addQueryItem(QStringLiteral("dbm"), QString::number(st.dbm));
        common(q);
        add(q, false);
    }
    if (!m_busy && !m_retry->isActive()) sendNext();
}

void WsprnetUploader::add(QUrlQuery form, bool spot)
{
    if (m_queue.size() >= 1024) m_queue.removeFirst();
    m_queue.enqueue({std::move(form), spot, 0, QDateTime::currentDateTimeUtc().addSecs(3600)});
}

void WsprnetUploader::sendNext()
{
    if (!m_enabled || m_busy) return;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    while (!m_queue.isEmpty() && m_queue.head().expires < now) m_queue.dequeue();
    if (m_queue.isEmpty()) {
        if (m_sent) emit uploaded(m_sent);
        m_sent = 0;
        return;
    }

    Item item = m_queue.dequeue();
    ++item.attempts;
    m_busy = true;
    QNetworkRequest req(m_url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ArtemisWSPR/" ARTEMISWSPR_VERSION));
    QNetworkReply* reply = m_nam->post(req, item.form.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply, item, gen = m_generation] {
        reply->deleteLater();
        if (gen != m_generation) return;
        m_busy = false;
        const QString body = QString::fromUtf8(reply->readAll());
        const bool ok = reply->error() == QNetworkReply::NoError
            && (!item.spot || body.contains(QLatin1String("spot(s) added")));
        if (ok) {
            if (item.spot) ++m_sent;
            sendNext();
            return;
        }
        const QString why = reply->error() != QNetworkReply::NoError
            ? reply->errorString() : QStringLiteral("not accepted: %1").arg(body.simplified().left(80));
        // Status reports are only worth sending live; spots are tried again later.
        if (item.spot && item.attempts <= m_retryMs.size()) {
            const int wait = m_retryMs.at(item.attempts - 1);
            m_queue.prepend(item);
            m_retry->start(wait);
            emit uploadError(QStringLiteral("%1; will try again in %2 s (%3 waiting)")
                                 .arg(why).arg(std::max(1, wait / 1000)).arg(m_queue.size()));
        } else {
            emit uploadError(item.spot ? QStringLiteral("%1; gave up on one spot").arg(why) : why);
            sendNext();
        }
    });
}

} // namespace artemiswspr
