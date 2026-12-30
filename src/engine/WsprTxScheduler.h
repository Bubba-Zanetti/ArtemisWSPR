#pragma once
#include <QString>
#include <QStringList>
#include <QtGlobal>

// Which band to be on, and whether to transmit, in each 2-minute WSPR slot.
// Pure logic: no radio and no clock. slotIndex = floor(epochSeconds / 120).
namespace artemiswspr {

// Band hopping, following WSJT-X. Ten bands have a slot each in a worldwide
// 20-minute rota (160m at minute 0, 80m at 2, 60, 40, 30, 20, 17, 15, 12, then 10m
// at 18), so hopping stations are on the same band together. When the rota's band
// isn't in `enabled`, one of the enabled bands is chosen instead. Returns an empty
// string if `enabled` is empty.
QString wsprHopBand(qint64 slotIndex, const QStringList& enabled);

// Should a station that transmits by itself in about `percent` of slots transmit
// in this one? Never twice running (lastTxSlot = the last slot transmitted in, or
// negative), so `percent` is limited to 50. The choice is random but repeatable;
// `seed` keeps stations from all choosing the same slots.
bool wsprAutoTransmit(qint64 slotIndex, int percent, qint64 lastTxSlot, quint32 seed);

} // namespace artemiswspr
