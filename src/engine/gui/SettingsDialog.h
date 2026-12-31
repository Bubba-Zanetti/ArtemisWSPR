#pragma once
#include <QDialog>
#include "WsprConfig.h"
#include "Companion.h"
#include <QList>

class QComboBox;
class QLineEdit;
class QSpinBox;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
namespace AetherSDR::hl2 { class Hl2Discovery; }

namespace artemiswspr {

// Settings for everything that isn't on the main toolbar: radio host/serial,
// frequency correction, receive passband + AGC, the bands to hop over, work dir /
// keep-WAV. Transmit controls are on the main window, where their state shows.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const WsprConfig& cfg, const QStringList& hopTxBands, const CompanionPrefs& companion, bool debugLog,
                   QWidget* parent = nullptr);

    // The edited config (radio/receive/decode/logging fields only; band, call,
    // grid, upload and the live band live on the main window).
    WsprConfig config() const;
    CompanionPrefs companionPrefs() const;
    bool debugLog() const;
    QStringList hopTxBands() const;      // of the hop bands, those to transmit on

private:
    void findRadios();
    // Radio
    QComboBox* m_radio = nullptr;
    QLineEdit* m_host = nullptr;
    QSpinBox*  m_port = nullptr;
    QLineEdit* m_serial = nullptr;
    QPushButton* m_find = nullptr;       // Hermes-Lite 2 only
    QComboBox* m_found = nullptr;
    QLabel* m_findStatus = nullptr;
    AetherSDR::hl2::Hl2Discovery* m_discovery = nullptr;
    // Receive
    QSpinBox*  m_lowHz = nullptr;
    QSpinBox*  m_highHz = nullptr;
    QComboBox* m_agc = nullptr;
    QDoubleSpinBox* m_ppm = nullptr;
    // Band hopping, one entry per wsprBands()
    QList<QCheckBox*> m_hopRx, m_hopTx;
    // Transmit
    QCheckBox* m_sixChar = nullptr;
    QCheckBox* m_powerCal = nullptr;
    QPushButton* m_forgetCal = nullptr;
    // Logging / display
    QLineEdit* m_workDir = nullptr;
    QCheckBox* m_keepWav = nullptr;
    QCheckBox* m_debugLog = nullptr;
    // While minimized
    QCheckBox* m_mini = nullptr;
    QCheckBox* m_dxAlert = nullptr;
    QSpinBox* m_dxKm = nullptr;

    WsprConfig m_cfg;   // seed; non-edited fields pass through
};

} // namespace artemiswspr
