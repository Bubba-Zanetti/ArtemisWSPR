#include "WaterfallWidget.h"
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace artemiswspr {

static constexpr int kMaxRows = 300;   // history depth in pixels

// Colour scale, in dB relative to the noise floor. Signals turn red at about
// (0.46..0.54) of this range, i.e. roughly 6-7 dB above the floor.
static constexpr double kDbLo = -5.0;
static constexpr double kDbHi = 18.0;
static constexpr double kAvgAlpha = 0.35;   // weight of the newest spectrum

WaterfallWidget::WaterfallWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(140);
    setAttribute(Qt::WA_OpaquePaintEvent);

    // Build a palette: black -> blue for noise, then a quick change to red for signals.
    m_palette.resize(256);
    auto lerp = [](int a, int b, double t) { return int(a + (b - a) * t + 0.5); };
    struct Stop { double p; int r, g, b; };
    const Stop stops[] = {
        {0.00,   0,   0,  12},
        {0.24,   0,  18,  70},
        {0.46,  20,  80, 170},
        {0.54, 190,  20,  30},
        {1.00, 255,  40,  40},
    };
    const int n = int(sizeof(stops) / sizeof(stops[0]));
    for (int i = 0; i < 256; ++i) {
        double p = i / 255.0;
        int s = 0;
        while (s < n - 2 && p > stops[s + 1].p) ++s;
        double span = stops[s + 1].p - stops[s].p;
        double t = span > 0 ? (p - stops[s].p) / span : 0.0;
        m_palette[i] = qRgb(lerp(stops[s].r, stops[s + 1].r, t),
                            lerp(stops[s].g, stops[s + 1].g, t),
                            lerp(stops[s].b, stops[s + 1].b, t));
    }
}

QRgb WaterfallWidget::colour(double t) const {
    int idx = int(std::clamp(t, 0.0, 1.0) * 255.0 + 0.5);
    return m_palette[idx];
}

void WaterfallWidget::clear() {
    m_img = QImage();
    m_avgPow.clear();
    m_haveData = false;
    update();
}

// Scroll down one line and return the new top line, creating the image if needed.
QRgb* WaterfallWidget::newRow(int w, double startHz, double binHz) {
    if (m_img.isNull() || m_img.width() != w) {
        m_img = QImage(w, kMaxRows, QImage::Format_RGB32);
        m_img.fill(Qt::black);
    }
    m_startHz = startHz;
    m_binHz = binHz;
    m_haveData = true;
    std::memmove(m_img.scanLine(1), m_img.scanLine(0),
                 size_t(m_img.bytesPerLine()) * (kMaxRows - 1));
    return reinterpret_cast<QRgb*>(m_img.scanLine(0));
}

void WaterfallWidget::addTxRow(const QVector<float>& magsDb, double startHz, double binHz) {
    if (magsDb.isEmpty()) return;
    m_avgPow.clear();            // receive averaging starts afresh afterwards
    const float peak = *std::max_element(magsDb.begin(), magsDb.end());
    QRgb* top = newRow(int(magsDb.size()), startHz, binHz);
    for (int x = 0; x < magsDb.size(); ++x) {
        // There is no noise in our own audio, so scale down from the peak.
        const double t = peak < 0.0f ? 0.0
            : std::clamp((magsDb[x] - peak + 30.0) / 30.0, 0.0, 1.0);
        top[x] = qRgb(20 + int(235 * t), 14 + int(170 * t), 0);
    }
    update();
}

void WaterfallWidget::markBreak() {
    m_avgPow.clear();
    if (!m_haveData || m_img.isNull()) return;
    const int w = m_img.width();
    for (int i = 0; i < 2; ++i) {
        QRgb* top = newRow(w, m_startHz, m_binHz);
        std::fill(top, top + w, qRgb(150, 160, 170));
    }
    update();
}

void WaterfallWidget::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !m_haveData || width() < 1) return;
    emit frequencyClicked(m_startHz + e->position().x() / width() * m_binHz * m_img.width());
}

void WaterfallWidget::setTxMarker(double hz, bool onAir) {
    m_txHz = hz;
    m_txOnAir = onAir;
    update();
}

void WaterfallWidget::addRow(const QVector<float>& magsDb, double startHz, double binHz) {
    if (magsDb.isEmpty()) return;
    const int w = magsDb.size();

    // Average power over the last few spectra, then across 3 bins (~4 Hz, still
    // narrower than a WSPR signal). A raw FFT bin of noise swings by 10 dB or more.
    const bool fresh = m_avgPow.size() != w;
    if (fresh) m_avgPow.resize(w);
    for (int x = 0; x < w; ++x) {
        const double pw = std::pow(10.0, magsDb[x] / 10.0);
        m_avgPow[x] = fresh ? pw : m_avgPow[x] + kAvgAlpha * (pw - m_avgPow[x]);
    }
    std::vector<double> db(static_cast<std::size_t>(w));
    std::vector<double> inWindow;
    for (int x = 0; x < w; ++x) {
        const int a = std::max(0, x - 1), b = std::min(w - 1, x + 1);
        double sum = 0;
        for (int k = a; k <= b; ++k) sum += m_avgPow[k];
        db[x] = 10.0 * std::log10(sum / (b - a + 1) + 1e-20);
        const double hz = startHz + x * binHz;
        if (hz >= 1400.0 && hz <= 1600.0) inWindow.push_back(db[x]);
    }
    // Median = noise floor: a few stations occupy too few bins to move it.
    std::vector<double>& ref = inWindow.empty() ? db : inWindow;
    std::vector<double> sorted = ref;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
    const double floorDb = sorted[sorted.size() / 2];

    QRgb* top = newRow(w, startHz, binHz);
    for (int x = 0; x < w; ++x) {
        const double t = (db[x] - floorDb - kDbLo) / (kDbHi - kDbLo);
        top[x] = colour(t);
    }
    update();
}

void WaterfallWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    if (!m_haveData || m_img.isNull()) {
        p.setPen(QColor(120, 130, 140));
        p.drawText(rect(), Qt::AlignCenter, tr("waterfall — waiting for audio"));
        return;
    }

    // Stretch the image across the widget. Draw frequency gridlines at the
    // WSPR window edges (1500 Hz centre, +/- 100 Hz band).
    QRect area = rect();
    p.drawImage(area, m_img);

    const double endHz = m_startHz + m_binHz * m_img.width();
    auto xForHz = [&](double hz) {
        return area.left() + (hz - m_startHz) / (endHz - m_startHz) * area.width();
    };
    p.setPen(QPen(QColor(255, 255, 255, 70), 1, Qt::DashLine));
    for (double hz : {1400.0, 1500.0, 1600.0}) {
        if (hz < m_startHz || hz > endHz) continue;
        int x = int(xForHz(hz));
        p.drawLine(x, area.top(), x, area.bottom());
        p.setPen(QColor(200, 210, 220));
        p.drawText(x + 3, area.top() + 14, QString::number(int(hz)) + " Hz");
        p.setPen(QPen(QColor(255, 255, 255, 70), 1, Qt::DashLine));
    }

    // Where we transmit: amber line, labelled at the bottom clear of the scale.
    if (m_txHz > m_startHz && m_txHz < endHz) {
        const QColor amber(255, 184, 0);
        const int x = int(xForHz(m_txHz));
        p.setPen(QPen(amber, 2, m_txOnAir ? Qt::SolidLine : Qt::DotLine));
        p.drawLine(x, area.bottom() - 22, x, area.bottom());
        p.setPen(amber);
        p.drawText(x + 5, area.bottom() - 6,
                   m_txOnAir ? tr("TRANSMITTING %1 Hz").arg(int(m_txHz))
                             : tr("TX here (%1 Hz)").arg(int(m_txHz)));
    }
}

} // namespace artemiswspr
