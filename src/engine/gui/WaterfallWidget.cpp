#include "WaterfallWidget.h"
#include "HelpText.h"
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

namespace artemiswspr {

static constexpr int kMaxRows = 900;   // about 6 minutes, so three cycles
static constexpr double kViewLo = 1200.0, kViewHi = 1800.0;   // what the engine sends
static constexpr double kZoomLo = 1390.0, kZoomHi = 1610.0;
static constexpr int kMinPassband = 100;
static constexpr int kGrab = 8;        // how near an edge the mouse must be, in pixels
static constexpr qint64 kCycleMs = 120000;

// Colour scale, in dB relative to the noise floor. Signals turn red at about
// (0.46..0.54) of this range, i.e. roughly 6-7 dB above the floor.
static constexpr double kDbLo = -5.0;
static constexpr double kDbHi = 18.0;
static constexpr double kAvgAlpha = 0.35;   // weight of the newest spectrum

WaterfallWidget::WaterfallWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(180);
    setMouseTracking(true);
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
    m_rowMs.clear();
    m_labels.clear();
    m_avgPow.clear();
    m_haveData = false;
    update();
}

// Scroll down one line and return the new top line, creating the image if needed.
QRgb* WaterfallWidget::newRow(int w, double startHz, double binHz) {
    if (m_img.isNull() || m_img.width() != w) {
        m_img = QImage(w, kMaxRows, QImage::Format_RGB32);
        m_img.fill(Qt::black);
        m_rowMs.clear();
    }
    m_rowMs.prepend(m_testNow ? m_testNow : QDateTime::currentMSecsSinceEpoch());
    if (m_rowMs.size() > kMaxRows) m_rowMs.removeLast();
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

// ---- scale and passband ----

double WaterfallWidget::viewLo() const { return m_zoomed ? kZoomLo : kViewLo; }
double WaterfallWidget::viewHi() const { return m_zoomed ? kZoomHi : kViewHi; }

double WaterfallWidget::xForHz(double hz) const {
    return (hz - viewLo()) / (viewHi() - viewLo()) * width();
}

double WaterfallWidget::hzForX(double x) const {
    return viewLo() + x / std::max(1, width()) * (viewHi() - viewLo());
}

void WaterfallWidget::setPassband(int lowHz, int highHz) {
    if (m_drag != NoEdge) return;       // the hand on the edge wins
    m_lowHz = lowHz;
    m_highHz = highHz;
    update();
}

void WaterfallWidget::setZoomed(bool on) {
    m_zoomed = on;
    m_drag = NoEdge;
    update();
}

void WaterfallWidget::setDial(double hz) {
    m_dialHz = hz;
    update();
}

// An edge set beyond the view in Settings is drawn, and can be caught, at the border.
WaterfallWidget::Edge WaterfallWidget::edgeAt(const QPointF& pos) const {
    if (m_zoomed || pos.y() >= kScaleHeight) return NoEdge;
    const double lo = std::abs(pos.x() - std::clamp(xForHz(m_lowHz), 0.0, double(width())));
    const double hi = std::abs(pos.x() - std::clamp(xForHz(m_highHz), 0.0, double(width())));
    if (std::min(lo, hi) > kGrab) return NoEdge;
    return lo <= hi ? LowEdge : HighEdge;
}

// What is under the mouse: the passband, a decoded station, or a frequency.
QString WaterfallWidget::helpAt(const QPointF& pos) const {
    if (pos.y() < kScaleHeight) {
        const QString now = tr("Receive passband, %1 to %2 Hz.").arg(m_lowHz).arg(m_highHz);
        if (m_zoomed) return now + tr(" Turn off zoom to change it.");
        return (m_lowHz > 1400 || m_highHz < 1600
                    ? now + tr(" It is amber because it cuts into 1400 to 1600 Hz, where the stations are.") : now)
            + tr(" Drag either edge to change it; double-click for %1 to %2 Hz. It doesn't affect transmit.")
                  .arg(kDefaultLowHz).arg(kDefaultHighHz);
    }
    if (!m_haveData) return tr("The waterfall starts when the radio is connected. Newest at the top.");
    const double hz = hzForX(pos.x());
    QString where = tr("%1 Hz above the dial").arg(hz, 0, 'f', 0);
    if (m_dialHz > 0) where += tr(", %1 MHz").arg((m_dialHz + hz) / 1e6, 0, 'f', 6);
    const int row = int((pos.y() - kScaleHeight) / std::max(1, height() - kScaleHeight) * kMaxRows);
    if (row >= 0 && row < m_rowMs.size()) {
        const qint64 cycle = m_rowMs[row] / kCycleMs * kCycleMs;
        const Label* best = nullptr;
        for (const Label& l : m_labels)
            if (l.slotMs == cycle && std::abs(l.hz - hz) < 5 && (!best || std::abs(l.hz - hz) < std::abs(best->hz - hz)))
                best = &l;
        if (best)
            return tr("%1, in the %2 UTC cycle\n%3").arg(best->call,
                QDateTime::fromMSecsSinceEpoch(cycle, Qt::UTC).toString(QStringLiteral("HH:mm")), where);
    }
    if (m_pickable && hz >= 1403 && hz <= 1597) where += tr("\nClick to transmit here.");
    return where;
}

void WaterfallWidget::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || width() < 1) return;
    if (e->position().y() < kScaleHeight) {
        m_drag = edgeAt(e->position());
        m_beforeLow = m_lowHz;
        m_beforeHigh = m_highHz;
        return;
    }
    if (m_haveData) emit frequencyClicked(hzForX(e->position().x()));
}

void WaterfallWidget::mouseMoveEvent(QMouseEvent* e) {
    if (m_drag == NoEdge) {
        const bool edge = edgeAt(e->position()) != NoEdge;
        setCursor(edge ? Qt::SizeHorCursor : Qt::ArrowCursor);
        setHelp(this, helpAt(e->position()));
        return;
    }
    const int hz = int(std::lround(hzForX(e->position().x()) / 10.0)) * 10;
    if (m_drag == LowEdge) m_lowHz = std::clamp(hz, int(kViewLo), std::max(int(kViewLo), m_highHz - kMinPassband));
    else                   m_highHz = std::clamp(hz, std::min(int(kViewHi), m_lowHz + kMinPassband), int(kViewHi));
    QToolTip::showText(e->globalPosition().toPoint(),
                       m_drag == LowEdge ? tr("low %1 Hz").arg(m_lowHz) : tr("high %1 Hz").arg(m_highHz), this);
    update();
}

void WaterfallWidget::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || m_drag == NoEdge) return;
    m_drag = NoEdge;
    if (m_lowHz != m_beforeLow || m_highHz != m_beforeHigh) emit passbandChanged(m_lowHz, m_highHz);
}

void WaterfallWidget::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || e->position().y() >= kScaleHeight || m_zoomed) return;
    m_drag = NoEdge;
    m_lowHz = kDefaultLowHz;
    m_highHz = kDefaultHighHz;
    update();
    emit passbandChanged(m_lowHz, m_highHz);
}

void WaterfallWidget::paintScale(QPainter& p) {
    const QRect strip(0, 0, width(), kScaleHeight);
    p.fillRect(strip, QColor(24, 28, 34));
    p.setClipRect(strip);

    // Amber when it cuts into the window the stations are in.
    const bool cuts = m_lowHz > 1400 || m_highHz < 1600;
    const QColor shape = cuts ? QColor(255, 184, 0) : QColor(60, 220, 90);
    const double lo = std::clamp(xForHz(m_lowHz), 1.0, width() - 2.0);
    const double hi = std::clamp(xForHz(m_highHz), 1.0, width() - 2.0);
    const double slope = std::min(8.0, (hi - lo) / 3);
    const QPolygonF trapezoid({QPointF(lo, 17), QPointF(lo + slope, 4), QPointF(hi - slope, 4), QPointF(hi, 17)});
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(shape, 2));
    p.setBrush(QColor(shape.red(), shape.green(), shape.blue(), 60));
    p.drawPolygon(trapezoid);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(shape);
    p.drawText(QRectF(lo, 3, hi - lo, 14), Qt::AlignCenter, tr("%1 to %2 Hz").arg(m_lowHz).arg(m_highHz));

    p.setPen(QColor(110, 120, 130));
    for (int hz = (int(viewLo()) / 20 + 1) * 20; hz < viewHi(); hz += 20)
        p.drawLine(int(xForHz(hz)), 20, int(xForHz(hz)), 22);
    const int step = m_zoomed ? 50 : 100;
    for (int hz = (int(viewLo()) / step + 1) * step; hz < viewHi(); hz += step) {
        const int x = int(xForHz(hz));
        p.setPen(QColor(150, 160, 170));
        p.drawLine(x, 19, x, 24);
        p.setPen(QColor(200, 210, 220));
        p.drawText(QRect(x - 50, 24, 100, 15), Qt::AlignCenter,
                   m_dialHz > 0 ? QString::number((m_dialHz + hz) / 1e6, 'f', 5) : tr("%1 Hz").arg(hz));
    }
    p.setClipping(false);
}

// ---- cycles and stations ----

int WaterfallWidget::rowForTime(qint64 epochMs) const {
    if (m_rowMs.isEmpty() || epochMs > m_rowMs.first() || epochMs < m_rowMs.last()) return -1;
    const auto it = std::lower_bound(m_rowMs.begin(), m_rowMs.end(), epochMs, std::greater<qint64>());
    return int(it - m_rowMs.begin());
}

void WaterfallWidget::addLabel(const QDateTime& slotUtc, double hz, const QString& call) {
    if (hz < kViewLo || hz > kViewHi) return;
    m_labels.append({slotUtc.toMSecsSinceEpoch(), hz, call});
    while (m_labels.size() > 300) m_labels.removeFirst();
    update();
}

void WaterfallWidget::paintCycles(QPainter& p, const QRect& area) {
    if (m_rowMs.isEmpty()) return;
    const double perRow = double(area.height()) / kMaxRows;
    const QFontMetrics fm = p.fontMetrics();

    // A line where each cycle began, with its time. The cycle is above the line.
    for (qint64 t = m_rowMs.first() / kCycleMs * kCycleMs; t >= m_rowMs.last(); t -= kCycleMs) {
        const int row = rowForTime(t);
        if (row < 0) continue;
        const int y = area.top() + int(row * perRow);
        p.setPen(QColor(90, 210, 120, 150));
        p.drawLine(area.left(), y, area.right(), y);
        p.setPen(QColor(200, 210, 220));
        p.drawText(area.left() + 4, y - 3, QDateTime::fromMSecsSinceEpoch(t, Qt::UTC).toString(QStringLiteral("HH:mm")));
    }

    // Each station's call at the top of its trace, moved down a line where two would overlap.
    QList<Label> labels = m_labels;
    std::sort(labels.begin(), labels.end(), [](const Label& a, const Label& b) { return a.hz < b.hz; });
    QList<QRect> used;
    for (const Label& l : labels) {
        p.setPen(QColor(130, 245, 100));
        const int row = rowForTime(l.slotMs + 111000);      // a transmission lasts 111 s
        if (row < 0) continue;
        const int w = fm.horizontalAdvance(l.call) + 6;
        QRect box(int(xForHz(l.hz)) - w / 2, area.top() + int(row * perRow), w, fm.height());
        if (box.right() < area.left() || box.left() > area.right()) continue;
        box.moveLeft(std::clamp(box.left(), area.left(), std::max(area.left(), area.right() - w)));
        for (int tries = 0; tries < 6; ++tries) {
            const bool clash = std::any_of(used.begin(), used.end(), [&](const QRect& r) { return r.intersects(box); });
            if (!clash) break;
            box.translate(0, fm.height());
        }
        used.append(box);
        p.fillRect(box.adjusted(0, 1, 0, -1), QColor(130, 245, 100));
        p.drawLine(int(xForHz(l.hz)), box.bottom(), int(xForHz(l.hz)), box.bottom() + 5);
        p.setPen(Qt::black);
        p.drawText(box, Qt::AlignCenter, l.call);
    }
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
    paintScale(p);
    const QRect area = rect().adjusted(0, kScaleHeight, 0, 0);
    if (!m_haveData || m_img.isNull()) {
        p.setPen(QColor(120, 130, 140));
        p.drawText(area, Qt::AlignCenter, tr("waterfall — waiting for audio"));
        return;
    }
    p.setClipRect(area);

    // The part of the image in view, stretched across the widget.
    const QRectF source((viewLo() - m_startHz) / m_binHz, 0, (viewHi() - viewLo()) / m_binHz, m_img.height());
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(area), m_img, source);

    p.setPen(QPen(QColor(255, 255, 255, 70), 1, Qt::DashLine));
    for (double hz : {1400.0, 1500.0, 1600.0}) {
        const int x = int(xForHz(hz));
        p.drawLine(x, area.top(), x, area.bottom());
    }
    paintCycles(p, area);

    // Where we transmit: amber line, labelled at the bottom clear of the scale.
    if (m_txHz > viewLo() && m_txHz < viewHi()) {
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
