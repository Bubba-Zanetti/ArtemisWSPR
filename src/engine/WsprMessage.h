#pragma once
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <optional>

// Reading decoded WSPR messages, and working out how far away the sender is.
namespace artemiswspr {

struct WsprMessage {
    int     type = 0;    // 1 "CALL GRID4 DBM", 2 "PFX/CALL DBM", 3 "<CALL> GRID6 DBM"; 0 = unreadable
    QString call;        // without the <> of type 3; empty if the sender isn't known yet
    QString grid;        // empty for type 2
    int     dbm = 0;
};

// Type 3 carries only a hash of the callsign. The decoder fills in the call if it
// has heard the station's other message, and prints "<...>" until then.
inline WsprMessage parseWsprMessage(const QString& text)
{
    static const QRegularExpression t1(QStringLiteral("^([A-Z0-9]{3,6})\\s+([A-R]{2}\\d{2})\\s+(\\d+)$"));
    static const QRegularExpression t2(QStringLiteral("^([A-Z0-9/]+)\\s+(\\d+)$"));
    static const QRegularExpression t3(
        QStringLiteral("^<([A-Z0-9/]+|\\.\\.\\.)>\\s+([A-R]{2}\\d{2}(?:[A-X]{2})?)\\s+(\\d+)$"));
    const QString s = text.trimmed().toUpper();
    if (const auto m = t1.match(s); m.hasMatch())
        return {1, m.captured(1), m.captured(2), m.captured(3).toInt()};
    if (const auto m = t2.match(s); m.hasMatch())
        return {2, m.captured(1), {}, m.captured(2).toInt()};
    if (const auto m = t3.match(s); m.hasMatch())
        return {3, m.captured(1) == QLatin1String("...") ? QString() : m.captured(1),
                m.captured(2), m.captured(3).toInt()};
    return {};
}

// Can this call be sent? A plain call has 3 to 6 characters with a digit second or
// third and one to three letters after it. A prefix of up to three characters, or a
// suffix of one character or two digits, may be added with a slash. The encoder does
// no checking of its own: it would send nonsense for anything else.
inline bool wsprCallValid(const QString& call)
{
    static const QRegularExpression re(QStringLiteral(
        "^(?=.*[A-Z])(?:[A-Z0-9]{1,3}/)?[A-Z0-9]{1,2}[0-9][A-Z]{1,3}$"
        "|^[A-Z0-9]{1,2}[0-9][A-Z]{1,3}/(?:[A-Z0-9]|[0-9]{2})$"));
    return re.match(call.trimmed().toUpper()).hasMatch();
}

inline bool wsprGridValid(const QString& grid)
{
    static const QRegularExpression re(QStringLiteral("^[A-R]{2}\\d{2}([A-X]{2})?$"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(grid.trimmed()).hasMatch();
}

struct LatLon { double lat = 0, lon = 0; };       // degrees, middle of the square
inline std::optional<LatLon> gridToLatLon(const QString& grid)
{
    if (!wsprGridValid(grid)) return std::nullopt;
    const QByteArray g = grid.trimmed().toUpper().toLatin1();
    LatLon p{(g[1] - 'A') * 10.0 - 90 + (g[3] - '0'), (g[0] - 'A') * 20.0 - 180 + (g[2] - '0') * 2.0};
    if (g.size() == 6) {
        p.lat += (g[5] - 'A') / 24.0 + 1 / 48.0;
        p.lon += (g[4] - 'A') / 12.0 + 1 / 24.0;
    } else {
        p.lat += 0.5;
        p.lon += 1.0;
    }
    return p;
}

struct Path { double km = 0, azimuth = 0; };      // azimuth: degrees from true north, at `from`
inline std::optional<Path> gridPath(const QString& from, const QString& to)
{
    const auto a = gridToLatLon(from), b = gridToLatLon(to);
    if (!a || !b) return std::nullopt;
    constexpr double rad = 3.14159265358979323846 / 180.0;
    const double la = a->lat * rad, lb = b->lat * rad, dl = (b->lon - a->lon) * rad;
    const double h = std::pow(std::sin((lb - la) / 2), 2)
                   + std::cos(la) * std::cos(lb) * std::pow(std::sin(dl / 2), 2);
    const double az = std::atan2(std::sin(dl) * std::cos(lb),
                                 std::cos(la) * std::sin(lb) - std::sin(la) * std::cos(lb) * std::cos(dl)) / rad;
    return Path{2 * 6371.0 * std::asin(std::min(1.0, std::sqrt(h))), std::fmod(az + 360.0, 360.0)};
}

// "5 W", "200 mW" for a dBm figure.
inline QString wsprPowerText(int dbm)
{
    const double w = std::pow(10.0, (dbm - 30) / 10.0);
    return w >= 0.95 ? QStringLiteral("%1 W").arg(w, 0, 'g', w >= 99.5 ? 3 : 2)
                     : QStringLiteral("%1 mW").arg(w * 1000, 0, 'g', w >= 0.0995 ? 3 : 2);
}

} // namespace artemiswspr
