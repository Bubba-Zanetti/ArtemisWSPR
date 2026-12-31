#include "MainWindow.h"
#include "AboutDialog.h"
#include "BugReport.h"
#include "DebugLog.h"
#include "HelpText.h"
#include "WaterfallWidget.h"
#include "CycleIndicator.h"
#include "SettingsDialog.h"
#include "SpotDbPanel.h"
#include "WsprRxEngine.h"
#include "WsprBands.h"
#include "WsprMessage.h"
#include "WsprTxEngine.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QProcess>
#include <QShortcut>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QSysInfo>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QToolBar>
#include <QStatusBar>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QGroupBox>
#include <QThread>
#include <QSettings>
#include <QFile>
#include <QTextStream>
#include <QDir>
#include <QDateTime>
#include <QCloseEvent>
#include <QSpinBox>
#include <QMessageBox>
#include <QDockWidget>
#include <QToolButton>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QAbstractItemView>
#include <QScreen>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace artemiswspr {

static constexpr int kSpotPanelWidth = 640;

// Shows each band's dial frequency at the right of the open list. The item text stays
// just the band name, which the rest of the window relies on.
class BandDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    static QString frequency(const QModelIndex& i) {
        return tr("%1 MHz").arg(wsprDialForBand(i.data().toString()) / 1e6, 0, 'f', 4);
    }
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override {
        QStyledItemDelegate::paint(p, o, i);
        p->save();
        p->setFont(o.font);
        p->setPen(o.palette.color(QPalette::Text));
        p->drawText(o.rect.adjusted(0, 0, -10, 0), Qt::AlignRight | Qt::AlignVCenter, frequency(i));
        p->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex& i) const override {
        return QStyledItemDelegate::sizeHint(o, i) + QSize(o.fontMetrics.horizontalAdvance(frequency(i)) + 30, 0);
    }
};

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    m_companion = new Companion(this);
    buildUi();
    loadSettings();
    connect(m_companion, &Companion::openRequested, this, &MainWindow::bringToFront);
    connect(m_companion, &Companion::disableTxRequested, this, [this] {
        if (m_txState != WsprRxEngine::TxOff) onTxEnableClicked();     // then it only turns transmit off
    });
    connect(m_companion, &Companion::hopRequested, this, [this](bool on) {
        if (m_hop->isEnabled()) m_hop->setChecked(on);
        updateCompanion();                      // the tick must show what really happened
    });
    connect(m_companion, &Companion::quitRequested, this, &QWidget::close);
    connect(m_companion, &Companion::prefsChanged, this, &MainWindow::saveSettings);
    auto* second = new QTimer(this);
    connect(second, &QTimer::timeout, this, &MainWindow::updateCompanion);
    second->start(1000);
    updateFrequencyTitle();
    onLogLine(tr("ArtemisWSPR version %1").arg(QCoreApplication::applicationVersion()));
    applyDebugLog();
    connect(new QShortcut(QKeySequence::HelpContents, this), &QShortcut::activated, this, [this] { showQuickStart(this); });
    if (m_call->text().isEmpty() || m_cfg.radioHost.isEmpty()) onLogLine(tr("New here? Press F1 for the quick start guide."));
    finishHelp(this);
}

void MainWindow::updateFrequencyTitle() {
    const double dial = wsprDialForBand(m_band->currentText());
    auto mhz = [](double hz) { return QString::number(hz / 1e6, 'f', 4); };
    m_wfBox->setTitle(tr("WSPR window — %1 — dial %2 MHz USB — signals %3 to %4 MHz")
        .arg(m_band->currentText(), mhz(dial), mhz(dial + 1400.0), mhz(dial + 1600.0)));
    m_waterfall->setDial(dial);
}

MainWindow::~MainWindow() { stopEngine(); }

void MainWindow::buildUi() {
    setWindowTitle(QStringLiteral("ArtemisWSPR  v") + QCoreApplication::applicationVersion());
    resize(960, 720);

    // --- top toolbar ---
    auto* tb = addToolBar(tr("Main"));
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    m_connDot = new QLabel(QStringLiteral("\u25CF"), this);   // ●
    m_connDot->setStyleSheet(QStringLiteral("color:#b33; font-size:16px;"));
    tb->addWidget(m_connDot);

    m_connect = new QPushButton(tr("Connect"), this);
    tb->addWidget(m_connect);
    tb->addSeparator();

    tb->addWidget(new QLabel(tr(" Band: "), this));
    m_band = new QComboBox(this);
    for (const WsprBand& b : wsprBands()) m_band->addItem(b.name);
    m_band->setCurrentText(QStringLiteral("40m"));
    m_band->setItemDelegate(new BandDelegate(m_band));
    m_band->view()->setMinimumWidth(m_band->view()->sizeHintForColumn(0) + 24);
    tb->addWidget(m_band);
    m_hop = new QCheckBox(tr("Hop"), this);
    tb->addWidget(m_hop);
    tb->addSeparator();

    tb->addWidget(new QLabel(tr(" Call: "), this));
    m_call = new QLineEdit(this);
    m_call->setMaximumWidth(110);
    m_call->setPlaceholderText(tr("your call"));
    tb->addWidget(m_call);
    tb->addWidget(new QLabel(tr(" Grid: "), this));
    m_grid = new QLineEdit(this);
    m_grid->setMaximumWidth(85);
    m_grid->setPlaceholderText(tr("your grid"));
    tb->addWidget(m_grid);
    tb->addSeparator();

    m_deep = new QCheckBox(tr("Deep"), this);
    tb->addWidget(m_deep);
    m_upload = new QCheckBox(tr("Upload spots"), this);
    tb->addWidget(m_upload);
    tb->addSeparator();

    auto* settingsBtn = new QPushButton(tr("Settings\u2026"), this);
    tb->addWidget(settingsBtn);
    m_settingsBtn = settingsBtn;
    auto* spotDbBtn = new QPushButton(tr("WSPRnet spots"), this);
    spotDbBtn->setCheckable(true);
    spotDbBtn->setToolTip(tr("Search the WSPRnet database for your call. Your call is sent to wsprnet.org."));
    tb->addWidget(spotDbBtn);
    auto* aboutBtn = new QPushButton(tr("About"), this);
    aboutBtn->setToolTip(tr("What this program is for, and who made it."));
    tb->addWidget(aboutBtn);
    connect(aboutBtn, &QPushButton::clicked, this, [this] {
        auto* about = new AboutDialog([this] { return diagnostics(); }, [this] { reportBug(); }, this);
        about->setAttribute(Qt::WA_DeleteOnClose);
        about->open();
    });

    m_spotDb = new SpotDbPanel(this);
    m_spotDock = new QDockWidget(tr("WSPRnet spots"), this);
    m_spotDock->setObjectName(QStringLiteral("spotDock"));
    m_spotDock->setAllowedAreas(Qt::RightDockWidgetArea);
    m_spotDock->setWidget(m_spotDb);
    addDockWidget(Qt::RightDockWidgetArea, m_spotDock);
    m_spotDock->hide();
    connect(spotDbBtn, &QPushButton::clicked, m_spotDock, &QDockWidget::setVisible);
    connect(m_spotDock->toggleViewAction(), &QAction::toggled, this, [this, spotDbBtn](bool open) {
        spotDbBtn->setChecked(open);
        if (!isVisible()) return;              // the whole window is opening or closing
        m_spotDb->setActive(open);
        fitSpotPanelLater();
    });
    connect(m_spotDock, &QDockWidget::topLevelChanged, this, [this] { fitSpotPanelLater(); });

    // --- central layout ---
    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);

    // header row: cycle indicator + clock/DT health
    auto* headerRow = new QHBoxLayout();
    m_cycle = new CycleIndicator(central);
    headerRow->addWidget(m_cycle, 1);

    auto* healthBox = new QGroupBox(tr("Clock / DT"), central);
    auto* healthLay = new QVBoxLayout(healthBox);
    m_clockLabel = new QLabel(tr("DT: —"), healthBox);
    m_clockLabel->setStyleSheet(QStringLiteral("font-size:15px;"));
    m_dspLabel = new QLabel(QString(), healthBox);
    m_dspLabel->setStyleSheet(QStringLiteral("color:#789;"));
    healthLay->addWidget(m_clockLabel);
    healthLay->addWidget(m_dspLabel);
    healthLay->addStretch();
    headerRow->addWidget(healthBox);
    m_healthBox = healthBox;
    root->addLayout(headerRow);

    // transmit row
    auto* txRow = new QHBoxLayout();
    m_txEnable = new QPushButton(tr("Enable TX"), central);
    m_txNext = new QPushButton(tr("TX next cycle"), central);
    m_txNext->setCheckable(true);
    m_txTune = new QPushButton(tr("Tune"), central);
    m_txPower = new QComboBox(central);
    fillPowerList(1);
    m_txAuto = new QSpinBox(central);
    m_txAuto->setRange(0, 50);
    m_txAuto->setSingleStep(5);
    m_txAuto->setSuffix(tr(" % of cycles"));
    m_txAuto->setSpecialValueText(tr("off"));
    m_txFreq = new QSpinBox(central);
    m_txFreq->setRange(1402, 1597);
    m_txFreq->setSpecialValueText(tr("random"));
    m_txFreq->setSuffix(tr(" Hz"));
    m_txStatus = new QLabel(central);
    m_txStatus->setWordWrap(true);         // long messages must not widen the window
    txRow->addWidget(m_txEnable);
    txRow->addWidget(m_txNext);
    txRow->addWidget(m_txTune);
    txRow->addSpacing(10);
    txRow->addWidget(new QLabel(tr("Power:"), central));
    txRow->addWidget(m_txPower);
    txRow->addSpacing(10);
    txRow->addWidget(new QLabel(tr("Freq:"), central));
    txRow->addWidget(m_txFreq);
    txRow->addSpacing(10);
    txRow->addWidget(new QLabel(tr("Auto TX:"), central));
    txRow->addWidget(m_txAuto);
    txRow->addStretch();
    root->addLayout(txRow);
    root->addWidget(m_txStatus);           // its own line: readable however narrow the window is

    // waterfall
    auto* wfBox = new QGroupBox(central);
    m_wfBox = wfBox;
    auto* wfLay = new QVBoxLayout(wfBox);
    m_waterfall = new WaterfallWidget(wfBox);
    wfLay->addWidget(m_waterfall);
    auto* zoom = new QCheckBox(tr("Zoom to the WSPR window"), wfBox);
    zoom->setToolTip(tr("Shows only 1400 to 1600 Hz, where the stations are. Turn off to drag the passband edges."));
    connect(zoom, &QCheckBox::toggled, m_waterfall, &WaterfallWidget::setZoomed);
    wfLay->addWidget(zoom, 0, Qt::AlignRight);
    root->addWidget(wfBox, 1);

    // spots + log split
    auto* split = new QSplitter(Qt::Vertical, central);
    m_spots = new QTableWidget(0, 11, split);
    QStringList headers{tr("UTC"), tr("Band"), tr("Call"), tr("Grid"), tr("Power"), tr("SNR dB"),
                        tr("DT s"), tr("Freq MHz"), tr("Drift"), tr("km"), tr("Direction")};
    m_spots->setHorizontalHeaderLabels(headers);
    const QStringList columns{
        tr("When the cycle began, in UTC."), tr("The band you heard it on."), tr("The station's call sign. <not known yet> means it "
        "sent a shortened call; its full call will appear once it has been heard."),
        tr("The station's grid square."), tr("The power the station says it is using."),
        tr("Signal strength against the noise in 2500 Hz. WSPR can be read down to about -30 dB."),
        tr("How late or early its signal was. Similar numbers for every station mean your own clock is off."),
        tr("The middle of its signal."), tr("How much its frequency moved, in Hz a minute."),
        tr("Distance from your grid square."), tr("The direction to point an antenna, in degrees from true north.")};
    for (int i = 0; i < columns.size(); ++i) m_spots->horizontalHeaderItem(i)->setToolTip(helpText(columns[i]));
    m_spots->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_spots->verticalHeader()->setVisible(false);
    m_spots->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_spots->setSelectionBehavior(QAbstractItemView::SelectRows);
    split->addWidget(m_spots);
    m_clearSpots = new QPushButton(tr("Clear spots"), this);
    m_clearSpots->setToolTip(tr("Empties the table. The daily CSV file is kept."));
    m_reportThis = new QPushButton(tr("Report this"), this);
    m_reportThis->setToolTip(tr("Copies the diagnostics and opens a bug report form on github.com. "
                                "Nothing is posted until you submit it there."));
    m_reportThis->hide();
    connect(m_reportThis, &QPushButton::clicked, this, [this] {
        reportBug();
        m_reportThis->hide();
        onLogLine(tr("Diagnostics copied. Paste them into the form, and check them before you post."));
    });
    statusBar()->addPermanentWidget(m_reportThis);
    statusBar()->addPermanentWidget(m_clearSpots);

    m_log = new QPlainTextEdit(split);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    m_log->setStyleSheet(QStringLiteral("font-family:Consolas,monospace; font-size:12px;"));
    split->addWidget(m_log);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    root->addWidget(split, 1);

    // An arrow the full height of the right edge opens and closes the WSPRnet panel.
    auto* outer = new QWidget(this);
    auto* outerLay = new QHBoxLayout(outer);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);
    outerLay->addWidget(central, 1);
    auto* arrow = new QToolButton(outer);
    arrow->setAutoRaise(true);
    arrow->setFixedWidth(18);
    arrow->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    outerLay->addWidget(arrow);
    auto showArrow = [arrow](bool open) {
        arrow->setArrowType(open ? Qt::LeftArrow : Qt::RightArrow);
        const QString what = open ? tr("Hide WSPRnet spots") : tr("Show WSPRnet spots");
        arrow->setToolTip(what);
        arrow->setAccessibleName(what);
    };
    showArrow(false);
    connect(arrow, &QToolButton::clicked, this, [this] { m_spotDock->setVisible(m_spotDock->isHidden()); });
    connect(m_spotDock->toggleViewAction(), &QAction::toggled, arrow, showArrow);
    setCentralWidget(outer);
    statusBar()->showMessage(tr("Idle — not connected"));

    connect(m_connect, &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(settingsBtn, &QPushButton::clicked, this, &MainWindow::onSettings);
    connect(m_band, &QComboBox::currentTextChanged, this, &MainWindow::onBandChanged);
    connect(m_upload, &QCheckBox::toggled, this, &MainWindow::onUploadToggled);
    connect(m_call, &QLineEdit::editingFinished, this, &MainWindow::onStationEdited);
    connect(m_grid, &QLineEdit::editingFinished, this, &MainWindow::onStationEdited);
    connect(m_call, &QLineEdit::textChanged, this, &MainWindow::markStation);
    connect(m_grid, &QLineEdit::textChanged, this, &MainWindow::markStation);
    connect(m_deep, &QCheckBox::toggled, this, &MainWindow::onDeepToggled);
    connect(m_txEnable, &QPushButton::clicked, this, &MainWindow::onTxEnableClicked);
    connect(m_txNext, &QPushButton::clicked, this, &MainWindow::onTxNextClicked);
    connect(m_txTune, &QPushButton::clicked, this, &MainWindow::onTuneClicked);
    connect(m_hop, &QCheckBox::toggled, this, &MainWindow::onHopToggled);
    connect(m_clearSpots, &QPushButton::clicked, this, [this] { m_spots->setRowCount(0); });
    connect(m_txFreq, &QSpinBox::valueChanged, this, [this] { updateTxControls(); });
    connect(m_txAuto, &QSpinBox::valueChanged, this, &MainWindow::updateHelp);
    connect(m_txPower, &QComboBox::currentIndexChanged, this, &MainWindow::updateHelp);
    connect(m_upload, &QCheckBox::toggled, this, &MainWindow::updateHelp);
    connect(m_waterfall, &WaterfallWidget::passbandChanged, this, [this](int lowHz, int highHz) {
        m_cfg.audioLowHz = lowHz;
        m_cfg.audioHighHz = highHz;
        applyPassband();
        saveSettings();
    });
    connect(m_waterfall, &WaterfallWidget::frequencyClicked, this, [this](double hz) {
        if (m_txState == WsprRxEngine::TxOff && hz >= 1400 && hz <= 1600)
            m_txFreq->setValue(std::clamp(int(hz + 0.5), 1403, 1597));
    });
    updateTxControls();
}

// The layout resizes the window itself before the panel has settled, so note the size now
// and set the final one afterwards.
void MainWindow::fitSpotPanelLater() {
    if (!m_spotFitted) m_spotBefore = QRect(pos(), size());
    QTimer::singleShot(0, this, &MainWindow::fitSpotPanel);
}

// The panel opens beside the rest of the window instead of squeezing it, as far as the
// screen allows. Closing it puts the window back as it was.
void MainWindow::fitSpotPanel() {
    const bool docked = !m_spotDock->isHidden() && !m_spotDock->isFloating();
    if (isMaximized() || isFullScreen() || docked == m_spotFitted) return;
    m_spotFitted = docked;
    layout()->activate();                       // or the old minimum width still applies
    if (docked) {
        const QRect area = screen()->availableGeometry();
        const int frame = frameGeometry().width() - width();
        const int w = std::max(width(), std::min(m_spotBefore.width() + kSpotPanelWidth, area.width() - frame));
        const int left = std::max(area.left(), std::min(m_spotBefore.x(), area.right() + 1 - w - frame));
        m_spotGrowth = w - m_spotBefore.width();
        m_spotShift = std::max(0, m_spotBefore.x() - left);
        resize(w, height());
        if (m_spotShift) move(left, y());
        resizeDocks({m_spotDock}, {kSpotPanelWidth}, Qt::Horizontal);
    } else {
        resize(width() - m_spotGrowth, height());
        if (m_spotShift) move(x() + m_spotShift, y());
        m_spotGrowth = m_spotShift = 0;
    }
}

// ---- station ----

// Red text = can't be used as it stands.
void MainWindow::markStation() {
    const QString red = QStringLiteral("color:#ff6b6b;");
    m_call->setStyleSheet(wsprCallValid(m_call->text()) ? QString() : red);
    m_grid->setStyleSheet(wsprGridValid(m_grid->text()) ? QString() : red);
    updateHelp();
}

// Reports sent from now on carry what is in the boxes, connected or not.
void MainWindow::onStationEdited() {
    const QString call = m_call->text().trimmed().toUpper();
    const QString grid = wsprGridValid(m_grid->text()) ? m_grid->text().trimmed() : QString();
    m_call->setText(call);
    m_spotDb->setMyCall(call);
    saveSettings();
    if (m_engine)
        QMetaObject::invokeMethod(m_engine, [e = m_engine, call, grid] { e->setStation(call, grid); },
                                  Qt::QueuedConnection);
}

// ---- transmit ----

void MainWindow::fillPowerList(double watts) {
    m_txPower->clear();
    int pick = 0;
    for (const WsprPowerStep& s : wsprPowerSteps(m_cfg.radio)) {
        if (s.watts <= watts + 1e-6) pick = m_txPower->count();     // never more than was chosen
        m_txPower->addItem(tr("%1 W (%2 dBm)").arg(s.watts).arg(s.dbm), s.watts);
    }
    m_txPower->setCurrentIndex(pick);
}

void MainWindow::updateTxControls() {
    const bool on = m_txState != WsprRxEngine::TxOff;
    const bool tuning = m_txState == WsprRxEngine::TxTuning;
    const bool onAir = tuning || m_txState == WsprRxEngine::TxOnAir;
    const bool bandOk = !txBands().isEmpty();
    const bool hereOk = txBands().contains(m_band->currentText());

    m_txEnable->setText(onAir ? tr("STOP TX") : on ? tr("Disable TX") : tr("Enable TX"));
    m_txEnable->setStyleSheet(on ? QStringLiteral(
        "QPushButton{background:#b00020;color:white;font-weight:bold;padding:4px 12px;}") : QString());
    m_txEnable->setEnabled(on || (m_connected && bandOk));
    m_txNext->setEnabled(on && !onAir);
    m_txNext->setChecked(m_txState == WsprRxEngine::TxQueued);
    m_txTune->setEnabled(tuning || (on && !onAir && hereOk));
    m_txTune->setText(tuning ? tr("Stop tune") : tr("Tune"));

    // What was confirmed when TX was enabled must not change underneath it.
    for (QWidget* w : std::initializer_list<QWidget*>{m_hop, m_call, m_grid, m_txPower, m_txAuto,
                                                      m_txFreq, m_settingsBtn})
        w->setEnabled(!on);
    m_band->setEnabled(!on && !m_hop->isChecked());

    QString s;
    switch (m_txState) {
    case WsprRxEngine::TxArmed:
        s = m_txAuto->value() ? tr("TX enabled — automatic, about %1% of cycles").arg(m_txAuto->value())
                              : tr("TX enabled — press TX next cycle to transmit");
        break;
    case WsprRxEngine::TxQueued: s = m_hop->isChecked() ? tr("Will transmit in the next cycle on %1").arg(txBands().join(tr(" or ")))
                                       : tr("Will transmit at the start of the next cycle"); break;
    case WsprRxEngine::TxOnAir:  s = tr("TRANSMITTING on %1").arg(txFrequency()); break;
    case WsprRxEngine::TxTuning: s = tr("TUNING on %1").arg(txFrequency()); break;
    default:
        s = !bandOk && m_hop->isChecked() ? tr("TX off — no hopping transmit bands ticked in Settings")
          : !bandOk  ? tr("TX off — %1 is receive-only in this app").arg(m_band->currentText())
          : tr("TX off");
    }
    m_txStatus->setText(s);
    m_txStatus->setStyleSheet(on ? QStringLiteral("color:#ffb800;font-weight:bold;") : QString());
    m_cycle->setTransmitting(onAir);
    m_cycle->setConnected(m_connected, m_engine != nullptr);
    m_waterfall->setPickable(!on);
    updateHelp();
    updateCompanion();
    m_waterfall->setTxMarker(on ? m_txTone : m_txFreq->value() > m_txFreq->minimum() ? m_txFreq->value() : 0, onAir);
}

// Says what each control does now, and why if it can't be used.
void MainWindow::updateHelp() {
    const bool on = m_txState != WsprRxEngine::TxOff;
    const bool tuning = m_txState == WsprRxEngine::TxTuning;
    const bool onAir = tuning || m_txState == WsprRxEngine::TxOnAir;
    const QString band = m_band->currentText();
    const bool here = txBands().contains(band);
    const QString locked = on ? tr("\nLocked while transmit is enabled. Turn transmit off to change it.") : QString();

    setHelp(m_connect, !m_engine ? tr("Connect to the radio chosen in Settings and start receiving.")
        : m_connected ? tr("Stop receiving and let go of the radio, so that another program can use it.")
                      : tr("Trying to reach the radio. Press to give up."));
    setHelp(m_band, tr("The band to receive and transmit on. Frequencies are the USB dial settings; WSPR signals are 1.4 to 1.6 kHz higher.")
        + (!locked.isEmpty() ? locked : m_hop->isChecked() ? tr("\nHop is choosing the band. Untick it to choose one yourself.") : QString()));
    setHelp(m_hop, (m_cfg.hopBands.isEmpty()
        ? tr("Changes band every cycle. First tick some bands in Settings, under Band hopping.")
        : tr("Changes band every cycle, among %1. Change the list in Settings.").arg(m_cfg.hopBands.join(tr(", ")))) + locked);
    setHelp(m_call, (wsprCallValid(m_call->text()) ? tr("Your own call sign, used in what you transmit and report.")
        : tr("Type your own call sign. A prefix or suffix is fine, such as VK/W1ABC.")) + locked);
    setHelp(m_grid, (wsprGridValid(m_grid->text()) ? tr("Your grid square. Distances are measured from here.")
        : tr("Type your Maidenhead grid square, 4 or 6 characters, such as FN42.")) + locked);
    setHelp(m_deep, tr("Searches harder for weak stations. Slower, and finds only a few more."));
    setHelp(m_upload, m_upload->isChecked()
        ? tr("On: what you hear is sent to wsprnet.org after each cycle, with your call and grid.")
        : tr("Off: nothing is sent. Tick it to report what you hear to wsprnet.org, with your call and grid. It is off each time the program starts."));
    setHelp(m_settingsBtn, tr("Radio, frequency correction, hopping bands, logging and more.") + locked);

    setHelp(m_txEnable, onAir ? tr("Stops transmitting at once, and turns transmit off.")
        : on ? tr("Turns transmit off. Nothing more will be sent.")
        : !m_connected ? tr("Connect to the radio first.")
        : txBands().isEmpty() ? (m_hop->isChecked() ? tr("No band is ticked for Transmit in Settings, under Band hopping.")
                                                    : tr("%1 is receive-only in this program.").arg(band))
        : tr("Allows transmitting, after you confirm. Set the power, frequency and Auto TX first: they are locked while it is on."));
    setHelp(m_txNext, onAir ? tr("Already transmitting.")
        : !on ? tr("Transmits once, from the next even minute. Press Enable TX first.")
        : m_txState == WsprRxEngine::TxQueued ? tr("Will transmit in the next cycle. Press again to cancel.")
        : tr("Transmits once, from the next even minute, for 111 seconds."));
    const int secs = int(WsprRxEngine::kTuneSec);
    setHelp(m_txTune, tuning ? tr("Stops the tone.")
        : !on ? tr("Sends a steady tone for %1 seconds, to adjust an antenna tuner or check power. Press Enable TX first.").arg(secs)
        : onAir ? tr("Wait until this transmission ends.")
        : !here ? tr("%1 isn't one of the bands you enabled transmit for.").arg(band)
        : tr("Sends a steady tone for %1 seconds at %2, to adjust an antenna tuner or check power.").arg(secs).arg(m_txPower->currentText()));
    setHelp(m_txPower, tr("The power to use, which is also the power your message reports.") + locked);
    setHelp(m_txFreq, (m_txFreq->value() == m_txFreq->minimum()
        ? tr("Picked at random each time you press Enable TX, so that stations spread out. To choose a clear spot, type one or click the waterfall.")
        : tr("The middle of your signal, above the dial. Go below %1 Hz for random.").arg(m_txFreq->minimum() + 1)) + locked);
    setHelp(m_txAuto, (m_txAuto->value() == 0 ? tr("Off: transmits only when you press TX next cycle. About 20 % is usual.")
        : tr("Transmits by itself in about %1 % of cycles, once you press Enable TX.").arg(m_txAuto->value())) + locked);
    setHelp(m_cycle, !m_connected ? tr("WSPR runs in two-minute cycles that start on even minutes. This is running from the PC clock; the radio is not connected.")
        : onAir ? tr("Transmitting. Nothing can be received until it ends.")
        : tr("WSPR runs in two-minute cycles that start on even minutes. Stations send for the first 111 seconds, and are decoded when the cycle ends."));

    const QString why = tr("DT is how far your clock is from the stations you hear.");
    const QString from = tr(" This is the middle value of %1 decoded in 10 minutes, so one station with a wrong clock doesn't matter.")
                             .arg(m_clock.stations());
    switch (m_clock.verdict()) {
    case ClockHealth::Unknown: setHelp(m_healthBox, why + tr(" It appears once a station is decoded. If none is, check that the PC clock is right.")); break;
    case ClockHealth::Good:    setHelp(m_healthBox, why + from + tr(" Under 1 second is good.")); break;
    case ClockHealth::TooFew:  setHelp(m_healthBox, why + tr(" Too few stations to tell whether it is your clock or theirs.")); break;
    default:                   setHelp(m_healthBox, why + from + tr(" Sync the PC clock: beyond about 2 seconds, stations are missed.")); break;
    }
}

void MainWindow::updateCompanion() {
    const QDateTime hourAgo = QDateTime::currentDateTimeUtc().addSecs(-3600);
    if (DebugLog::on() && m_clockLogged < hourAgo) logPcClock();
    while (!m_recent.isEmpty() && m_recent.last().slotUtc < hourAgo) m_recent.removeLast();
    CompanionState s;
    s.radio = m_txState == WsprRxEngine::TxOnAir ? CompanionState::Transmitting
            : m_txState == WsprRxEngine::TxTuning ? CompanionState::Tuning
            : m_connected ? CompanionState::Receiving : CompanionState::NotConnected;
    s.txEnabled = m_txState != WsprRxEngine::TxOff;
    s.hopping = m_hop->isChecked();
    s.canHop = m_hop->isEnabled();
    s.band = m_band->currentText();
    s.frequency = s.radio == CompanionState::Transmitting || s.radio == CompanionState::Tuning
        ? txFrequency() : tr("dial %1 MHz").arg(wsprDialForBand(s.band) / 1e6, 0, 'f', 4);
    s.decodes = m_recent;
    m_companion->setState(s);
}

void MainWindow::bringToFront() {
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void MainWindow::showEvent(QShowEvent* e) {
    QMainWindow::showEvent(e);
    m_companion->start();
}

void MainWindow::changeEvent(QEvent* e) {
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange) m_companion->setMinimized(isMinimized());
}

void MainWindow::onTxEnableClicked() {
    if (!m_engine) return;
    if (m_txState != WsprRxEngine::TxOff) {
        QMetaObject::invokeMethod(m_engine, [e = m_engine] { e->disarmTx(tr("you turned it off")); },
                                  Qt::QueuedConnection);
        return;
    }
    const double watts = m_txPower->currentData().toDouble();
    const int automatic = m_txAuto->value();
    const double txHz = m_txFreq->value() > m_txFreq->minimum() ? m_txFreq->value() : 0;
    const QStringList bands = txBands();
    QStringList where;
    for (const QString& b : bands) {
        const double dial = wsprDialForBand(b);
        where << (txHz > 0 ? tr("%1: %2 MHz").arg(b).arg((dial + txHz) / 1e6, 0, 'f', 6)
                           : tr("%1: %2 to %3 MHz").arg(b).arg((dial + 1400) / 1e6, 0, 'f', 4)
                                 .arg((dial + 1600) / 1e6, 0, 'f', 4))
                 + tr("  (licence: %1)").arg(wsprTxLicences(b));
    }
    WsprConfig msgCfg = gatherConfig();
    msgCfg.txReportDbm = wsprDbmForWatts(m_cfg.radio, watts);
    const QString call = m_call->text().trimmed().toUpper();
    const bool localCall = call.startsWith(QLatin1String("VK")) || call.startsWith(QLatin1String("AX"));

    QMessageBox box(QMessageBox::Warning, tr("Enable transmit?"),
        tr("The radio will be able to transmit."), QMessageBox::Cancel, this);
    box.setInformativeText(tr(
        "Message: %1\nPower: %2\nWhen: %3\n%4\n\n%5"
        "%7\n\nEach transmission lasts about 111 seconds. Tune sends "
        "a steady tone for %6 seconds, only when you press it.")
        .arg(WsprTxEngine(msgCfg).messages().join(tr("  then  ")), m_txPower->currentText(),
             automatic ? tr("by itself, in about %1% of cycles").arg(automatic)
                       : tr("only when you press TX next cycle"),
             where.join('\n'),
             localCall ? QString()
                       : tr("In Australia, the class licence has visitors put VK in front of an "
                            "overseas call: VK/%1.\n\n").arg(call),
             QString::number(int(WsprRxEngine::kTuneSec)),
             wsprIsHl2(m_cfg.radio)
                 ? tr("For a first test, connect the Hermes-Lite 2's antenna socket to a dummy load. "
                      "On an antenna the radio needs its low-pass filter board (N2ADR or similar), "
                      "or it will also radiate harmonics.\n\n"
                      "Power is nominal and varies by band. A transmission stops by itself if SWR "
                      "stays above 3.")
             : wsprIsAnan(m_cfg.radio)
                 ? tr("It transmits from the radio's ANT1 socket, the one it is receiving on now. "
                      "For a first test, move that cable to a dummy load.\n\n"
                      "Power is nominal: the first setting is kept low, and calibration from the "
                      "radio's own reading brings it up. A transmission stops by itself if SWR "
                      "stays above 3 or the radio reports far more power than you set.")
                 : tr("It transmits from the SunSDR's A2 connector, the one it is receiving on now. "
                      "For a first test, move that cable to a dummy load.\n\n"
                      "This app can't measure SWR on the SunSDR.")));
    QPushButton* go = box.addButton(tr("Enable TX"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != go || !m_engine) return;
    QMetaObject::invokeMethod(m_engine, [e = m_engine, watts, automatic, txHz, bands,
                                         call = m_call->text().trimmed().toUpper(),
                                         grid = m_grid->text().trimmed()] {
        e->setStation(call, grid);
        e->armTx(watts, automatic, txHz, bands);
    }, Qt::QueuedConnection);
}

void MainWindow::onTxNextClicked() {
    if (!m_engine) return;
    const bool on = m_txNext->isChecked();
    QMetaObject::invokeMethod(m_engine, [e = m_engine, on] { e->requestTxNext(on); }, Qt::QueuedConnection);
}

void MainWindow::onTuneClicked() {
    if (!m_engine) return;
    const bool on = m_txState != WsprRxEngine::TxTuning;
    QMetaObject::invokeMethod(m_engine, [e = m_engine, on] { e->tuneTx(on); }, Qt::QueuedConnection);
}

QStringList MainWindow::txBands() const {
    if (m_hop->isChecked()) return m_hopTxBands;
    const QString b = m_band->currentText();
    return wsprTxAllowed(b) ? QStringList{b} : QStringList{};
}

void MainWindow::onTxState(int state, double toneHz) {
    if (sender() != m_engine) return;      // a late signal from an engine being closed
    m_txState = state;
    m_txTone = toneHz;
    updateTxControls();
}

QString MainWindow::txFrequency() const {
    return tr("%1 MHz").arg((wsprDialForBand(m_band->currentText()) + m_txTone) / 1e6, 0, 'f', 6);
}

void MainWindow::onTxPower(double watts, double swr) {
    QString reading = tr("radio reports %1 W").arg(watts, 0, 'f', watts < 1 ? 2 : 1);
    if (swr > 0) reading += tr(", SWR %1").arg(swr, 0, 'f', 1);
    if (m_txState == WsprRxEngine::TxOnAir)
        m_txStatus->setText(tr("TRANSMITTING on %1 — %2").arg(txFrequency(), reading));
    else if (m_txState == WsprRxEngine::TxTuning)
        m_txStatus->setText(tr("TUNING on %1 — %2").arg(txFrequency(), reading));
}

// ---- persistence ----

void MainWindow::loadSettings() {
    QSettings s;
    restoreGeometry(s.value(QStringLiteral("win/geometry")).toByteArray());
    m_call->setText(s.value(QStringLiteral("station/call")).toString());
    m_grid->setText(s.value(QStringLiteral("station/grid")).toString());
    m_spotDb->setMyCall(m_call->text());
    m_spotDb->load(s);
    if (s.value(QStringLiteral("spotdb/open"), false).toBool()) {
        m_spotGrowth = s.value(QStringLiteral("spotdb/growth"), 0).toInt();   // the saved size includes it
        m_spotShift = s.value(QStringLiteral("spotdb/shift"), 0).toInt();
        m_spotFitted = true;
        m_spotDock->show();
        QTimer::singleShot(0, this, [this] {
            resizeDocks({m_spotDock}, {kSpotPanelWidth}, Qt::Horizontal);
            m_spotDb->setActive(true);
        });
    }
    m_band->setCurrentText(s.value(QStringLiteral("rx/band"), QStringLiteral("40m")).toString());
    m_deep->setChecked(s.value(QStringLiteral("rx/deep"), false).toBool());
    // Power and Auto TX are remembered; enabling TX never is.
    m_txAuto->setValue(s.value(QStringLiteral("tx/autoPercent"), 0).toInt());
    m_txFreq->setValue(s.value(QStringLiteral("tx/freqHz"), m_txFreq->minimum()).toInt());
    m_cfg.txSixCharGrid = s.value(QStringLiteral("tx/sixCharGrid"), false).toBool();
    m_cfg.freqCorrectionPpm = s.value(QStringLiteral("radio/ppm"), 0.0).toDouble();
    m_cfg.powerCalibrate = s.value(QStringLiteral("tx/powerCalibrate"), true).toBool();
    const QVariantMap learned = s.value(QStringLiteral("tx/powerCal")).toMap();
    for (auto it = learned.begin(); it != learned.end(); ++it) {
        const QVariantList v = it->toList();
        if (v.size() == 2) m_cfg.powerCal.insert(it.key(), {v[0].toDouble(), v[1].toDouble()});
    }
    m_cfg.hopBands = s.value(QStringLiteral("hop/bands"),
        QStringList{"80m", "40m", "30m", "20m", "17m", "15m"}).toStringList();
    m_hopTxBands.clear();                     // none until chosen
    for (const QString& b : s.value(QStringLiteral("hop/txBands")).toStringList())
        if (m_cfg.hopBands.contains(b) && wsprTxAllowed(b)) m_hopTxBands << b;
    m_hop->setChecked(s.value(QStringLiteral("hop/on"), false).toBool());
    // upload is NEVER restored on; the operator must opt in each session.
    m_upload->setChecked(false);

    m_cfg.radio       = s.value(QStringLiteral("radio/model"), QStringLiteral("sunsdr")).toString();
    fillPowerList(s.value(QStringLiteral("tx/watts"), 1).toDouble());
    m_cfg.radioHost   = s.value(QStringLiteral("radio/host")).toString();
    m_cfg.radioPort   = quint16(s.value(QStringLiteral("radio/port"), 0).toUInt());
    m_cfg.radioSerial = s.value(QStringLiteral("radio/serial")).toString();
    m_cfg.audioLowHz  = s.value(QStringLiteral("rx/lowHz"), 1300).toInt();
    m_cfg.audioHighHz = s.value(QStringLiteral("rx/highHz"), 1700).toInt();
    applyPassband();
    m_cfg.agcMode     = s.value(QStringLiteral("rx/agc"), QStringLiteral("off")).toString();
    m_cfg.workDir     = s.value(QStringLiteral("log/workDir")).toString();
    m_cfg.keepSlotWav = s.value(QStringLiteral("log/keepWav"), false).toBool();
    m_debugLog = s.value(QStringLiteral("log/debug"), false).toBool();
    CompanionPrefs p;
    p.mini    = s.value(QStringLiteral("mini/show"), p.mini).toBool();
    p.dxAlert = s.value(QStringLiteral("dx/alert"), p.dxAlert).toBool();
    p.dxKm    = s.value(QStringLiteral("dx/km"), p.dxKm).toInt();
    m_companion->setPrefs(p);
}

void MainWindow::savePowerCal() {
    QVariantMap learned;
    for (auto it = m_cfg.powerCal.cbegin(); it != m_cfg.powerCal.cend(); ++it)
        learned.insert(it.key(), QVariantList{it->setting, it->tooMuch});
    QSettings().setValue(QStringLiteral("tx/powerCal"), learned);
}

void MainWindow::saveSettings() {
    savePowerCal();
    QSettings s;
    s.setValue(QStringLiteral("tx/powerCalibrate"), m_cfg.powerCalibrate);
    s.setValue(QStringLiteral("win/geometry"), saveGeometry());
    m_spotDb->save(s);
    s.setValue(QStringLiteral("spotdb/open"), !m_spotDock->isHidden() && !m_spotDock->isFloating());
    s.setValue(QStringLiteral("spotdb/growth"), m_spotGrowth);
    s.setValue(QStringLiteral("spotdb/shift"), m_spotShift);
    s.setValue(QStringLiteral("station/call"), m_call->text().trimmed().toUpper());
    s.setValue(QStringLiteral("station/grid"), m_grid->text().trimmed());
    s.setValue(QStringLiteral("rx/band"), m_band->currentText());
    s.setValue(QStringLiteral("rx/deep"), m_deep->isChecked());
    s.setValue(QStringLiteral("tx/watts"), m_txPower->currentData().toDouble());
    s.setValue(QStringLiteral("tx/autoPercent"), m_txAuto->value());
    s.setValue(QStringLiteral("tx/freqHz"), m_txFreq->value());
    s.setValue(QStringLiteral("tx/sixCharGrid"), m_cfg.txSixCharGrid);
    s.setValue(QStringLiteral("radio/ppm"), m_cfg.freqCorrectionPpm);
    s.setValue(QStringLiteral("hop/bands"), m_cfg.hopBands);
    s.setValue(QStringLiteral("hop/txBands"), m_hopTxBands);
    s.setValue(QStringLiteral("hop/on"), m_hop->isChecked());
    s.setValue(QStringLiteral("radio/model"), m_cfg.radio);
    s.setValue(QStringLiteral("radio/host"), m_cfg.radioHost);
    s.setValue(QStringLiteral("radio/port"), m_cfg.radioPort);
    s.setValue(QStringLiteral("radio/serial"), m_cfg.radioSerial);
    s.setValue(QStringLiteral("rx/lowHz"), m_cfg.audioLowHz);
    s.setValue(QStringLiteral("rx/highHz"), m_cfg.audioHighHz);
    s.setValue(QStringLiteral("rx/agc"), m_cfg.agcMode);
    s.setValue(QStringLiteral("log/workDir"), m_cfg.workDir);
    s.setValue(QStringLiteral("log/keepWav"), m_cfg.keepSlotWav);
    s.setValue(QStringLiteral("log/debug"), m_debugLog);
    s.setValue(QStringLiteral("mini/show"), m_companion->prefs().mini);
    s.setValue(QStringLiteral("dx/alert"), m_companion->prefs().dxAlert);
    s.setValue(QStringLiteral("dx/km"), m_companion->prefs().dxKm);
}

WsprConfig MainWindow::gatherConfig() const {
    WsprConfig c = m_cfg;
    c.bands = { m_band->currentText() };
    c.bandHop = m_hop->isChecked();
    c.reporterCall = m_call->text().trimmed().toUpper();
    c.reporterGrid = m_grid->text().trimmed();
    c.deepDecode = m_deep->isChecked();
    c.uploadToWsprnet = m_upload->isChecked();
    return c;
}

// ---- engine lifecycle ----

void MainWindow::onConnectClicked() {
    if (m_engine) { stopEngine(); return; }
    startEngine();
}

void MainWindow::startEngine() {
    WsprConfig c = gatherConfig();
    if (c.radioHost.isEmpty()) {
        onLogLine(tr("No radio host set — open Settings and enter the radio's IP."));
        onSettings();
        c = gatherConfig();
        if (c.radioHost.isEmpty()) return;
    }

    // The engine has no defaults of its own for these; without wsprd every slot
    // would fail to decode, so refuse to start rather than fail 2 minutes later.
    c.workDir = effectiveWorkDir();
#ifdef Q_OS_WIN
    const QString wsprdName = QStringLiteral("wsprd.exe");
#else
    const QString wsprdName = QStringLiteral("wsprd");
#endif
    c.wsprdExe = QDir(QCoreApplication::applicationDirPath()).filePath(wsprdName);
    if (!QFile::exists(c.wsprdExe)) {
        onLogLine(tr("Decoder not found at %1 — cannot start.").arg(c.wsprdExe));
        statusBar()->showMessage(tr("Decoder (wsprd) missing"));
        return;
    }

    m_engineThread = new QThread(this);
    m_engine = new WsprRxEngine(c);            // no parent: moved to thread
    m_engine->moveToThread(m_engineThread);

    connect(m_engineThread, &QThread::finished, m_engine, &QObject::deleteLater);
    connect(m_engine, &WsprRxEngine::logLine, this, &MainWindow::onLogLine);
    connect(m_engine, &WsprRxEngine::connectionChanged, this, &MainWindow::onConnectionChanged);
    connect(m_engine, &WsprRxEngine::bandChanged, this, &MainWindow::onEngineBand);
    connect(m_engine, &WsprRxEngine::spotsReady, this, &MainWindow::onSpots);
    connect(m_engine, &WsprRxEngine::dspProgress, this, &MainWindow::onDspProgress);
    connect(m_engine, &WsprRxEngine::spectrumReady,
            m_waterfall, &WaterfallWidget::addRow);
    connect(m_engine, &WsprRxEngine::txSpectrumReady,
            m_waterfall, &WaterfallWidget::addTxRow);
    connect(m_engine, &WsprRxEngine::txStateChanged, this, &MainWindow::onTxState);
    connect(m_engine, &WsprRxEngine::txPowerWatts, this, &MainWindow::onTxPower);
    connect(m_engine, &WsprRxEngine::powerLearned, this, [this](const WsprPowerCalMap& learned) {
        m_cfg.powerCal = learned;
        savePowerCal();
    });

    m_engineThread->start();
    QMetaObject::invokeMethod(m_engine, [e = m_engine] { e->start(); }, Qt::QueuedConnection);

    m_connect->setText(tr("Disconnect"));
    statusBar()->showMessage(tr("Connecting to %1 …").arg(c.radioHost));
    updateTxControls();
}

void MainWindow::stopEngine() {
    if (!m_engine) return;
    // Wait for stop() to run: it unkeys the transmitter. Queued, it could be lost
    // when quit() ends the event loop first.
    QMetaObject::invokeMethod(m_engine, [e = m_engine] { e->stop(); }, Qt::BlockingQueuedConnection);
    m_engineThread->quit();
    m_engineThread->wait(3000);
    m_engineThread->deleteLater();   // engine deleted via finished() -> deleteLater
    m_engine = nullptr;
    m_engineThread = nullptr;
    m_connected = false;
    m_connect->setText(tr("Connect"));
    m_connDot->setStyleSheet(QStringLiteral("color:#b33; font-size:16px;"));
    statusBar()->showMessage(tr("Idle — not connected"));
    m_waterfall->clear();
    m_txState = 0;
    updateTxControls();
}

// ---- runtime controls ----

void MainWindow::onBandChanged() {
    updateFrequencyTitle();
    updateTxControls();
    if (m_engine) {
        const QString b = m_band->currentText();
        QMetaObject::invokeMethod(m_engine, [e = m_engine, b] { e->setBand(b); }, Qt::QueuedConnection);
        m_waterfall->clear();
    }
}

void MainWindow::applyPassband() {
    m_waterfall->setPassband(m_cfg.audioLowHz, m_cfg.audioHighHz);
    if (m_engine)
        QMetaObject::invokeMethod(m_engine, [e = m_engine, lo = m_cfg.audioLowHz, hi = m_cfg.audioHighHz] {
            e->setPassband(lo, hi);
        }, Qt::QueuedConnection);
}

void MainWindow::onHopToggled(bool on) {
    if (on && m_cfg.hopBands.isEmpty()) {
        onLogLine(tr("No bands chosen for hopping. Tick some in Settings."));
        m_hop->setChecked(false);
        return;
    }
    updateTxControls();
    if (m_engine)
        QMetaObject::invokeMethod(m_engine, [e = m_engine, b = on ? m_cfg.hopBands : QStringList{}] {
            e->setHopping(b);
        }, Qt::QueuedConnection);
}

// What the engine is really receiving, after any band or hopping change. The band list
// follows it without asking for another change.
void MainWindow::onEngineBand(const QString& band, const QString& detail) {
    if (sender() != m_engine) return;
    if (m_connected) statusBar()->showMessage(tr("Connected — %1").arg(detail));
    if (band == m_band->currentText()) return;
    const QSignalBlocker block(m_band);
    m_band->setCurrentText(band);
    m_waterfall->markBreak();
    updateFrequencyTitle();
    updateTxControls();
}

void MainWindow::onUploadToggled(bool on) {
    if (on) {
        onLogLine(tr("⚠ wsprnet upload ENABLED — your call, grid and spot data will be "
                     "sent to wsprnet.org each slot."));
    } else {
        onLogLine(tr("wsprnet upload disabled."));
    }
    if (m_engine) {
        QMetaObject::invokeMethod(m_engine, [e = m_engine, on] { e->setUploadEnabled(on); },
                                  Qt::QueuedConnection);
    }
}

void MainWindow::onDeepToggled(bool on) {
    if (m_engine)
        QMetaObject::invokeMethod(m_engine, [e = m_engine, on] { e->setDeepDecode(on); }, Qt::QueuedConnection);
}

void MainWindow::onSettings() {
    SettingsDialog dlg(gatherConfig(), m_hopTxBands, m_companion->prefs(), m_debugLog, this);
    if (dlg.exec() == QDialog::Accepted) {
        WsprConfig c = dlg.config();
        const WsprConfig before = m_cfg;
        const bool running = m_engine != nullptr;
        // keep only the fields the dialog owns
        const bool otherRadio = m_cfg.radio != c.radio;
        m_cfg.radio = c.radio;
        if (otherRadio) {
            stopEngine();                 // what is on screen must describe the radio in use
            fillPowerList(m_txPower->currentData().toDouble());
        }
        m_cfg.radioHost = c.radioHost;
        m_cfg.radioPort = c.radioPort;
        m_cfg.radioSerial = c.radioSerial;
        m_cfg.audioLowHz = c.audioLowHz;
        m_cfg.audioHighHz = c.audioHighHz;
        m_cfg.agcMode = c.agcMode;
        m_cfg.workDir = c.workDir;
        m_cfg.keepSlotWav = c.keepSlotWav;
        m_cfg.freqCorrectionPpm = c.freqCorrectionPpm;
        m_cfg.txSixCharGrid = c.txSixCharGrid;
        m_cfg.powerCalibrate = c.powerCalibrate;
        m_cfg.powerCal = c.powerCal;
        if (m_engine)
            QMetaObject::invokeMethod(m_engine, [e = m_engine, on = c.powerCalibrate, cal = c.powerCal] {
                e->setPowerCalibration(on, cal);
            }, Qt::QueuedConnection);
        applyPassband();
        if (m_engine)
            QMetaObject::invokeMethod(m_engine, [e = m_engine, ppm = c.freqCorrectionPpm] {
                e->setFrequencyCorrection(ppm);
            }, Qt::QueuedConnection);
        m_debugLog = dlg.debugLog();
        m_hopTxBands = dlg.hopTxBands();
        m_companion->setPrefs(dlg.companionPrefs());
        const bool hopChanged = m_cfg.hopBands != c.hopBands;
        m_cfg.hopBands = c.hopBands;
        if (m_hop->isChecked() && m_cfg.hopBands.isEmpty()) m_hop->setChecked(false);
        else if (m_hop->isChecked() && hopChanged) onHopToggled(true);
        saveSettings();
        updateTxControls();
        applyDebugLog();
        // Everything else is in use already.
        QStringList later;
        if (before.radio != c.radio || before.radioHost != c.radioHost || before.radioPort != c.radioPort
            || before.radioSerial != c.radioSerial) later << tr("radio");
        if (before.agcMode != c.agcMode) later << tr("AGC");
        if (before.workDir != c.workDir) later << tr("work folder");
        if (before.keepSlotWav != c.keepSlotWav) later << tr("keeping WAVs");
        if (before.txSixCharGrid != c.txSixCharGrid) later << tr("6-character grid");
        onLogLine(!running || later.isEmpty() ? tr("Settings saved.")
            : tr("Settings saved. Disconnect and connect again to use the new: %1.").arg(later.join(tr(", "))));
        auto changed = [](const QString& what, const QVariant& was, const QVariant& now) {
            if (was != now) DebugLog::write(QStringLiteral("settings"), QStringLiteral("%1: %2 -> %3")
                                                .arg(what, was.toString(), now.toString()));
        };
        changed(QStringLiteral("radio"), before.radio, c.radio);
        changed(QStringLiteral("host"), before.radioHost, c.radioHost);
        changed(QStringLiteral("port"), before.radioPort, c.radioPort);
        changed(QStringLiteral("correction ppm"), before.freqCorrectionPpm, c.freqCorrectionPpm);
        changed(QStringLiteral("passband low"), before.audioLowHz, c.audioLowHz);
        changed(QStringLiteral("passband high"), before.audioHighHz, c.audioHighHz);
        changed(QStringLiteral("AGC"), before.agcMode, c.agcMode);
        changed(QStringLiteral("keep WAV"), before.keepSlotWav, c.keepSlotWav);
        changed(QStringLiteral("6-character grid"), before.txSixCharGrid, c.txSixCharGrid);
        changed(QStringLiteral("power calibration"), before.powerCalibrate, c.powerCalibrate);
        changed(QStringLiteral("hop bands"), before.hopBands.join(QLatin1Char(' ')), c.hopBands.join(QLatin1Char(' ')));
    }
}

// ---- engine signal handlers ----

void MainWindow::applyDebugLog() {
    const bool was = DebugLog::on();
    const QString folder = QDir(effectiveWorkDir()).filePath(QStringLiteral("debug-logs"));
    if (!DebugLog::instance().setFolder(m_debugLog ? folder : QString())) {
        onLogLine(tr("The debug log can't be written to %1").arg(folder));
        return;
    }
    if (!was && DebugLog::on()) {
        onLogLine(tr("Debug log on. It is kept for a week in %1").arg(folder));
        DebugLog::write(QStringLiteral("app"), QStringLiteral("version %1 on %2, radio %3, correction %4 ppm, passband %5 to %6 Hz")
            .arg(QCoreApplication::applicationVersion(), QSysInfo::prettyProductName(), m_cfg.radio)
            .arg(m_cfg.freqCorrectionPpm).arg(m_cfg.audioLowHz).arg(m_cfg.audioHighHz));
        logPcClock();
    }
}

// What Windows says about its own time keeping. Asks this computer only, not the internet.
void MainWindow::logPcClock() {
    m_clockLogged = QDateTime::currentDateTimeUtc();
#ifdef Q_OS_WIN
    auto* p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p] {
        DebugLog::write(QStringLiteral("clock"), QString::fromLocal8Bit(p->readAllStandardOutput()).trimmed());
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    p->start(QStringLiteral("w32tm"), {QStringLiteral("/query"), QStringLiteral("/status"), QStringLiteral("/verbose")});
#endif
}

void MainWindow::onLogLine(const QString& text) {
    DebugLog::write(QStringLiteral("log"), text);
    m_log->appendPlainText(QStringLiteral("%1  %2")
        .arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("HH:mm:ss")), text));
    for (const char* error : {"Connection error", "Decode error", "Transmit failed", "Decoder not found"})
        if (text.startsWith(QLatin1String(error))) m_reportThis->show();
}

QString MainWindow::diagnostics() const {
    const WsprConfig c = gatherConfig();
    QStringList out{
        tr("ArtemisWSPR %1 on %2").arg(QCoreApplication::applicationVersion(), QSysInfo::prettyProductName()),
        tr("Radio: %1, %2").arg(c.radio, m_connected ? tr("connected") : tr("not connected")),
        tr("Band: %1%2").arg(m_band->currentText(),
            c.bandHop ? tr(", hopping over %1").arg(c.hopBands.join(QLatin1Char(' '))) : QString()),
        tr("Passband: %1 to %2 Hz, AGC %3, deep %4, correction %5 ppm").arg(c.audioLowHz).arg(c.audioHighHz)
            .arg(c.agcMode, c.deepDecode ? tr("on") : tr("off")).arg(c.freqCorrectionPpm),
        tr("Transmit: %1, %2 W, automatic %3%, power calibration %4")
            .arg(m_txState == WsprRxEngine::TxOff ? tr("off") : tr("on")).arg(m_txPower->currentData().toDouble())
            .arg(m_txAuto->value()).arg(c.powerCalibrate ? tr("on") : tr("off")),
        tr("Upload: %1, %2").arg(c.uploadToWsprnet ? tr("on") : tr("off"), m_clockLabel->text()),
        QString(), tr("Latest log lines (UTC):")};
    const QStringList log = m_log->toPlainText().split(QLatin1Char('\n'));
    out += log.mid(std::max<qsizetype>(0, log.size() - 60));
    if (DebugLog::on()) {
        // GitHub takes about 65,000 characters.
        QStringList detail = DebugLog::instance().tail(300);
        qsizetype size = 0;
        for (const QString& l : detail) size += l.size() + 1;
        while (size > 45000) size -= detail.takeFirst().size() + 1;
        out << QString() << tr("Debug log (UTC):") << detail;
    }
    return QStringLiteral("```\n%1\n```\n").arg(scrubReport(out.join(QLatin1Char('\n')), c.reporterCall,
        c.reporterGrid, c.radioHost, c.radioSerial));
}

void MainWindow::reportBug() {
    QGuiApplication::clipboard()->setText(diagnostics());
    QDesktopServices::openUrl(bugReportUrl(QCoreApplication::applicationVersion(),
        m_cfg.radio == QLatin1String("hl2") ? tr("Hermes-Lite 2")
            : wsprIsAnan(m_cfg.radio) ? QString::fromLatin1(wsprAnanModel(m_cfg.radio)->name)
                                      : tr("SunSDR2 DX"), QSysInfo::prettyProductName()));
}

void MainWindow::onConnectionChanged(bool connected, const QString& detail) {
    m_connected = connected;
    m_connDot->setStyleSheet(connected ? QStringLiteral("color:#2b2; font-size:16px;")
                                       : QStringLiteral("color:#b33; font-size:16px;"));
    statusBar()->showMessage(connected ? tr("Connected — %1").arg(detail)
                                       : tr("Disconnected — %1").arg(detail));
    updateTxControls();
}

void MainWindow::onDspProgress(const QString& stage, int done, int total) {
    if (total > 0 && done < total)
        m_dspLabel->setText(tr("DSP: %1 %2/%3").arg(stage).arg(done).arg(total));
    else
        m_dspLabel->setText(tr("DSP: ready"));
}

void MainWindow::onSpots(const QList<WsprDecodeJob::Spot>& spots) {
    if (spots.isEmpty()) return;
    QList<CompanionState::Decode> fresh;
    while (m_spots->rowCount() > 5000) m_spots->removeRow(0);
    for (const auto& s : spots) {
        const WsprMessage m = parseWsprMessage(s.message);
        const auto path = gridPath(m_grid->text(), m.grid);

        int row = m_spots->rowCount();
        m_spots->insertRow(row);
        auto set = [&](int col, const QString& t) {
            m_spots->setItem(row, col, new QTableWidgetItem(t));
        };
        set(0, s.slotUtc.toString(QStringLiteral("HH:mm")));
        set(1, s.band);
        set(2, !m.type ? s.message : m.call.isEmpty() ? tr("<not known yet>") : m.call);
        set(3, m.grid);
        set(4, m.type ? wsprPowerText(m.dbm) : QString());
        set(5, QString::number(s.snr));
        set(6, QString::number(s.dt, 'f', 1));
        set(7, QString::number(s.freqMHz, 'f', 6));
        set(8, QString::number(s.drift));
        set(9, path ? QString::number(path->km, 'f', 0) : QString());
        set(10, path && path->km >= 1 ? tr("%1°").arg(path->azimuth, 0, 'f', 0) : QString());
        m_spots->scrollToBottom();
        fresh.append({s.slotUtc, s.band, m.type && !m.call.isEmpty() ? m.call : tr("<...>"), s.snr,
                      path ? int(std::lround(path->km)) : -1});
        m_waterfall->addLabel(s.slotUtc, s.freqMHz * 1e6 - wsprDialForBand(s.band),
                              m.type && !m.call.isEmpty() ? m.call : tr("<...>"));

        appendCsv(s);

        m_clock.add(s.slotUtc, s.dt);
    }

    std::sort(fresh.begin(), fresh.end(), [](const auto& a, const auto& b) { return a.snr > b.snr; });
    m_recent = fresh + m_recent;
    m_companion->announce(fresh);
    updateCompanion();

    const ClockHealth::Verdict v = m_clock.verdict();
    const QString verdict = v == ClockHealth::Good ? tr("good") : v == ClockHealth::Marginal ? tr("marginal")
        : v == ClockHealth::Bad ? tr("check clock") : tr("too few to tell");
    m_clockLabel->setText(tr("DT: %1 s (%2)").arg(m_clock.middle(), 0, 'f', 1).arg(verdict));
    m_clockLabel->setStyleSheet(QStringLiteral("font-size:15px; color:%1;")
        .arg(v == ClockHealth::Good ? QStringLiteral("#2b2") : v == ClockHealth::Bad ? QStringLiteral("#f55") : QStringLiteral("#ca3")));
    updateHelp();
}

// ---- CSV logging ----

QString MainWindow::effectiveWorkDir() const {
    return m_cfg.workDir.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("wspr-work"))
        : m_cfg.workDir;
}

QString MainWindow::csvPath() const {
    const QString dir = effectiveWorkDir();
    QDir().mkpath(dir);
    const QString day = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd"));
    return QDir(dir).filePath(QStringLiteral("wspr-spots-%1.csv").arg(day));
}

void MainWindow::appendCsv(const WsprDecodeJob::Spot& s) {
    const QString path = csvPath();
    const bool isNew = !QFile::exists(path);
    QFile f(path);
    if (!f.open(QIODevice::Append | QIODevice::Text)) return;
    QTextStream out(&f);
    if (isNew)
        out << "utc,rx_call,rx_grid,tx_message,snr,dt,freq_mhz,drift\n";
    out << s.slotUtc.toString(Qt::ISODate) << ','
        << m_call->text().trimmed().toUpper() << ','
        << m_grid->text().trimmed() << ','
        << '"' << QString(s.message).replace('"', "''") << '"' << ','
        << s.snr << ',' << QString::number(s.dt, 'f', 1) << ','
        << QString::number(s.freqMHz, 'f', 6) << ',' << s.drift << '\n';
}

void MainWindow::closeEvent(QCloseEvent* e) {
    saveSettings();
    stopEngine();
    m_companion->stop();
    e->accept();
}

} // namespace artemiswspr
