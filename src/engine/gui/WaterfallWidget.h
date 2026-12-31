#pragma once
#include <QWidget>
#include <QImage>
#include <QVector>
#include <QDateTime>
#include <QList>

namespace artemiswspr {

// A scrolling waterfall of the WSPR audio window. Each incoming spectrum row is
// drawn at the top and the image scrolls down. Colour is dB above the noise floor
// (median of the 1400-1600 Hz window): noise is blue, anything well clear of it is
// red. No calibration needed, and brightness doesn't depend on the strongest signal.
// Above it, a green shape on the frequency scale shows the receive passband; its edges
// can be dragged. Lines mark the two-minute cycles, and decoded stations are named.
class WaterfallWidget : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallWidget(QWidget* parent = nullptr);
    QSize sizeHint() const override { return QSize(420, 260); }

public slots:
    // magsDb[i] is the level at startHz + i*binHz.
    void addRow(const QVector<float>& magsDb, double startHz, double binHz);
    // A row of our own transmitted audio, drawn in amber instead of blue/red.
    void addTxRow(const QVector<float>& magsDb, double startHz, double binHz);
    // Mark where we transmit; hz <= 0 hides the marker.
    void setTxMarker(double hz, bool onAir);
    // The radio changed band: draw a line and start the averaging again.
    void markBreak();
    void clear();
    void setPassband(int lowHz, int highHz);
    void setZoomed(bool on);        // only the 1400-1600 Hz WSPR window
    void setPickable(bool on) { m_pickable = on; }   // a click chooses the transmit frequency
    void setDial(double hz);        // for the radio frequencies on the scale
    // Name a decoded station: hz above the dial, in the cycle that began at slotUtc.
    void addLabel(const QDateTime& slotUtc, double hz, const QString& call);

public:
    static constexpr int kScaleHeight = 40;
    static constexpr int kDefaultLowHz = 1300, kDefaultHighHz = 1700;
    double xForHz(double hz) const;
    double hzForX(double x) const;
    QString helpAt(const QPointF& pos) const;
    void setClockForTest(qint64 epochMs) { m_testNow = epochMs; }

signals:
    // Once, when a dragged edge is released, or on a double-click that restores the default.
    void passbandChanged(int lowHz, int highHz);
    void frequencyClicked(double hz);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;

private:
    enum Edge { NoEdge, LowEdge, HighEdge };
    struct Label { qint64 slotMs; double hz; QString call; };
    Edge edgeAt(const QPointF& pos) const;
    double viewLo() const;
    double viewHi() const;
    int rowForTime(qint64 epochMs) const;   // -1 = scrolled away, or before we started
    void paintScale(QPainter& p);
    void paintCycles(QPainter& p, const QRect& area);
    QRgb* newRow(int w, double startHz, double binHz);
    QRgb colour(double t) const;    // t in [0,1] -> palette
    QImage m_img;                   // width = bins, grows downward
    double m_startHz = 0;
    double m_binHz = 0;
    QVector<QRgb> m_palette;        // 256 entries
    QVector<double> m_avgPow;       // running per-bin power average (calms noise)
    double m_txHz = 0;
    bool m_txOnAir = false;
    bool m_haveData = false;
    QList<qint64> m_rowMs;          // when each line was drawn, newest first
    QList<Label> m_labels;
    int m_lowHz = kDefaultLowHz, m_highHz = kDefaultHighHz;
    int m_beforeLow = 0, m_beforeHigh = 0;  // when the drag began
    Edge m_drag = NoEdge;
    bool m_zoomed = false;
    bool m_pickable = true;
    double m_dialHz = 0;
    qint64 m_testNow = 0;
};

} // namespace artemiswspr
