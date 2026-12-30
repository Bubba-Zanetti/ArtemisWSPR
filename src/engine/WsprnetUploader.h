#pragma once
#include <QDateTime>
#include <QObject>
#include <QQueue>
#include <QString>
#include <QUrl>
#include <QUrlQuery>
#include <QVector>

#include "WsprDecodeJob.h"

class QNetworkAccessManager;
class QTimer;

namespace artemiswspr {

// Reports decoded spots to wsprnet.org, with the same fields WSJT-X sends.
//
// PRIVACY: sends only the reporter's callsign and grid, the receive frequency, the
// transmit share/power, and the spots. Off until setEnabled(true); turning it off
// also discards anything still waiting. A slot with nothing to report sends the
// "listening, heard nothing" status that WSJT-X sends.
class WsprnetUploader : public QObject {
    Q_OBJECT
public:
    explicit WsprnetUploader(QObject* parent = nullptr);

    void setReporter(const QString& call, const QString& grid);
    void setEnabled(bool on);
    bool enabled() const { return m_enabled; }

    struct Station {
        double dialHz = 0;        // USB dial the slot was received on
        double txAudioHz = 1500;  // our transmit frequency above the dial
        int    txPercent = 0;     // 0 = not transmitting
        int    dbm = 0;
    };
    // One received slot. Does nothing unless enabled with a call and grid set.
    void reportSlot(const QList<WsprDecodeJob::Spot>& spots, const Station& station);

    // For the self-test, which runs its own server.
    void setEndpoint(const QUrl& url) { m_url = url; }
    void setRetryDelaysMs(const QVector<int>& ms) { m_retryMs = ms; }

signals:
    void uploaded(int spots);                 // everything waiting has been accepted
    void uploadError(const QString& reason);

private:
    struct Item { QUrlQuery form; bool spot = false; int attempts = 0; QDateTime expires; };
    void add(QUrlQuery form, bool spot);
    void sendNext();

    QNetworkAccessManager* m_nam = nullptr;
    QTimer*       m_retry = nullptr;
    QUrl          m_url;
    QVector<int>  m_retryMs{15000, 60000, 120000, 300000, 600000, 1200000};
    QQueue<Item>  m_queue;
    bool          m_busy = false;
    int           m_sent = 0;
    quint64       m_generation = 0;           // bumped when turned off; stale replies are ignored
    bool          m_enabled = false;
    QString       m_call;
    QString       m_grid;
};

} // namespace artemiswspr
