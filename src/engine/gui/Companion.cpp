#include "Companion.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QSystemTrayIcon>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

namespace artemiswspr {

static constexpr double kSlotSec = 120.0;
static constexpr int kMiniDecodes = 4;

static double secondsInto(qint64 epochMs) { return double(epochMs % 120000) / 1000.0; }

QColor companionColour(CompanionState::Radio radio)
{
    switch (radio) {
    case CompanionState::Receiving:    return QColor(0x22, 0xa8, 0x55);
    case CompanionState::Transmitting: return QColor(0xe0, 0x24, 0x24);
    case CompanionState::Tuning:       return QColor(0xff, 0xb8, 0x00);
    default:                           return QColor(0x8a, 0x92, 0x9e);
    }
}

// The shape differs as well as the colour: arrow down = receiving, up = transmitting.
QIcon companionIcon(CompanionState::Radio radio)
{
    QIcon icon;
    for (const int size : {16, 20, 24, 32, 48}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(size / 32.0, size / 32.0);
        const QColor c = companionColour(radio);
        if (radio == CompanionState::NotConnected) {
            p.setPen(QPen(c, 5));
            p.drawEllipse(QRectF(4, 4, 24, 24));
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawEllipse(QRectF(1, 1, 30, 30));
            p.setBrush(radio == CompanionState::Tuning ? Qt::black : Qt::white);
            if (radio == CompanionState::Receiving)
                p.drawPolygon(QPolygonF({QPointF(8, 11), QPointF(24, 11), QPointF(16, 25)}));
            else if (radio == CompanionState::Transmitting)
                p.drawPolygon(QPolygonF({QPointF(8, 21), QPointF(24, 21), QPointF(16, 7)}));
            else
                p.drawRect(QRectF(8, 13, 16, 6));
        }
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

static QString stateText(const CompanionState& s)
{
    switch (s.radio) {
    case CompanionState::Receiving:    return s.txEnabled ? QObject::tr("Receiving, TX enabled") : QObject::tr("Receiving");
    case CompanionState::Transmitting: return QObject::tr("TRANSMITTING");
    case CompanionState::Tuning:       return QObject::tr("TUNING");
    default:                           return QObject::tr("Not connected");
    }
}

static QString decodeText(const CompanionState::Decode& d)
{
    QString t = QObject::tr("%1  %2 dB").arg(d.call).arg(d.snr);
    if (d.km >= 0) t += QObject::tr("  %1 km").arg(d.km);
    return t;
}

QString companionTooltip(const CompanionState& s, double secondsIntoSlot)
{
    QStringList lines{QObject::tr("ArtemisWSPR %1").arg(s.band), stateText(s)};
    if (s.radio != CompanionState::NotConnected) {
        // To the nearest 10 s, so that an open tooltip isn't redrawn every second.
        lines << QObject::tr("%1 s left in the slot").arg(int(std::ceil((kSlotSec - secondsIntoSlot) / 10.0)) * 10);
        if (!s.decodes.isEmpty()) lines << QObject::tr("Last: %1").arg(decodeText(s.decodes.first()));
        lines << QObject::tr("%1 decoded in the last hour").arg(s.decodes.size());
    }
    return lines.join(QLatin1Char('\n')).left(127);
}

QString dxAlertText(const QList<CompanionState::Decode>& fresh, int minKm, QSet<QString>& told)
{
    const CompanionState::Decode* best = nullptr;
    for (const auto& d : fresh) {
        if (d.km < minKm || d.km < 0) continue;
        const QString key = d.call + QLatin1Char(' ') + d.band;
        if (told.contains(key)) continue;
        told.insert(key);
        if (!best || d.km > best->km) best = &d;
    }
    return best ? QObject::tr("%1 on %2: %3 km, %4 dB").arg(best->call, best->band).arg(best->km).arg(best->snr) : QString();
}

// ---- mini window ----

MiniWindow::MiniWindow(QMenu* menu)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint), m_menu(menu)
{
    setWindowTitle(tr("ArtemisWSPR mini window"));
    setAttribute(Qt::WA_ShowWithoutActivating);     // appearing must not take the keyboard
    setAttribute(Qt::WA_QuitOnClose, false);
    setFixedSize(276, 156);
    setToolTip(tr("Drag to move. Double-click for the full window. Right-click for more."));

    const QString flat = QStringLiteral("QPushButton{color:#c8d0da;background:#2a313b;border:1px solid #46505e;"
                                        "border-radius:3px;font-size:11px;} QPushButton:hover{background:#3a4452;}");
    auto* close = new QPushButton(QStringLiteral("\u00d7"), this);
    close->setGeometry(250, 6, 20, 20);
    close->setStyleSheet(flat);
    close->setToolTip(tr("Hide until the next time you minimize"));
    close->setAccessibleName(tr("Hide the mini window"));
    connect(close, &QPushButton::clicked, this, &QWidget::hide);
    auto* open = new QPushButton(tr("Open"), this);
    open->setGeometry(204, 6, 42, 20);
    open->setStyleSheet(flat);
    connect(open, &QPushButton::clicked, this, &MiniWindow::openRequested);
    m_stop = new QPushButton(this);
    m_stop->setGeometry(188, 50, 82, 22);
    m_stop->setStyleSheet(QStringLiteral("QPushButton{color:white;background:#b00020;border:none;border-radius:3px;"
                                         "font-size:11px;font-weight:bold;} QPushButton:hover{background:#d01030;}"));
    m_stop->hide();
    connect(m_stop, &QPushButton::clicked, this, &MiniWindow::disableTxRequested);
    for (QPushButton* b : {close, open, m_stop}) b->setCursor(Qt::ArrowCursor);
}

void MiniWindow::setState(const CompanionState& s)
{
    m_state = s;
    const bool onAir = s.radio == CompanionState::Transmitting || s.radio == CompanionState::Tuning;
    m_stop->setText(onAir ? tr("STOP TX") : tr("Disable TX"));
    m_stop->setVisible(onAir || s.txEnabled);
    update();
}

void MiniWindow::showInPlace()
{
    const QPoint saved = QSettings().value(QStringLiteral("mini/pos"), QPoint(-100000, 0)).toPoint();
    const QRect box(saved, size());
    bool onScreen = false;
    for (const QScreen* s : QGuiApplication::screens()) onScreen |= s->availableGeometry().contains(box);
    if (!onScreen) {
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
        move(area.right() - width() - 12, area.bottom() - height() - 12);
    } else {
        move(saved);
    }
    show();
}

void MiniWindow::paintEvent(QPaintEvent*)
{
    const double t = secondsInto(m_testNow ? m_testNow : QDateTime::currentMSecsSinceEpoch());
    const bool connected = m_state.radio != CompanionState::NotConnected;
    const bool onAir = m_state.radio == CompanionState::Transmitting || m_state.radio == CompanionState::Tuning;
    const QColor c = companionColour(m_state.radio), dim(0x8a, 0x92, 0x9e), bright(0xe6, 0xea, 0xf0);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor(0x16, 0x1b, 0x22));
    p.setPen(QPen(onAir ? c : QColor(0x46, 0x50, 0x5e), onAir ? 3 : 1));
    p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));

    auto font = [&](int px, bool bold) {
        QFont f = this->font();
        f.setPixelSize(px);
        f.setBold(bold);
        p.setFont(f);
    };

    // The slot, as a ring that fills once in two minutes.
    const QRectF ring(12, 12, 52, 52);
    p.setPen(QPen(QColor(0x33, 0x3b, 0x47), 6));
    p.drawEllipse(ring);
    p.setPen(QPen(c, 6, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(ring, 90 * 16, -int(t / kSlotSec * 360 * 16));
    font(13, true);
    p.setPen(connected ? bright : dim);
    const int whole = int(t);
    p.drawText(ring, Qt::AlignCenter, QStringLiteral("%1:%2").arg(whole / 60).arg(whole % 60, 2, 10, QLatin1Char('0')));

    font(16, true);
    p.drawText(QRect(76, 6, 126, 22), Qt::AlignLeft | Qt::AlignVCenter,
               m_state.hopping ? tr("%1 hop").arg(m_state.band) : m_state.band);
    font(12, false);
    p.setPen(connected ? bright : dim);
    p.drawText(QRect(76, 29, 194, 18), Qt::AlignLeft | Qt::AlignVCenter, m_state.frequency);

    // TX light: lit on the air, an outline when transmit is enabled, dim when off.
    p.setPen(QPen(onAir ? c : m_state.txEnabled ? QColor(0xff, 0xb8, 0x00) : QColor(0x46, 0x50, 0x5e), 2));
    p.setBrush(onAir ? QBrush(c) : QBrush(Qt::NoBrush));
    p.drawEllipse(QRectF(78, 55, 11, 11));
    p.setBrush(Qt::NoBrush);
    font(12, onAir);
    p.setPen(onAir ? c.lighter(130) : connected ? bright : dim);
    p.drawText(QRect(95, 51, 92, 20), Qt::AlignLeft | Qt::AlignVCenter,
               onAir || !connected ? stateText(m_state) : m_state.txEnabled ? tr("TX enabled") : tr("TX off"));

    p.setPen(QColor(0x33, 0x3b, 0x47));
    p.drawLine(8, 78, width() - 8, 78);
    font(12, false);
    if (m_state.decodes.isEmpty()) {
        p.setPen(dim);
        p.drawText(QRect(10, 80, width() - 20, 70), Qt::AlignCenter,
                   connected ? tr("No stations decoded yet") : tr("Open the full window to connect"));
        return;
    }
    for (int i = 0; i < std::min<int>(kMiniDecodes, int(m_state.decodes.size())); ++i) {
        const auto& d = m_state.decodes[i];
        const int y = 81 + i * 18;
        p.setPen(dim);
        p.drawText(QRect(10, y, 38, 18), Qt::AlignVCenter, d.slotUtc.toString(QStringLiteral("HH:mm")));
        p.setPen(bright);
        p.drawText(QRect(50, y, 98, 18), Qt::AlignVCenter, p.fontMetrics().elidedText(d.call, Qt::ElideRight, 96));
        p.drawText(QRect(146, y, 50, 18), Qt::AlignRight | Qt::AlignVCenter, tr("%1 dB").arg(d.snr));
        if (d.km >= 0)
            p.drawText(QRect(196, y, 70, 18), Qt::AlignRight | Qt::AlignVCenter, tr("%1 km").arg(d.km));
    }
}

void MiniWindow::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return;
    m_grab = e->globalPosition().toPoint() - pos();
    m_dragging = true;
}

void MiniWindow::mouseMoveEvent(QMouseEvent* e)
{
    if (m_dragging) move(e->globalPosition().toPoint() - m_grab);
}

void MiniWindow::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || !m_dragging) return;
    m_dragging = false;
    QSettings().setValue(QStringLiteral("mini/pos"), pos());
}

void MiniWindow::mouseDoubleClickEvent(QMouseEvent* e)
{
    m_dragging = false;
    if (e->button() == Qt::LeftButton) emit openRequested();
}

void MiniWindow::contextMenuEvent(QContextMenuEvent* e) { m_menu->popup(e->globalPos()); }

// ---- tray, taskbar ----

Companion::Companion(QWidget* mainWindow) : QObject(mainWindow), m_main(mainWindow)
{
    m_menu = new QMenu(mainWindow);
    connect(m_menu->addAction(tr("Show window")), &QAction::triggered, this, &Companion::openRequested);
    m_showMini = m_menu->addAction(tr("Mini window when minimized"));
    m_showMini->setCheckable(true);
    m_menu->addSeparator();
    m_disableTx = m_menu->addAction(tr("Disable TX"));
    connect(m_disableTx, &QAction::triggered, this, &Companion::disableTxRequested);
    m_hop = m_menu->addAction(tr("Hop between bands"));
    m_hop->setCheckable(true);
    connect(m_hop, &QAction::triggered, this, &Companion::hopRequested);
    m_menu->addSeparator();
    connect(m_menu->addAction(tr("Quit")), &QAction::triggered, this, &Companion::quitRequested);

    m_tray = new QSystemTrayIcon(this);
    m_tray->setContextMenu(m_menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason why) {
        if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick) emit openRequested();
    });
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, &Companion::openRequested);

    m_mini = new MiniWindow(m_menu);
    connect(m_mini, &MiniWindow::openRequested, this, &Companion::openRequested);
    connect(m_mini, &MiniWindow::disableTxRequested, this, &Companion::disableTxRequested);
    connect(m_showMini, &QAction::triggered, this, [this](bool on) {
        m_prefs.mini = on;
        setMinimized(m_minimized);
        emit prefsChanged();
    });
}

Companion::~Companion()
{
    stop();
    delete m_mini;                  // has no parent: Windows hides a minimized window's children
#ifdef Q_OS_WIN
    if (m_taskbar) static_cast<ITaskbarList3*>(m_taskbar)->Release();
#endif
}

void Companion::start()
{
    if (m_started) return;
    m_started = true;
#ifdef Q_OS_WIN
    ITaskbarList3* bar = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&bar)))) {
        if (SUCCEEDED(bar->HrInit())) m_taskbar = bar;
        else bar->Release();
    }
#endif
    setState(m_state);
    m_tray->show();
}

void Companion::stop()
{
    if (!m_started) return;
    m_started = false;
    m_tray->hide();
    m_mini->hide();
}

void Companion::setPrefs(const CompanionPrefs& p)
{
    m_prefs = p;
    m_showMini->setChecked(p.mini);
    setMinimized(m_minimized);
}

void Companion::setMinimized(bool on)
{
    const bool was = m_mini->isVisible();
    m_minimized = on;
    const bool want = m_started && on && m_prefs.mini;
    if (want && !was) m_mini->showInPlace();
    else if (!want && was) m_mini->hide();
}

void Companion::setState(const CompanionState& s)
{
    m_state = s;
    m_disableTx->setEnabled(s.txEnabled || s.radio == CompanionState::Transmitting || s.radio == CompanionState::Tuning);
    m_hop->setChecked(s.hopping);
    m_hop->setEnabled(s.canHop);
    if (m_iconFor != s.radio) {
        m_iconFor = s.radio;
        m_tray->setIcon(companionIcon(s.radio));
    }
    const QString tip = companionTooltip(s, secondsInto(QDateTime::currentMSecsSinceEpoch()));
    if (tip != m_tray->toolTip()) m_tray->setToolTip(tip);
    m_mini->setState(s);
    if (m_started) showTaskbar();
}

// Windows gives the bar three colours: green, yellow (paused) and red (error).
void Companion::showTaskbar()
{
#ifdef Q_OS_WIN
    if (!m_taskbar) return;
    auto* bar = static_cast<ITaskbarList3*>(m_taskbar);
    const HWND w = reinterpret_cast<HWND>(m_main->winId());
    if (m_state.radio == CompanionState::NotConnected) {
        bar->SetProgressState(w, TBPF_NOPROGRESS);
        return;
    }
    bar->SetProgressValue(w, ULONGLONG(secondsInto(QDateTime::currentMSecsSinceEpoch()) * 10), ULONGLONG(kSlotSec * 10));
    bar->SetProgressState(w, m_state.radio == CompanionState::Transmitting ? TBPF_ERROR
                           : m_state.radio == CompanionState::Tuning ? TBPF_PAUSED : TBPF_NORMAL);
#endif
}

void Companion::announce(const QList<CompanionState::Decode>& fresh)
{
    if (!m_prefs.dxAlert) return;
    const QString text = dxAlertText(fresh, m_prefs.dxKm, m_told);
    if (!text.isEmpty() && m_started) m_tray->showMessage(tr("New DX"), text, companionIcon(CompanionState::Receiving), 8000);
}

} // namespace artemiswspr
