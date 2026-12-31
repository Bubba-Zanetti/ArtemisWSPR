#pragma once
#include <QString>
#include <QStringList>
#include "WsprPowerCal.h"

namespace artemiswspr {

// Everything the live-RX engine needs. Milestone 2 is single-band RX; the band
// list and hopping fields are carried now so the scheduler (Milestone 4) has a
// stable shape to grow into.
struct WsprConfig {
    // --- radio ---
    QString radio = QStringLiteral("sunsdr");  // backend: "sunsdr", "hl2" or an ANAN model (WsprBands.h)
    QString radioHost;                        // radio IPv4, e.g. "192.168.1.50"
    quint16 radioPort = 0;                     // 0 = backend default control port
    QString radioSerial;                       // optional; selects freq calibration

    // --- station identity (for spot logging / wsprnet reporting) ---
    QString reporterCall;                      // your callsign, e.g. "VK3ABC"
    QString reporterGrid;                      // your 4/6-char Maidenhead locator

    // --- receive ---
    QStringList bands = {QStringLiteral("20m")}; // bands to receive; [0] used in M2
    bool   bandHop = false;                    // change band every slot (see wsprHopBand)
    QStringList hopBands;                      // bands to hop over; empty = `bands`
    double freqCorrectionPpm = 0;              // how fast the radio's clock runs: + = spots read low
    // USB audio passband handed to the backend slice. The WSPR window is
    // 1400-1600 Hz; a little margin either side helps the decoder's search.
    int    audioLowHz  = 1300;
    int    audioHighHz = 1700;
    QString agcMode = QStringLiteral("off");   // WSPR wants flat gain, no AGC pumping
    int    agcThresholdDb = 70;

    // --- decode ---
    QString wsprdExe;                          // path to wsprd(.exe); default: next to engine
    QString workDir;                           // where slot WAVs + wsprd files live
    bool    deepDecode = false;                // wsprd -d: slower, a few more spots
    bool    keepSlotWav = false;               // keep each slot WAV (debugging) instead of deleting

    // --- transmit (Milestone 4) ---
    // SAFETY: nothing in this struct can key a radio. Arming is a runtime action
    // (WsprRxEngine::armTx) and is never stored or restored.
    int     txPowerPercent = 20;               // backend TX power (%); real W depends on radio+cal
    double  txAmplitude = 0.5;                 // transmit audio peak; sets the power on the HL2
    bool    powerCalibrate = false;            // learn the power settings from the radio's reading
    WsprPowerCalMap powerCal;                  // what has been learned
    int     txFractionPercent = 20;            // share of 2-min slots to transmit on
    int     txReportDbm = 23;                  // power field in the WSPR message (dBm);
                                               // MUST equal real radiated power (regulatory + wsprnet)
    bool    txSixCharGrid = false;             // also send the 6-character grid, alternating
    int     txLeadInMs = 1000;                 // silence before the first symbol (DT)

    // --- upload ---
    bool    uploadToWsprnet = false;           // POST spots to wsprnet.org (later sub-step)
};

} // namespace artemiswspr
