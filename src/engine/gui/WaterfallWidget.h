#pragma once
#include <QWidget>
#include <QImage>
#include <QVector>

namespace artemiswspr {

// A scrolling waterfall of the WSPR audio window. Each incoming spectrum row is
// drawn at the top and the image scrolls down. Colour is dB above the noise floor
// (median of the 1400-1600 Hz window): noise is blue, anything well clear of it is
// red. No calibration needed, and brightness doesn't depend on the strongest signal.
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

signals:
    void frequencyClicked(double hz);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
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
};

} // namespace artemiswspr
