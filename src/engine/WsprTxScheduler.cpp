#include "WsprTxScheduler.h"

#include <algorithm>

namespace artemiswspr {

namespace {
quint64 splitmix64(quint64 x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
} // namespace

QString wsprHopBand(qint64 slotIndex, const QStringList& enabled)
{
    static const char* const rota[10] = {"160m", "80m", "60m", "40m", "30m",
                                         "20m", "17m", "15m", "12m", "10m"};
    if (enabled.isEmpty()) return {};
    const QString due = QString::fromLatin1(rota[((slotIndex % 10) + 10) % 10]);
    if (enabled.contains(due, Qt::CaseInsensitive)) return due;
    return enabled.at(int(splitmix64(quint64(slotIndex) ^ 0x5A5AULL) % quint64(enabled.size())));
}

bool wsprAutoTransmit(qint64 slotIndex, int percent, qint64 lastTxSlot, quint32 seed)
{
    percent = std::clamp(percent, 0, 50);
    if (percent == 0 || (lastTxSlot >= 0 && slotIndex == lastTxSlot + 1)) return false;
    // Slots straight after a transmission are not eligible, so the chance in the
    // others is raised to make the overall share come out at `percent`.
    const double chance = percent / double(100 - percent);
    const quint64 h = splitmix64(quint64(slotIndex) ^ (quint64(seed) << 1) ^ 0xA5A5A5A5ULL);
    return double(h % 100000ULL) < chance * 100000.0;
}

} // namespace artemiswspr
