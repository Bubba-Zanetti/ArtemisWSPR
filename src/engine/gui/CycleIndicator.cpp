#include "CycleIndicator.h"

#include <QTimer>
#include <QPainter>
#include <QDateTime>

#include <cmath>

namespace artemiswspr {

// WSPR transmission: ~1 s lead-in (DT), then 162 symbols * 8192/12000 s =
// 110.6 s of signal, ending ~111.6 s into the 120 s cycle. The rest is dead
// air used to run the decoder.
static constexpr double kCycle = 120.0;
static constexpr double kTxStart = 1.0;
static constexpr double kTxEnd = 1.0 + 162.0 * 8192.0 / 12000.0; // ~111.59

CycleIndicator::CycleIndicator(QWidget* parent) : QWidget(parent)
{
    m_timer = new QTimer(this);
    m_timer->setInterval(250);
    connect(m_timer, &QTimer::timeout, this, [this]{ update(); });
    m_timer->start();
}

void CycleIndicator::paintEvent(QPaintEvent*)
{
    const double ms = double(QDateTime::currentMSecsSinceEpoch());
    const double secInCycle = std::fmod(ms / 1000.0, kCycle);
    const double toNext = kCycle - secInCycle;
    const bool inWindow = (secInCycle >= kTxStart && secInCycle <= kTxEnd);

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRect r = rect().adjusted(12, 10, -12, -10);
    const QColor grey(0x6b, 0x72, 0x80);
    const QColor text = m_connected ? palette().color(QPalette::WindowText) : grey;   // readable in light and dark themes

    // Big seconds readout + phase text.
    QFont big = font(); big.setPointSizeF(font().pointSizeF() + 10); big.setBold(true);
    p.setFont(big);
    const QString sec = QString::asprintf("%02d:%02d",
        int(secInCycle) / 60, int(secInCycle) % 60);
    p.setPen(text);
    QRect top(r.left(), r.top(), r.width(), 34);
    p.drawText(top, Qt::AlignLeft | Qt::AlignVCenter, sec + "  / 02:00");

    QFont sm = font(); sm.setPointSizeF(font().pointSizeF());
    p.setFont(sm);
    const QString phase = !m_connected ? QStringLiteral("not connected")
                        : m_tx ? QStringLiteral("TRANSMITTING")
                        : inWindow ? QStringLiteral("RX window")
                                   : QStringLiteral("idle / decoding");
    p.setPen(text);
    p.drawText(top, Qt::AlignHCenter | Qt::AlignVCenter,
               QDateTime::currentDateTimeUtc().toString(QStringLiteral("HH:mm:ss 'UTC'")));
    p.setPen(!m_connected ? grey : m_tx ? QColor(0xff, 0xb8, 0x00)
                  : inWindow ? QColor(0x16, 0xa3, 0x4a) : QColor(0x6b, 0x72, 0x80));
    p.drawText(top, Qt::AlignRight | Qt::AlignVCenter, phase);

    // The 120 s bar.
    QRect bar(r.left(), r.top() + 44, r.width(), 18);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xe5, 0xe7, 0xeb));
    p.drawRoundedRect(bar, 5, 5);

    auto xAt = [&](double s) {
        return bar.left() + int(bar.width() * (s / kCycle));
    };

    // Shade the on-air/decode window.
    QRect win(xAt(kTxStart), bar.top(), xAt(kTxEnd) - xAt(kTxStart), bar.height());
    p.setBrush(QColor(0xe8, 0xf0, 0xfe));
    if (m_connected) p.drawRect(win);

    // Progress fill up to now.
    QRect fill(bar.left(), bar.top(), xAt(secInCycle) - bar.left(), bar.height());
    p.setBrush(!m_connected ? QColor(0xc3, 0xc8, 0xd0) : m_tx ? QColor(0xff, 0xb8, 0x00)
                    : inWindow ? QColor(0x22, 0x63, 0xeb) : QColor(0x9c, 0xa3, 0xaf));
    p.setClipRect(bar.adjusted(0, 0, 0, 0));
    p.drawRoundedRect(QRect(bar.left(), bar.top(), fill.width(), bar.height()), 5, 5);
    p.setClipping(false);

    if (!m_connected) {
        p.setPen(QColor(0x1f, 0x29, 0x37));
        const QString full = QStringLiteral("Radio not connected. The time slot is running from this PC's clock.")
            + (m_trying ? QString() : QStringLiteral(" Press Connect to continue."));
        const bool fits = p.fontMetrics().horizontalAdvance(full) + 12 < bar.width();
        p.drawText(bar, Qt::AlignCenter, fits ? full
            : m_trying ? QStringLiteral("Radio not connected. PC clock running.")
                       : QStringLiteral("PC clock running. Press Connect to continue."));
    }

    // Marker line at now.
    p.setPen(QPen(QColor(0x2b, 0x34, 0x40), 2));
    if (m_connected) p.drawLine(xAt(secInCycle), bar.top() - 3, xAt(secInCycle), bar.bottom() + 3);

    // Countdown to next slot.
    p.setPen(QColor(0x6b, 0x72, 0x80));
    QRect bottom(r.left(), bar.bottom() + 5, r.width(), 16);
    p.drawText(bottom, Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("next slot in %1 s").arg(int(toNext + 0.5)));
    p.drawText(bottom, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("0s        60s        120s"));
}

} // namespace artemiswspr
