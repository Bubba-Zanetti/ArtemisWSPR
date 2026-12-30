// ArtemisWSPR -- wsprnet report self-test. Talks only to a server it runs itself
// on 127.0.0.1; nothing is sent to wsprnet. Also checks message parsing and
// distances. Exit 0 = all checks pass.

#include "WsprMessage.h"
#include "WsprnetUploader.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>

#include <cstdio>
#include <functional>

using namespace artemiswspr;

static int g_fail = 0;
static void check(bool ok, const char* what)
{
    std::fprintf(stderr, "  [%s] %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_fail;
}
static bool waitFor(const std::function<bool()>& done, int ms = 4000)
{
    QElapsedTimer t; t.start();
    while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);

    // --- messages and distances ---
    auto m = parseWsprMessage("VK3ABC QF22 23");
    check(m.type == 1 && m.call == "VK3ABC" && m.grid == "QF22" && m.dbm == 23, "type 1 message");
    m = parseWsprMessage("PJ4/K1ABC 37");
    check(m.type == 2 && m.call == "PJ4/K1ABC" && m.grid.isEmpty() && m.dbm == 37, "type 2 message");
    m = parseWsprMessage("<PJ4/K1ABC> FK52UD 37");
    check(m.type == 3 && m.call == "PJ4/K1ABC" && m.grid == "FK52UD", "type 3 message");
    m = parseWsprMessage("<...> FK52UD 37");
    check(m.type == 3 && m.call.isEmpty(), "type 3 message, sender unknown");
    check(parseWsprMessage("rubbish").type == 0, "unreadable message");
    const auto p = gridPath("QF22", "QF56");      // Melbourne to Sydney
    std::fprintf(stderr, "    QF22 -> QF56: %.0f km, %.0f degrees\n", p ? p->km : 0, p ? p->azimuth : 0);
    check(p && p->km > 650 && p->km < 760 && p->azimuth > 45 && p->azimuth < 65, "distance and direction");
    check(!gridPath("", "QF56") && !gridPath("QF22", "ZZ99"), "no distance without two good grids");
    check(wsprPowerText(23) == "200 mW" && wsprPowerText(37) == "5 W" && wsprPowerText(30) == "1 W"
          && wsprPowerText(50) == "100 W", "power text");

    // --- uploads, against a local server ---
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) { std::fprintf(stderr, "cannot listen\n"); return 2; }
    QList<QUrlQuery> got;
    int failNext = 0;
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        while (QTcpSocket* s = server.nextPendingConnection()) {
            auto buf = std::make_shared<QByteArray>();
            QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            QObject::connect(s, &QTcpSocket::readyRead, s, [&, s, buf] {
                *buf += s->readAll();
                const int head = buf->indexOf("\r\n\r\n");
                if (head < 0) return;
                const QByteArray lower = buf->left(head).toLower();
                const int cl = lower.indexOf("content-length:");
                const int len = cl < 0 ? 0 : lower.mid(cl + 15, lower.indexOf("\r\n", cl) < 0 ? -1
                                              : lower.indexOf("\r\n", cl) - cl - 15).trimmed().toInt();
                if (buf->size() < head + 4 + len) return;
                got.append(QUrlQuery(QString::fromUtf8(buf->mid(head + 4, len))));
                const bool fail = failNext > 0 && failNext--;
                const QByteArray body = fail ? "busy" : "1 spot(s) added";
                s->write((fail ? QByteArray("HTTP/1.1 503 Busy") : QByteArray("HTTP/1.1 200 OK"))
                         + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size())
                         + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        }
    });

    WsprnetUploader up;
    up.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1/post/").arg(server.serverPort())));
    up.setRetryDelaysMs({50, 50});
    up.setReporter("vk3abc", "qf22lc");
    int uploaded = 0, errors = 0;
    QObject::connect(&up, &WsprnetUploader::uploaded, &app, [&](int n) { uploaded += n; });
    QObject::connect(&up, &WsprnetUploader::uploadError, &app, [&](const QString&) { ++errors; });

    auto spot = [](const char* msg) {
        WsprDecodeJob::Spot s;
        s.slotUtc = QDateTime(QDate(2026, 12, 30), QTime(8, 26), Qt::UTC);
        s.snr = -21; s.dt = 0.1; s.freqMHz = 7.040062; s.drift = -1;
        s.message = QString::fromLatin1(msg);
        return s;
    };
    const WsprnetUploader::Station st{7038600.0, 1520.0, 20, 30};
    auto f = [&](int i, const char* k) { return got.value(i).queryItemValue(k, QUrl::FullyDecoded); };

    up.reportSlot({spot("VK2AAA QF56 23")}, st);
    waitFor([&] { return !got.isEmpty(); }, 300);
    check(got.isEmpty(), "nothing is sent until uploading is turned on");

    up.setEnabled(true);
    up.reportSlot({spot("VK2AAA QF56 23"), spot("<...> QF56AB 23"), spot("ZL/VK2AAA 37"),
                   spot("<ZL/VK2AAA> RF73AB 37")}, st);
    check(waitFor([&] { return uploaded == 3; }) && got.size() == 3, "three spots sent, unknown sender left out");
    check(f(0, "function") == "wspr" && f(0, "rcall") == "VK3ABC" && f(0, "rgrid") == "QF22LC"
          && f(0, "rqrg") == "7.040100" && f(0, "date") == "261230" && f(0, "time") == "0826"
          && f(0, "sig") == "-21" && f(0, "dt") == "0.1" && f(0, "drift") == "-1" && f(0, "tqrg") == "7.040062"
          && f(0, "tcall") == "VK2AAA" && f(0, "tgrid") == "QF56" && f(0, "dbm") == "23" && f(0, "mode") == "2",
          "spot fields");
    check(f(1, "tcall") == "ZL/VK2AAA" && f(1, "tgrid").isEmpty() && f(1, "dbm") == "37", "type 2 spot");
    check(f(2, "tcall") == "ZL/VK2AAA" && f(2, "tgrid") == "RF73AB", "type 3 spot");

    got.clear();
    up.reportSlot({}, st);
    check(waitFor([&] { return got.size() == 1; }) && f(0, "function") == "wsprstat" && f(0, "tpct") == "20"
          && f(0, "tqrg") == "7.040120" && f(0, "dbm") == "30" && f(0, "rcall") == "VK3ABC", "nothing-heard report");
    waitFor([] { return false; }, 100);

    got.clear();
    up.setReporter("vk/w1abc", "QF23");
    up.reportSlot({}, st);
    check(waitFor([&] { return got.size() == 1; }) && f(0, "rcall") == "VK/W1ABC" && f(0, "rgrid") == "QF23",
          "a changed call and grid are used from the next report");
    waitFor([] { return false; }, 100);

    got.clear(); uploaded = errors = 0; failNext = 1;
    up.reportSlot({spot("VK2AAA QF56 23"), spot("VK2BBB QF56 23")}, st);
    check(waitFor([&] { return uploaded == 2; }) && got.size() == 3 && errors == 1
          && f(0, "tcall") == "VK2AAA" && f(1, "tcall") == "VK2AAA" && f(2, "tcall") == "VK2BBB",
          "a refused spot is sent again, nothing lost or doubled");

    got.clear(); failNext = 1000;
    up.setRetryDelaysMs({300});
    up.reportSlot({spot("VK2AAA QF56 23")}, st);
    waitFor([&] { return got.size() == 1; });
    waitFor([] { return false; }, 100);
    up.setEnabled(false);
    waitFor([] { return false; }, 600);
    check(got.size() == 1, "turning it off drops what was waiting");

    std::fprintf(stderr, g_fail == 0 ? "uploadselftest: PASS\n" : "uploadselftest: FAIL -- %d check(s)\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
