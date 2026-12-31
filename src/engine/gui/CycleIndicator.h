#pragma once
#include <QWidget>

class QTimer;

namespace artemiswspr {

// Shows where we are in the WSPR 2-minute (120 s) cycle, updated ~4x/second:
// a bar over 0..120 s with the on-air/decode window shaded, a moving marker,
// a big seconds readout, the phase (TX/RX window vs idle+decode), and a
// countdown to the next even-UTC-minute slot. Self-contained: it reads the
// clock itself, so it ticks whether or not a radio is connected; without one it is
// grey and says so.
class CycleIndicator : public QWidget {
    Q_OBJECT
public:
    explicit CycleIndicator(QWidget* parent = nullptr);
    QSize sizeHint() const override { return QSize(360, 92); }
    void setTransmitting(bool on) { m_tx = on; update(); }
    // trying: Connect has been pressed, so don't ask for it.
    void setConnected(bool on, bool trying) { m_connected = on; m_trying = trying; update(); }
    bool isConnected() const { return m_connected; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QTimer* m_timer;
    bool m_tx = false;
    bool m_connected = false;
    bool m_trying = false;
};

} // namespace artemiswspr
