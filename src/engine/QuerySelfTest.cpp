// ArtemisWSPR -- WSPRnet spot search self-test. Talks only to a server it runs itself
// on 127.0.0.1; nothing is sent to wsprnet. Exit 0 = all checks pass.

#include "WsprnetQuery.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>

#include <cstdio>
#include <functional>
#include <memory>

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

// The page layout wsprnet.org used on 2026-12-30.
static const char* kHead = "<html><body><table><tr><td>menu</td></tr></table><p>2 spots:</p>\n<table><tr>"
    "<th>Timestamp</th><th>Call</th><th>MHz</th><th>SNR</th><th>Drift</th><th>Grid</th><th>Pwr</th>"
    "<th>Reporter</th><th>RGrid</th><th>km</th><th>az</th><th>Mode</th></tr>\n";
static QByteArray row(const char* call, const char* reporter)
{
    QByteArray r = "<tr>";
    for (const char* v : {"2026-12-30 10:24", call, "7.040139", "-18", "0", "QF22", "10", reporter,
                          "PF94", "601", "294", "W-2"})
        r += QByteArray("<td align='right'>&nbsp;") + v + "&nbsp;</td>";
    return r + "</tr>\n";
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);

    const QByteArray page = kHead + row("W1ABC", "VK5AAA") + row("W1ABC", "ZL/A&amp;B") + "</table></body></html>";
    auto t = WsprnetQuery::parse(QString::fromUtf8(page));
    check(t && t->headers.size() == 12 && t->headers.first() == "Timestamp" && t->rows.size() == 2,
          "results table found, menu table ignored");
    check(t && t->rows.value(0).value(1) == "W1ABC" && t->rows.value(0).value(9) == "601"
          && t->rows.value(1).value(7) == "ZL/A&B", "cell text");
    t = WsprnetQuery::parse(QString::fromUtf8(kHead) + "</table>");
    check(t && t->rows.isEmpty(), "a search with no spots is not an error");
    check(!WsprnetQuery::parse("<html>down for maintenance</html>"), "a page without results is an error");
    check(!WsprnetQuery::parse(QString::fromUtf8(page.left(page.size() - 60))), "a page cut short is an error");

    WsprnetQuery::Params p;
    p.call = " vk/w1abc "; p.reporter = "VK5*"; p.band = "7"; p.sortBy = WsprnetQuery::sortKeys().last().second;
    const QUrlQuery f = WsprnetQuery::form(p);
    auto v = [&](const char* k) { return f.queryItemValue(k, QUrl::FullyDecoded); };
    check(v("call") == "VK/W1ABC" && v("reporter") == "VK5*" && v("band") == "7" && v("mode") == "All"
          && v("count") == "50" && v("timelimit") == "86400" && v("sortrev") == "1" && v("excludespecial") == "1"
          && !f.hasQueryItem("unique") && v("form_id") == "wsprnet_spotquery_form"
          && v("sortby") == "distance/pow(10,(power-30.0)/10.0)", "form fields");

    // The site answers the form with a cookie and a redirect to the results.
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) { std::fprintf(stderr, "cannot listen\n"); return 2; }
    enum { Good, Error, Silent } behave = Good;
    int posts = 0, gets = 0;
    bool cookieBack = false;
    QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
        while (QTcpSocket* s = server.nextPendingConnection()) {
            auto buf = std::make_shared<QByteArray>();
            QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            QObject::connect(s, &QTcpSocket::readyRead, s, [&, s, buf] {
                *buf += s->readAll();
                const bool post = buf->startsWith("POST");
                if (!buf->contains("\r\n\r\n") || (post && !buf->contains("form_id="))) return;
                QByteArray out;
                if (post) {
                    ++posts;
                    if (behave == Silent) return;
                    out = behave == Error ? "HTTP/1.1 503 Busy\r\nContent-Length: 0\r\n"
                        : "HTTP/1.1 302 Found\r\nLocation: /spots\r\nSet-Cookie: S=abc; path=/\r\nContent-Length: 0\r\n";
                    out += "Connection: close\r\n\r\n";
                } else {
                    ++gets;
                    cookieBack = buf->contains("S=abc");
                    out = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                        + QByteArray::number(page.size()) + "\r\n\r\n" + page;
                }
                buf->clear();
                s->write(out);
                s->disconnectFromHost();
            });
        }
    });

    WsprnetQuery q;
    q.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1/spotquery").arg(server.serverPort())));
    int ready = 0, failed = 0, rows = 0;
    QObject::connect(&q, &WsprnetQuery::ready, &app, [&](const WsprnetQuery::Table& r) { ++ready; rows = int(r.rows.size()); });
    QObject::connect(&q, &WsprnetQuery::failed, &app, [&](const QString& why) {
        ++failed; std::fprintf(stderr, "    message: %s\n", qPrintable(why)); });
    waitFor([] { return false; }, 100);
    check(posts == 0, "nothing is sent until asked");
    q.fetch(p);
    check(waitFor([&] { return ready == 1; }) && posts == 1 && gets == 1 && cookieBack && rows == 2 && !q.busy(),
          "search, cookie, redirect and results");
    behave = Error;
    q.fetch(p);
    check(waitFor([&] { return failed == 1; }) && ready == 1, "a server error is reported");
    behave = Silent;
    q.fetch(p);
    waitFor([&] { return posts == 3; });
    behave = Good;
    q.fetch(p);
    check(waitFor([&] { return ready == 2; }) && failed == 1, "a new search quietly replaces one still waiting");

    std::fprintf(stderr, g_fail == 0 ? "queryselftest: PASS\n" : "queryselftest: FAIL -- %d check(s)\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
