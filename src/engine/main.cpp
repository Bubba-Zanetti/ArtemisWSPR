#include <QCoreApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

#include <cstdio>

#include "WsprConfig.h"
#include "WsprRxEngine.h"
#include "WsprTxEngine.h"
#include "WsprTxScheduler.h"
#include "WsprBands.h"

#include <QDateTime>

using namespace artemiswspr;

// Print the transmit plan for the next few slots WITHOUT touching a radio. This
// is the offline way to inspect exactly what the TX chain would key: the WSPR
// message, the audio it synthesises, and the ordered backend verb sequence, plus
// how the scheduler spreads TX across slots and bands. Nothing is transmitted.
static int runTxDryRun(const WsprConfig& cfg)
{
    QTextStream o(stdout);
    WsprTxEngine tx(cfg);
    const QString msg = tx.messages().join(QStringLiteral("\" then \""));

    o << "ArtemisWSPR TX dry-run (NO RADIO, NOTHING TRANSMITTED)\n";
    o << "  message     : \"" << msg << "\"  (" << cfg.txReportDbm << " dBm reported)\n";
    o << "  bands       : " << cfg.bands.join(QStringLiteral(", "))
      << (cfg.bandHop ? QStringLiteral("  [band-hop ON]") : QString()) << "\n";
    o << "  tx fraction : " << cfg.txFractionPercent << "%   tx power : "
      << cfg.txPowerPercent << "%\n";
    o << "\n";

    // Validate/synthesise one slot so audio problems show up here, not on air.
    const double dial0 = wsprDialForBand(cfg.bands.value(0, QStringLiteral("20m")));
    const WsprTxEngine::Plan plan = tx.planSlot(dial0);
    if (!plan.valid) {
        QTextStream(stderr) << "error: cannot build TX slot: " << plan.error << "\n";
        return 3;
    }
    o << "Slot audio (" << cfg.bands.value(0) << ", dial "
      << QString::number(dial0 / 1e6, 'f', 6) << " MHz):\n";
    o << "  samples " << plan.mono.size() << " @ " << plan.sampleRateHz
      << " Hz  = " << QString::number(plan.durationSec, 'f', 1) << " s keyed, peak "
      << QString::number(plan.peak, 'f', 3) << "\n";
    o << "  backend verb sequence that WOULD be issued:\n";
    for (const QString& v : plan.sequence) o << "    " << v << "\n";
    o << "\n";

    // Show how the scheduler spreads the next 12 slots over TX/RX and bands.
    qint64 lastTx = -1;
    const qint64 nowSlot = QDateTime::currentSecsSinceEpoch() / 120;
    o << "Next 12 slots from now (slot = even UTC minute):\n";
    for (int i = 0; i < 12; ++i) {
        const qint64 idx = nowSlot + i;
        const QString band = cfg.bandHop ? wsprHopBand(idx, cfg.bands) : cfg.bands.value(0);
        const bool transmit = wsprTxAllowed(band)
            && wsprAutoTransmit(idx, cfg.txFractionPercent, lastTx, quint32(qHash(cfg.reporterCall)));
        if (transmit) lastTx = idx;
        const QDateTime t = QDateTime::fromSecsSinceEpoch(idx * 120, Qt::UTC);
        o << "  " << t.toString(QStringLiteral("hh:mm")) << " UTC  " << band
          << "  " << (transmit ? "TX" : "RX") << "\n";
    }
    o.flush();
    return 0;
}

int main(int argc, char** argv)
{
    // Unbuffered stdout: when the receiver's output is redirected to a file (or
    // a pipe), the C runtime block-buffers it, so per-slot lines would otherwise
    // only appear in chunks. WSPR output is low-volume, so no-buffering is free
    // and lets an operator watch slots scroll live.
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("ArtemisWSPR"));
    QCoreApplication::setApplicationVersion(QStringLiteral(ARTEMISWSPR_VERSION));

    QCommandLineParser p;
    p.setApplicationDescription(
        "ArtemisWSPR live receiver: connects a SunSDR2 DX (Milestone 2), a\n"
        "Hermes-Lite 2 (Milestone 3) or an ANAN radio via the ArtemisSDR-NXT backend, receives WSPR\n"
        "on one band in USB, and decodes each 2-minute slot with wsprd.");
    p.addHelpOption();
    p.addVersionOption();

    const QCommandLineOption radio({QStringLiteral("radio")},
        QStringLiteral("Radio backend: sunsdr, hl2, anan-g2, anan-g2-1k, anan-7000dle or "
                       "anan-8000dle (default sunsdr)."),
        QStringLiteral("radio"), QStringLiteral("sunsdr"));
    const QCommandLineOption host({QStringLiteral("host")},
        QStringLiteral("Radio IPv4 address (required)."), QStringLiteral("ip"));
    const QCommandLineOption band({QStringLiteral("band")},
        QStringLiteral("WSPR band, e.g. 20m (default 20m)."), QStringLiteral("band"),
        QStringLiteral("20m"));
    const QCommandLineOption call({QStringLiteral("call")},
        QStringLiteral("Your callsign (spot logging / wsprnet)."), QStringLiteral("call"));
    const QCommandLineOption grid({QStringLiteral("grid")},
        QStringLiteral("Your Maidenhead grid."), QStringLiteral("grid"));
    const QCommandLineOption serial({QStringLiteral("serial")},
        QStringLiteral("Radio serial (selects frequency calibration)."), QStringLiteral("serial"));
    const QCommandLineOption wsprd({QStringLiteral("wsprd")},
        QStringLiteral("Path to the wsprd executable (default: next to this program)."),
        QStringLiteral("path"));
    const QCommandLineOption workdir({QStringLiteral("workdir")},
        QStringLiteral("Directory for slot WAVs + wsprd files (default: ./wspr-work)."),
        QStringLiteral("dir"));
    const QCommandLineOption deep({QStringLiteral("deep")},
        QStringLiteral("Deeper (slower) decode (wsprd -d)."));
    const QCommandLineOption low({QStringLiteral("low")},
        QStringLiteral("USB audio passband low edge, Hz (default 1300)."), QStringLiteral("hz"));
    const QCommandLineOption high({QStringLiteral("high")},
        QStringLiteral("USB audio passband high edge, Hz (default 1700)."), QStringLiteral("hz"));
    const QCommandLineOption bandHop({QStringLiteral("band-hop")},
        QStringLiteral("Change band every slot, using the bands given with --band."));
    const QCommandLineOption txDryRun({QStringLiteral("tx-dry-run")},
        QStringLiteral("Print the transmit plan for the next slots and exit. "
                       "Touches no radio; transmits nothing."));
    const QCommandLineOption dbm({QStringLiteral("dbm")},
        QStringLiteral("WSPR power report in dBm (default 23). MUST equal real radiated power."),
        QStringLiteral("dbm"), QStringLiteral("23"));
    const QCommandLineOption txPower({QStringLiteral("tx-power")},
        QStringLiteral("Backend TX power, percent (default 20)."), QStringLiteral("pct"),
        QStringLiteral("20"));
    const QCommandLineOption txFraction({QStringLiteral("tx-fraction")},
        QStringLiteral("Share of slots to transmit on, percent (default 20)."),
        QStringLiteral("pct"), QStringLiteral("20"));
    p.addOptions({radio, host, band, call, grid, serial, wsprd, workdir, deep, low, high,
                  bandHop, txDryRun, dbm, txPower, txFraction});
    p.process(app);

    QTextStream err(stderr);
    const QString radioKind = p.value(radio).toLower();
    if (radioKind != QStringLiteral("sunsdr") && radioKind != QStringLiteral("hl2")
        && !wsprIsAnan(radioKind)) {
        err << "error: --radio must be 'sunsdr', 'hl2', 'anan-g2', 'anan-g2-1k', "
               "'anan-7000dle' or 'anan-8000dle' (got '"
            << p.value(radio) << "').\n";
        return 2;
    }

    WsprConfig cfg;
    cfg.radio = radioKind;
    cfg.radioHost = p.value(host);
    cfg.bands = p.values(band).isEmpty() ? QStringList{QStringLiteral("20m")}
                                         : p.values(band);
    cfg.bandHop = p.isSet(bandHop);
    cfg.reporterCall = p.value(call);
    cfg.reporterGrid = p.value(grid);
    cfg.radioSerial = p.value(serial);
    cfg.deepDecode = p.isSet(deep);
    if (p.isSet(low))  cfg.audioLowHz  = p.value(low).toInt();
    if (p.isSet(high)) cfg.audioHighHz = p.value(high).toInt();
    cfg.txReportDbm = p.value(dbm).toInt();
    cfg.txPowerPercent = p.value(txPower).toInt();
    cfg.txFractionPercent = p.value(txFraction).toInt();

    // Transmit dry-run: plan only, no radio, nothing transmitted.
    if (p.isSet(txDryRun)) {
        if (cfg.reporterCall.isEmpty() || cfg.reporterGrid.isEmpty()) {
            err << "error: --tx-dry-run needs --call and --grid to build the message.\n";
            return 2;
        }
        return runTxDryRun(cfg);
    }

    if (!p.isSet(host)) {
        err << "error: --host is required (radio IP address).\n";
        return 2;
    }

    cfg.workDir = p.isSet(workdir)
        ? p.value(workdir)
        : QDir(QDir::currentPath()).filePath(QStringLiteral("wspr-work"));

    cfg.wsprdExe = p.isSet(wsprd) ? p.value(wsprd) : QString();
    if (cfg.wsprdExe.isEmpty()) {
        // Default: wsprd(.exe) next to this executable.
        const QString exe =
#ifdef Q_OS_WIN
            QStringLiteral("wsprd.exe");
#else
            QStringLiteral("wsprd");
#endif
        cfg.wsprdExe = QDir(QCoreApplication::applicationDirPath()).filePath(exe);
    }
    if (!QFileInfo::exists(cfg.wsprdExe)) {
        err << "error: wsprd not found at '" << cfg.wsprdExe
            << "'. Build it (target: wsprd) or pass --wsprd <path>.\n";
        return 2;
    }

    auto* engine = new WsprRxEngine(cfg, &app);
    // The engine is UI-agnostic; the console front-end just prints its signals.
    static QTextStream sout(stdout);
    QObject::connect(engine, &WsprRxEngine::logLine, &app, [](const QString& s) {
        sout << s << "\n"; sout.flush();
    });
    QObject::connect(engine, &WsprRxEngine::dspProgress, &app,
        [](const QString& stage, int done, int total) {
            sout << "  [dsp] " << stage << " (" << done << "/" << total << ")\n";
            sout.flush();
        });
    QObject::connect(engine, &WsprRxEngine::stopped, &app, &QCoreApplication::quit);
    engine->start();
    return app.exec();
}
