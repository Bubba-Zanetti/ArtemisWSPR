#include "SettingsDialog.h"
#include "HelpText.h"
#include "WsprBands.h"

#include "core/backends/hl2/Hl2Discovery.h"

#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <cmath>

namespace artemiswspr {

SettingsDialog::SettingsDialog(const WsprConfig& cfg, const QStringList& hopTx, const CompanionPrefs& companion,
                               bool debugLog, QWidget* parent)
    : QDialog(parent), m_cfg(cfg) {
    setWindowTitle(tr("ArtemisWSPR Settings"));
    setModal(true);

    auto* outer = new QVBoxLayout(this);
    auto* columns = new QHBoxLayout();
    outer->addLayout(columns);
    auto* root = new QVBoxLayout();
    columns->addLayout(root);
    auto* right = new QVBoxLayout();
    columns->addLayout(right);

    // --- Radio ---
    auto* gRadio = new QGroupBox(tr("Radio"), this);
    auto* fRadio = new QFormLayout(gRadio);
    m_radio = new QComboBox(gRadio);
    m_radio->addItem(tr("SunSDR2 DX"), QStringLiteral("sunsdr"));
    m_radio->addItem(tr("Hermes-Lite 2"), QStringLiteral("hl2"));
    m_radio->addItem(tr("ANAN-G2"), QStringLiteral("anan-g2"));
    m_radio->addItem(tr("ANAN-G2-1K"), QStringLiteral("anan-g2-1k"));
    m_radio->addItem(tr("ANAN-7000DLE"), QStringLiteral("anan-7000dle"));
    m_radio->addItem(tr("ANAN-8000DLE"), QStringLiteral("anan-8000dle"));
    int ri = m_radio->findData(cfg.radio);
    m_radio->setCurrentIndex(ri < 0 ? 0 : ri);
    m_host = new QLineEdit(cfg.radioHost, gRadio);
    m_port = new QSpinBox(gRadio);
    m_port->setRange(0, 65535);
    m_port->setValue(cfg.radioPort);
    m_port->setSpecialValueText(tr("default"));
    m_serial = new QLineEdit(cfg.radioSerial, gRadio);
    m_serial->setPlaceholderText(tr("optional — selects freq calibration"));
    m_radio->setToolTip(tr("The radio you have. Changing it disconnects."));
    m_port->setToolTip(tr("Leave at default unless your radio's network port has been changed."));
    m_serial->setToolTip(tr("Usually left empty."));
    fRadio->addRow(tr("Model:"), m_radio);
    m_find = new QPushButton(tr("Find radio"), gRadio);
    m_found = new QComboBox(gRadio);
    m_found->setToolTip(tr("The radios Find radio found. Choose one to fill in its address."));
    m_findStatus = new QLabel(gRadio);
    m_findStatus->setWordWrap(true);
    m_findStatus->setStyleSheet(QStringLiteral("color:#789;"));
    fRadio->addRow(QString(), m_find);
    fRadio->addRow(QString(), m_found);
    fRadio->addRow(QString(), m_findStatus);
    m_found->hide();
    m_findStatus->hide();
    auto showFind = [this] {
        const bool hl2 = wsprIsHl2(m_radio->currentData().toString());
        m_find->setVisible(hl2);
        if (!hl2) { m_found->hide(); m_findStatus->hide(); }
        const QString radio = m_radio->currentData().toString();
        setHelp(m_host, hl2 ? tr("The Hermes-Lite 2's address on your network. Find radio fills it in.")
                : wsprIsAnan(radio) ? tr("The %1's address on your network, as Thetis or your router shows it.")
                                          .arg(m_radio->currentText())
                                    : tr("The SunSDR2's address on your network, as shown in the radio's own settings."));
        m_find->setToolTip(tr("Looks on your network for a Hermes-Lite 2. It doesn't connect."));
        m_host->setPlaceholderText(hl2 ? tr("press Find radio, or type its address")
                                       : QStringLiteral("192.168.1.50"));
    };
    connect(m_radio, &QComboBox::currentIndexChanged, this, showFind);
    connect(m_find, &QPushButton::clicked, this, &SettingsDialog::findRadios);
    connect(m_found, &QComboBox::currentIndexChanged, this, [this](int i) {
        const QStringList d = m_found->itemData(i).toStringList();
        if (d.size() != 2) return;
        m_host->setText(d[0]);
        m_serial->setText(d[1]);
    });
    showFind();
    fRadio->addRow(tr("Host/IP:"), m_host);
    fRadio->addRow(tr("Control port:"), m_port);
    fRadio->addRow(tr("Serial:"), m_serial);
    m_ppm = new QDoubleSpinBox(gRadio);
    m_ppm->setRange(-50.0, 50.0);
    m_ppm->setDecimals(3);
    m_ppm->setSingleStep(0.01);
    m_ppm->setSuffix(tr(" ppm"));
    m_ppm->setValue(cfg.freqCorrectionPpm);
    m_ppm->setToolTip(tr("Applies to receive and transmit, as soon as you press OK. If stations of known frequency "
                         "are spotted too low, or yours is heard too high, raise this."));
    fRadio->addRow(tr("Frequency correction:"), m_ppm);
    auto* ppmNote = new QLabel(gRadio);
    ppmNote->setStyleSheet(QStringLiteral("color:#789;"));
    fRadio->addRow(QString(), ppmNote);
    // In Hz, so that a slipped decimal point is easy to see.
    auto showPpm = [ppmNote](double ppm) {
        auto hz = [ppm](const char* band) { return -ppm * 1e-6 * wsprDialForBand(QString::fromLatin1(band)); };
        ppmNote->setText(ppm == 0 ? tr("No correction")
            : tr("Moves the radio %1: %2 Hz on 40m, %3 Hz on 20m").arg(ppm < 0 ? tr("up") : tr("down"))
                  .arg(std::abs(hz("40m")), 0, 'f', 1).arg(std::abs(hz("20m")), 0, 'f', 1));
    };
    showPpm(cfg.freqCorrectionPpm);
    connect(m_ppm, &QDoubleSpinBox::valueChanged, ppmNote, showPpm);
    root->addWidget(gRadio);

    // --- Receive ---
    auto* gRx = new QGroupBox(tr("Receive"), this);
    auto* fRx = new QFormLayout(gRx);
    m_lowHz = new QSpinBox(gRx);
    m_lowHz->setRange(0, 6000); m_lowHz->setSuffix(tr(" Hz")); m_lowHz->setValue(cfg.audioLowHz);
    m_highHz = new QSpinBox(gRx);
    m_highHz->setRange(0, 6000); m_highHz->setSuffix(tr(" Hz")); m_highHz->setValue(cfg.audioHighHz);
    m_agc = new QComboBox(gRx);
    for (const char* m : {"off", "slow", "med", "fast"}) m_agc->addItem(QString::fromLatin1(m));
    int ai = m_agc->findText(cfg.agcMode, Qt::MatchFixedString);
    m_agc->setCurrentIndex(ai < 0 ? 0 : ai);
    const QString pass = tr("Which audio the decoder hears. Keep 1400 to 1600 Hz inside it. You can also drag the green bar above the waterfall.");
    m_lowHz->setToolTip(pass);
    m_highHz->setToolTip(pass);
    m_agc->setToolTip(tr("Automatic gain. Leave it off: WSPR signals are better without it, and quiet audio is raised anyway."));
    fRx->addRow(tr("Passband low:"), m_lowHz);
    fRx->addRow(tr("Passband high:"), m_highHz);
    fRx->addRow(tr("AGC:"), m_agc);
    auto* rxNote = new QLabel(tr("WSPR window is 1400–1600 Hz; a little margin helps the search. "
                                 "AGC off keeps gain flat (recommended)."), gRx);
    rxNote->setWordWrap(true);
    rxNote->setStyleSheet(QStringLiteral("color:#789;"));
    fRx->addRow(rxNote);
    root->addWidget(gRx);

    // --- Band hopping ---
    auto* gHop = new QGroupBox(tr("Band hopping"), this);
    auto* hop = new QGridLayout(gHop);
    hop->addWidget(new QLabel(tr("Listen"), gHop), 0, 1);
    hop->addWidget(new QLabel(tr("Transmit"), gHop), 0, 2);
    int row = 1;
    for (const WsprBand& b : wsprBands()) {
        auto* rx = new QCheckBox(gHop);
        auto* tx = new QCheckBox(gHop);
        rx->setAccessibleName(tr("Listen on %1").arg(b.name));
        tx->setAccessibleName(tr("Transmit on %1").arg(b.name));
        const bool may = wsprTxAllowed(b.name);
        rx->setChecked(cfg.hopBands.contains(b.name));
        tx->setChecked(may && rx->isChecked() && hopTx.contains(b.name));
        tx->setEnabled(may && rx->isChecked());
        rx->setToolTip(tr("Listen on %1 when its turn comes.").arg(b.name));
        auto txHelp = [tx, name = b.name, licences = wsprTxLicences(b.name)](bool listening) {
            setHelp(tx, listening ? tr("Allow transmitting on %1 while hopping. Licence needed: %2").arg(name, licences)
                                  : tr("Tick Listen for %1 first. Licence needed: %2").arg(name, licences));
        };
        txHelp(rx->isChecked());
        connect(rx, &QCheckBox::toggled, tx, txHelp);
        connect(rx, &QCheckBox::toggled, tx, [tx, may](bool on) {
            tx->setEnabled(on && may);
            if (!on) tx->setChecked(false);
        });
        hop->addWidget(new QLabel(b.name, gHop), row, 0);
        hop->addWidget(rx, row, 1);
        hop->addWidget(tx, row, 2);
        if (!may) {
            tx->hide();
            hop->addWidget(new QLabel(tr("receive only"), gHop), row, 2);
        }
        ++row;
        m_hopRx << rx;
        m_hopTx << tx;
    }
    auto* hopNote = new QLabel(tr("Used when Hop is ticked on the main window. Bands follow the "
                                  "worldwide 20-minute rota. Tick Transmit only for bands your "
                                  "antenna is tuned for; it still needs Enable TX."), gHop);
    hopNote->setWordWrap(true);
    hopNote->setStyleSheet(QStringLiteral("color:#789;"));
    hop->addWidget(hopNote, row, 0, 1, 3);
    right->addWidget(gHop);

    // --- Transmit ---
    auto* gTx = new QGroupBox(tr("Transmit"), this);
    auto* fTx = new QVBoxLayout(gTx);
    m_sixChar = new QCheckBox(tr("Send the 6-character grid every other time"), gTx);
    m_sixChar->setChecked(cfg.txSixCharGrid);
    m_sixChar->setToolTip(tr("Needs a 6-character grid. Fewer stations can read the second message. "
                             "Calls with a slash always do this."));
    fTx->addWidget(m_sixChar);
    m_powerCal = new QCheckBox(tr("Calibrate power from the radio's own reading"), gTx);
    m_powerCal->setChecked(cfg.powerCalibrate);
    m_powerCal->setToolTip(tr("After each transmission or Tune, corrects the next one at that band and power.\n"
                              "Only as accurate as the radio's sensor."));
    fTx->addWidget(m_powerCal);
    m_forgetCal = new QPushButton(tr("Forget power calibration"), gTx);
    m_forgetCal->setEnabled(!cfg.powerCal.isEmpty());
    m_forgetCal->setToolTip(tr("Start again, for example after changing the radio."));
    connect(m_forgetCal, &QPushButton::clicked, this, [this] {
        m_cfg.powerCal.clear();
        m_forgetCal->setEnabled(false);
        m_forgetCal->setText(tr("Will be forgotten when you press OK"));
    });
    fTx->addWidget(m_forgetCal, 0, Qt::AlignLeft);
    right->addWidget(gTx);

    // --- While minimized ---
    auto* gMini = new QGroupBox(tr("While minimized"), this);
    auto* fMini = new QVBoxLayout(gMini);
    m_mini = new QCheckBox(tr("Show the mini window"), gMini);
    m_mini->setChecked(companion.mini);
    m_mini->setToolTip(tr("A small window, always on top, with the time slot, band and last few stations."));
    fMini->addWidget(m_mini);
    auto* dxRow = new QHBoxLayout();
    m_dxAlert = new QCheckBox(tr("Pop up for a new station beyond"), gMini);
    m_dxAlert->setChecked(companion.dxAlert);
    m_dxAlert->setToolTip(tr("Whether minimized or not. Each station once per band, until the program closes."));
    m_dxKm = new QSpinBox(gMini);
    m_dxKm->setToolTip(tr("How far away a station must be, measured from your grid square."));
    m_dxKm->setRange(100, 20000);
    m_dxKm->setSingleStep(500);
    m_dxKm->setSuffix(tr(" km"));
    m_dxKm->setValue(companion.dxKm);
    m_dxKm->setEnabled(companion.dxAlert);
    m_dxKm->setAccessibleName(tr("Pop-up distance"));
    connect(m_dxAlert, &QCheckBox::toggled, m_dxKm, &QWidget::setEnabled);
    dxRow->addWidget(m_dxAlert);
    dxRow->addWidget(m_dxKm);
    dxRow->addStretch();
    fMini->addLayout(dxRow);
    right->addWidget(gMini);
    right->addStretch();

    // --- Logging ---
    auto* gLog = new QGroupBox(tr("Logging"), this);
    auto* fLog = new QFormLayout(gLog);
    m_workDir = new QLineEdit(cfg.workDir, gLog);
    m_workDir->setPlaceholderText(tr("default: ./wspr-work next to the app"));
    m_keepWav = new QCheckBox(tr("Keep each slot WAV after decoding (debug audio)"), gLog);
    m_keepWav->setChecked(cfg.keepSlotWav);
    m_workDir->setToolTip(tr("Where station lists, recordings and debug logs are kept."));
    m_keepWav->setToolTip(tr("Saves the audio of every cycle received, about 80 MB an hour. They are never deleted for you."));
    fLog->addRow(tr("Work dir:"), m_workDir);
    fLog->addRow(QString(), m_keepWav);
    m_debugLog = new QCheckBox(tr("Keep a detailed debug log for a week"), gLog);
    m_debugLog->setChecked(debugLog);
    m_debugLog->setToolTip(tr("For finding faults. Written to debug-logs in the work folder, on this computer only. "
                              "Copy diagnostics then includes its latest lines."));
    fLog->addRow(QString(), m_debugLog);
    root->addWidget(gLog);
    root->addStretch();

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(bb);
    finishHelp(this);
}

// Ask the network which Hermes-Lite 2 radios are on it. Only listens for answers;
// it does not connect.
void SettingsDialog::findRadios() {
    using AetherSDR::hl2::Hl2Discovery;
    if (!m_discovery) {
        m_discovery = new Hl2Discovery(this);
        connect(m_discovery, &Hl2Discovery::radioDiscovered, this, [this](const AetherSDR::RadioInfo& r) {
            const QString ip = r.address.toString();
            for (int i = 0; i < m_found->count(); ++i)
                if (m_found->itemData(i).toStringList().value(0) == ip) return;
            m_found->addItem(r.inUse || r.status == QLatin1String("In_Use")
                                 ? tr("%1 (in use by another program)").arg(ip) : ip,
                             QStringList{ip, r.serial});
            m_found->show();
        });
    }
    m_found->clear();
    m_found->hide();
    m_find->setEnabled(false);
    m_findStatus->setText(tr("Searching…"));
    m_findStatus->show();
    m_discovery->start(1000);
    QTimer::singleShot(4000, this, [this] {
        m_discovery->stop();
        m_find->setEnabled(true);
        m_findStatus->setText(m_found->count() == 1 ? tr("Found it. Its address is filled in below.")
            : m_found->count() ? tr("Found %1. Choose one above.").arg(m_found->count())
            : tr("Nothing answered. Check its power and network cable, close other SDR programs, "
                 "and allow this app through Windows Firewall."));
        // A form layout does not make room for wrapped text by itself.
        m_findStatus->setMinimumHeight(m_findStatus->heightForWidth(m_findStatus->width()));
    });
}

WsprConfig SettingsDialog::config() const {
    WsprConfig c = m_cfg;
    c.radio       = m_radio->currentData().toString();
    c.radioHost   = m_host->text().trimmed();
    c.radioPort   = quint16(m_port->value());
    c.radioSerial = m_serial->text().trimmed();
    c.audioLowHz  = m_lowHz->value();
    c.audioHighHz = m_highHz->value();
    c.agcMode     = m_agc->currentText();
    c.freqCorrectionPpm = m_ppm->value();
    c.txSixCharGrid = m_sixChar->isChecked();
    c.powerCalibrate = m_powerCal->isChecked();
    c.hopBands.clear();
    for (int i = 0; i < m_hopRx.size(); ++i)
        if (m_hopRx[i]->isChecked()) c.hopBands << wsprBands()[i].name;
    c.workDir     = m_workDir->text().trimmed();
    c.keepSlotWav = m_keepWav->isChecked();
    return c;
}

bool SettingsDialog::debugLog() const { return m_debugLog->isChecked(); }

CompanionPrefs SettingsDialog::companionPrefs() const {
    return {m_mini->isChecked(), m_dxAlert->isChecked(), m_dxKm->value()};
}

QStringList SettingsDialog::hopTxBands() const {
    QStringList out;
    for (int i = 0; i < m_hopTx.size(); ++i)
        if (m_hopTx[i]->isChecked()) out << wsprBands()[i].name;
    return out;
}

} // namespace artemiswspr
