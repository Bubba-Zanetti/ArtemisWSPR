#pragma once
#include <QMainWindow>
#include <QDateTime>
#include <QRect>
#include "WsprConfig.h"
#include "WsprDecodeJob.h"
#include "Companion.h"
#include "ClockHealth.h"

class QComboBox;
class QLineEdit;
class QCheckBox;
class QPushButton;
class QPlainTextEdit;
class QTableWidget;
class QLabel;
class QGroupBox;
class QThread;
class QSpinBox;
class QDockWidget;

namespace artemiswspr {

class WsprRxEngine;
class WaterfallWidget;
class CycleIndicator;
class SpotDbPanel;

// The ArtemisWSPR desktop window. Top toolbar: radio connect, band, call/grid,
// upload checkbox, deep-decode. Centre: live waterfall + the 2-minute cycle
// indicator + a clock/DT health readout. Below: a spots table (also logged to
// CSV) and a scrolling status log. Settings dialog holds the rest.
//
// The engine runs on its own thread; the window talks to it only through
// queued signals/slots, so decode QProcess churn never stutters the UI.
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

private slots:
    void onConnectClicked();
    void onBandChanged();
    void onHopToggled(bool on);
    void onEngineBand(const QString& band, const QString& detail);
    void onUploadToggled(bool on);
    void onSettings();
    void onDeepToggled(bool on);
    void onStationEdited();
    void markStation();
    void onTxEnableClicked();
    void onTxNextClicked();
    void onTuneClicked();

    // from engine
    void onLogLine(const QString& text);
    void onConnectionChanged(bool connected, const QString& detail);
    void onSpots(const QList<artemiswspr::WsprDecodeJob::Spot>& spots);
    void onDspProgress(const QString& stage, int done, int total);
    void onTxState(int state, double toneHz);
    void onTxPower(double watts, double swr);

private:
    void buildUi();
    void updateFrequencyTitle();
    void applyDebugLog();                    // m_debugLog -> file
    void logPcClock();
    QString diagnostics() const;             // for a bug report, with private details taken out
    void reportBug();
    void applyPassband();                    // m_cfg passband -> waterfall and engine
    void updateTxControls();
    void updateHelp();                       // hover help, for what can be done just now
    QString txFrequency() const;             // middle of our signal, "7.040131 MHz"
    void fillPowerList(double watts);        // the steps this radio offers
    QStringList txBands() const;             // where Enable TX would let it transmit
    void loadSettings();
    void saveSettings();
    void savePowerCal();
    WsprConfig gatherConfig() const;          // toolbar + stored config -> WsprConfig
    void startEngine();
    void stopEngine();
    void appendCsv(const WsprDecodeJob::Spot& s);
    QString csvPath() const;
    QString effectiveWorkDir() const;         // configured dir, or wspr-work beside the app
    void closeEvent(QCloseEvent*) override;
    void showEvent(QShowEvent*) override;
    void changeEvent(QEvent*) override;
    void updateCompanion();                   // tray, taskbar and mini window
    void bringToFront();
    void fitSpotPanelLater();
    void fitSpotPanel();                      // widen or narrow the window for the panel

    // toolbar / header
    QComboBox*   m_band = nullptr;
    QLineEdit*   m_call = nullptr;
    QLineEdit*   m_grid = nullptr;
    QCheckBox*   m_hop = nullptr;
    QCheckBox*   m_upload = nullptr;
    QCheckBox*   m_deep = nullptr;
    QPushButton* m_connect = nullptr;
    QLabel*      m_connDot = nullptr;
    QLabel*      m_dspLabel = nullptr;
    QGroupBox*   m_healthBox = nullptr;
    QLabel*      m_clockLabel = nullptr;   // DT health

    // centre
    QGroupBox*       m_wfBox = nullptr;      // title shows the tuned frequency
    WaterfallWidget* m_waterfall = nullptr;
    CycleIndicator*  m_cycle = nullptr;

    // transmit
    QPushButton* m_txEnable = nullptr;
    QPushButton* m_txNext = nullptr;
    QPushButton* m_txTune = nullptr;
    QComboBox*   m_txPower = nullptr;
    QSpinBox*    m_txFreq = nullptr;     // middle of our signal above the dial; minimum = random
    QSpinBox*    m_txAuto = nullptr;
    QLabel*      m_txStatus = nullptr;
    QPushButton* m_settingsBtn = nullptr;
    int          m_txState = 0;        // WsprRxEngine::TxState
    double       m_txTone = 0;

    // bottom
    QTableWidget*   m_spots = nullptr;
    QPushButton*    m_clearSpots = nullptr;
    QPushButton*    m_reportThis = nullptr;  // appears after an error
    QPlainTextEdit* m_log = nullptr;

    // WSPRnet spots, at the right
    SpotDbPanel* m_spotDb = nullptr;
    QDockWidget* m_spotDock = nullptr;
    int          m_spotGrowth = 0;     // width added to the window for the panel
    int          m_spotShift = 0;      // how far left the window moved to make room
    QRect        m_spotBefore;         // window position and size before it opened
    bool         m_spotFitted = false; // the window currently allows for the panel

    // engine
    WsprRxEngine* m_engine = nullptr;
    QThread*      m_engineThread = nullptr;
    bool          m_connected = false;

    bool m_debugLog = false;
    QDateTime m_clockLogged;
    Companion* m_companion = nullptr;
    QList<CompanionState::Decode> m_recent;   // newest first, about the last hour

    QStringList m_hopTxBands;
    WsprConfig m_cfg;     // persisted config (radio/receive/decode/logging)
    ClockHealth m_clock;
};

} // namespace artemiswspr
