#include "WsprnetQuery.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <algorithm>

namespace artemiswspr {

const WsprnetQuery::Choices& WsprnetQuery::bands()
{
    static const Choices c{
        {"All", "All"}, {"LF", "-1"}, {"MF", "0"}, {"160m", "1"}, {"80m", "3"}, {"60m", "5"},
        {"40m", "7"}, {"30m", "10"}, {"22m", "13"}, {"20m", "14"}, {"17m", "18"}, {"15m", "21"},
        {"12m", "24"}, {"10m", "28"}, {"8m", "40"}, {"6m", "50"}, {"4m", "70"}, {"2m", "144"},
        {"70cm", "432"}, {"23cm", "1296"}};
    return c;
}

const WsprnetQuery::Choices& WsprnetQuery::modes()
{
    static const Choices c{
        {"All", "All"}, {"WSPR-2", "1"}, {"FST4W-120", "3"}, {"FST4W-300", "4"},
        {"FST4W-900 / WSPR-15", "2"}, {"FST4W-1800", "8"}, {"Unknown", "-1"}};
    return c;
}

const WsprnetQuery::Choices& WsprnetQuery::periods()
{
    static const Choices c{
        {"Hour", "3600"}, {"12 hours", "43200"}, {"24 hours", "86400"}, {"Week", "604800"},
        {"Two weeks", "1209600"}};
    return c;
}

const WsprnetQuery::Choices& WsprnetQuery::sortKeys()
{
    static const Choices c{
        {"Time", "date"}, {"Call", "callsign"}, {"Reporter", "reporter"}, {"Frequency", "mhz"},
        {"SNR", "db"}, {"Power", "power"}, {"Distance", "distance"}, {"Grid", "grid"},
        {"km/Watt", "distance/pow(10,(power-30.0)/10.0)"}};
    return c;
}

WsprnetQuery::WsprnetQuery(QObject* parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)),
      m_url(QStringLiteral("https://www.wsprnet.org/drupal/wsprnet/spotquery"))
{
}

QUrlQuery WsprnetQuery::form(const Params& p)
{
    // Percent-encode here: QUrlQuery would leave '+' alone, which a form reads as a space.
    QUrlQuery q;
    auto add = [&q](const char* key, const QString& value) {
        q.addQueryItem(QString::fromLatin1(key), QString::fromLatin1(QUrl::toPercentEncoding(value)));
    };
    add("band", p.band);
    add("mode", p.mode);
    add("count", QString::number(std::clamp(p.count, 1, 10000)));
    add("call", p.call.trimmed().toUpper());
    add("reporter", p.reporter.trimmed().toUpper());
    add("timelimit", QString::number(p.timeLimitSec));
    add("sortby", p.sortBy);
    if (p.reverse) add("sortrev", QStringLiteral("1"));       // unticked boxes are left out
    if (p.unique) add("unique", QStringLiteral("1"));
    if (p.excludeSpecial) add("excludespecial", QStringLiteral("1"));
    add("op", QStringLiteral("Update"));
    add("form_id", QStringLiteral("wsprnet_spotquery_form"));
    return q;
}

// Text of every <tag>...</tag> cell in one table row.
static QStringList cells(const QString& row, const QString& tag)
{
    QStringList out;
    const QString open = QLatin1Char('<') + tag, close = QStringLiteral("</") + tag;
    for (qsizetype at = 0; (at = row.indexOf(open, at, Qt::CaseInsensitive)) >= 0;) {
        const qsizetype from = row.indexOf(QLatin1Char('>'), at) + 1;
        const qsizetype to = from > 0 ? row.indexOf(close, from, Qt::CaseInsensitive) : -1;
        if (to < 0) break;
        QString text;
        bool inTag = false;
        for (qsizetype i = from; i < to; ++i) {
            const QChar c = row.at(i);
            if (c == QLatin1Char('<')) inTag = true;
            else if (c == QLatin1Char('>') && inTag) inTag = false;
            else if (!inTag) text += c;
        }
        text.replace(QLatin1String("&nbsp;"), QLatin1String(" "))
            .replace(QLatin1String("&lt;"), QLatin1String("<"))
            .replace(QLatin1String("&gt;"), QLatin1String(">"))
            .replace(QLatin1String("&quot;"), QLatin1String("\""))
            .replace(QLatin1String("&#039;"), QLatin1String("'"))
            .replace(QLatin1String("&amp;"), QLatin1String("&"));
        out << text.trimmed();
        at = to;
    }
    return out;
}

std::optional<WsprnetQuery::Table> WsprnetQuery::parse(const QString& html)
{
    const qsizetype head = html.indexOf(QLatin1String("<th>Timestamp"), 0, Qt::CaseInsensitive);
    if (head < 0) return std::nullopt;
    const qsizetype start = html.lastIndexOf(QLatin1String("<table"), head, Qt::CaseInsensitive);
    const qsizetype end = html.indexOf(QLatin1String("</table"), head, Qt::CaseInsensitive);
    if (start < 0 || end < 0) return std::nullopt;            // cut short: don't show part as all

    Table t;
    for (qsizetype at = start; (at = html.indexOf(QLatin1String("<tr"), at, Qt::CaseInsensitive)) >= 0 && at < end;) {
        qsizetype to = html.indexOf(QLatin1String("</tr"), at, Qt::CaseInsensitive);
        if (to < 0 || to > end) to = end;
        const QString row = html.mid(at, to - at);
        if (t.headers.isEmpty()) {
            t.headers = cells(row, QStringLiteral("th"));
        } else {
            const QStringList c = cells(row, QStringLiteral("td"));
            if (c.size() == t.headers.size()) t.rows << c;
        }
        at = to;
    }
    if (t.headers.isEmpty()) return std::nullopt;
    return t;
}

void WsprnetQuery::fetch(const Params& p)
{
    if (QNetworkReply* old = m_reply) {
        m_reply.clear();                        // its finished() below is then ignored
        old->abort();
    }
    QNetworkRequest req(m_url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ArtemisWSPR/" ARTEMISWSPR_VERSION));
    req.setTransferTimeout(45000);
    // The site keeps the search in a session cookie and redirects to the results.
    QNetworkReply* reply = m_nam->post(req, form(p).toString(QUrl::FullyEncoded).toUtf8());
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (m_reply != reply) return;
        m_reply.clear();
        if (reply->error() != QNetworkReply::NoError) {
            const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            emit failed(http >= 400 ? tr("wsprnet.org answered with error %1").arg(http)
                        : reply->error() == QNetworkReply::OperationCanceledError
                            ? tr("wsprnet.org took too long to answer") : reply->errorString());
            return;
        }
        if (const auto table = parse(QString::fromUtf8(reply->readAll()))) emit ready(*table);
        else emit failed(tr("wsprnet.org sent a page without a results table"));
    });
}

} // namespace artemiswspr
