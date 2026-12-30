#pragma once
#include <QWidget>

class QTimer;

namespace artemiswspr {

// Shows where we are in the WSPR 2-minute (120 s) cycle, updated ~4x/second:
// a bar over 0..120 s with the on-air/decode window shaded, a moving marker,
// a big seconds readout, the phase (TX/RX window vs idle+decode), and a
// countdown to the next even-UTC-minute slot. Self-contained: it reads the
// clock itself, so it ticks whether or not a radio is connected.
class CycleIndicator : public QWidget {
    Q_OBJECT
public:
    explicit CycleIndicator(QWidget* parent = nullptr);
    QSize sizeHint() const override { return QSize(360, 92); }
    void setTransmitting(bool on) { m_tx = on; update(); }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QTimer* m_timer;
    bool m_tx = false;
};

} // namespace artemiswspr
