#pragma once
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QVector>
#include <optional>

class QNetworkAccessManager;
class QNetworkReply;

namespace artemiswspr {

// Reads the WSPRnet spot database through the site's own query form
// (wsprnet.org/drupal/wsprnet/spotquery). Nothing is sent until fetch() is called;
// it then sends only the search settings below, call signs included.
class WsprnetQuery : public QObject {
    Q_OBJECT
public:
    // Field names and values are the form's own.
    struct Params {
        QString band = QStringLiteral("All");
        QString mode = QStringLiteral("All");
        int     count = 50;
        QString call;
        QString reporter;                       // same as call = heard by it OR heard it
        int     timeLimitSec = 86400;
        QString sortBy = QStringLiteral("date");
        bool    reverse = true;
        bool    unique = false;
        bool    excludeSpecial = true;
    };
    struct Table { QStringList headers; QVector<QStringList> rows; };
    using Choices = QVector<QPair<QString, QString>>;      // label, form value

    static const Choices& bands();
    static const Choices& modes();
    static const Choices& periods();
    static const Choices& sortKeys();

    explicit WsprnetQuery(QObject* parent = nullptr);
    void fetch(const Params& p);                // replaces one still running
    bool busy() const { return !m_reply.isNull(); }

    static QUrlQuery form(const Params& p);
    static std::optional<Table> parse(const QString& html);   // nullopt = no results table

    void setEndpoint(const QUrl& url) { m_url = url; }        // for the self-test

signals:
    void ready(const artemiswspr::WsprnetQuery::Table& table);
    void failed(const QString& reason);

private:
    QNetworkAccessManager*  m_nam = nullptr;
    QPointer<QNetworkReply> m_reply;
    QUrl                    m_url;
};

} // namespace artemiswspr
