// ArtemisWSPR -- the real window against a simulated Hermes-Lite 2 on 127.0.0.1: the
// status bar, band list and radio must agree after hopping, stopping and changing band.
// Never transmits. Settings go to a file in the work folder, not the user's own.
//
// Usage: wspr-band-selftest <workdir>
#include "AboutDialog.h"
#include "BugReport.h"
#include "Companion.h"
#include "CycleIndicator.h"
#include "DebugLog.h"
#include "SettingsDialog.h"
#include "FakeHl2.h"
#include "MainWindow.h"
#include "WaterfallWidget.h"
#include "WsprBands.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QAbstractSpinBox>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QUrlQuery>
#include <QDir>
#include <QMouseEvent>
#include <QPainter>
#include <QTextBrowser>
#include <QTimeZone>
#include <QWindow>
#include <QComboBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>

namespace {
void mouse(QWidget* w, QEvent::Type type, double x, double y)
{
    const QPointF at(x, y);
    const bool up = type == QEvent::MouseButtonRelease;
    QMouseEvent e(type, at, w->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                  up ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(w, &e);
}

// Everything that can be clicked or typed in explains itself.
void checkAllHelp(QWidget* window, const QString& name)
{
    int without = 0;
    for (auto* c : window->findChildren<QWidget*>()) {
        auto* button = qobject_cast<QAbstractButton*>(c);
        if (!button && !qobject_cast<QComboBox*>(c) && !qobject_cast<QAbstractSpinBox*>(c)) continue;
        if (!c->toolTip().isEmpty() || c->objectName().startsWith(QLatin1String("qt_"))
            || c->inherits("QTableCornerButton") || qobject_cast<QDialogButtonBox*>(c->parentWidget())) continue;
        ++without;
        std::fprintf(stderr, "      no help: %s \"%s\"\n", c->metaObject()->className(), button ? qPrintable(button->text()) : "");
    }
    check(without == 0, QStringLiteral("everything in %1 has help").arg(name));
}

// A greyed-out button must still be asked for its help, which is where it matters most.
void testGreyHelp()
{
    struct Asked : QObject {
        bool yes = false;
        bool eventFilter(QObject*, QEvent* e) override { return e->type() == QEvent::ToolTip && (yes = true); }
    } asked;
    QWidget window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.setAttribute(Qt::WA_AlwaysShowToolTips);     // it isn't the active window here
    window.resize(200, 100);
    QPushButton button(QStringLiteral("test"), &window);
    button.setGeometry(20, 20, 100, 30);
    button.installEventFilter(&asked);
    window.show();
    const QPointF at(70, 35);                          // over the button
    for (bool enabled : {true, false}) {
        asked.yes = false;
        button.setEnabled(enabled);
        QMouseEvent move(QEvent::MouseMove, at, window.mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(window.windowHandle(), &move);    // the way a real mouse move arrives
        check(waitFor([&] { return asked.yes; }, 3000),
              enabled ? QStringLiteral("buttons show their help") : QStringLiteral("so do grey ones"));
    }
}

void drag(WaterfallWidget* w, double fromHz, double toHz)
{
    mouse(w, QEvent::MouseButtonPress, w->xForHz(fromHz), 10);
    mouse(w, QEvent::MouseMove, w->xForHz(toHz), 10);
    mouse(w, QEvent::MouseButtonRelease, w->xForHz(toHz), 10);
}

// Mean blue+red of the newest part of the picture between two frequencies.
double brightness(WaterfallWidget* w, double loHz, double hiHz)
{
    const QImage img = w->grab().toImage();
    double sum = 0;
    int n = 0;
    for (int y = WaterfallWidget::kScaleHeight + 1; y < WaterfallWidget::kScaleHeight + 3; ++y)
        for (int x = int(w->xForHz(loHz)); x < int(w->xForHz(hiHz)); ++x, ++n) {
            const QColor c = img.pixelColor(int(x * img.devicePixelRatio()), int(y * img.devicePixelRatio()));
            sum += c.red() + c.blue();
        }
    return sum / std::max(1, n);
}

// Three cycles of made-up signals, with labels. No radio.
void testWaterfall(const QString& work)
{
    WaterfallWidget w;
    w.resize(900, 420);
    w.setDial(14095600);
    int lo = 0, hi = 0, changes = 0;
    QObject::connect(&w, &WaterfallWidget::passbandChanged, [&](int l, int h) { lo = l; hi = h; ++changes; });
    double clicked = 0;
    QObject::connect(&w, &WaterfallWidget::frequencyClicked, [&](double hz) { clicked = hz; });

    drag(&w, 1300, 1350);
    check(lo == 1350 && hi == 1700, QStringLiteral("low edge drags"));
    drag(&w, 1700, 1650);
    check(lo == 1350 && hi == 1650 && changes == 2, QStringLiteral("high edge drags"));
    drag(&w, 1500, 1550);
    check(changes == 2, QStringLiteral("dragging the middle does nothing"));
    drag(&w, 1650, 1300);
    check(hi == lo + 100, QStringLiteral("edges cannot cross"));
    mouse(&w, QEvent::MouseButtonDblClick, w.xForHz(1500), 10);
    check(lo == 1300 && hi == 1700, QStringLiteral("double-click restores 1300 to 1700"));

    const QDateTime start(QDate(2026, 1, 1), QTime(1, 50), QTimeZone::utc());
    const double stations[] = {1420, 1447, 1455, 1530, 1588};
    std::mt19937 rng{7};
    std::exponential_distribution<double> noise(1.0);
    for (int i = 0; i < 885; ++i) {
        const qint64 ms = i * 400;
        w.setClockForTest(start.toMSecsSinceEpoch() + ms);
        QVector<float> row(410);
        const double inSlot = double(ms % 120000) / 1000;
        for (int k = 0; k < row.size(); ++k) {
            const double hz = 1200 + k * 24000.0 / 16384;
            double p = hz < 1300 || hz > 1700 ? 1e-3 * noise(rng) : noise(rng);
            if (inSlot >= 1 && inSlot < 111.6)
                for (double s : stations) if (std::abs(hz - s) < 3) p += 12 * noise(rng);
            row[k] = float(10 * std::log10(p + 1e-9));
        }
        w.addRow(row, 1200, 24000.0 / 16384);
    }
    const char* calls[] = {"K1ABC", "VK0AAA", "ZL0BBB", "G0CCC", "<...>"};
    for (int slot = 0; slot < 2; ++slot)
        for (int k = 0; k < 5; ++k)
            w.addLabel(start.addSecs(120 * slot), stations[k], QString::fromLatin1(calls[k]));
    mouse(&w, QEvent::MouseButtonPress, w.xForHz(1450), 200);
    check(std::abs(clicked - 1450) < 1, QStringLiteral("a click on the picture gives its frequency"));
    check(w.grab().save(QDir(work).filePath(QStringLiteral("waterfall.png"))), QStringLiteral("draws"));
    check(w.helpAt({w.xForHz(1420), 200}).startsWith(QStringLiteral("K1ABC, in the 01:52 UTC cycle")),
          QStringLiteral("help names the station under the mouse: %1").arg(w.helpAt({w.xForHz(1420), 200}).replace(QLatin1Char('\n'), QLatin1Char('|'))));
    check(w.helpAt({w.xForHz(1500), 200}).contains(QStringLiteral("Click to transmit here")), QStringLiteral("or offers the frequency"));
    w.setZoomed(true);
    mouse(&w, QEvent::MouseButtonPress, w.xForHz(1450), 200);
    check(std::abs(clicked - 1450) < 1, QStringLiteral("and when zoomed"));
    check(w.grab().save(QDir(work).filePath(QStringLiteral("waterfall-zoom.png"))), QStringLiteral("draws zoomed"));
}

// What must never reach a public bug report. Nothing is opened or sent.
void testReport(const QString& work)
{
    auto scrub = [](const char* s) {
        return scrubReport(QString::fromUtf8(s), QStringLiteral("K1ABC"), QStringLiteral("FN42ab"),
                           QStringLiteral("shackradio"), QStringLiteral("SN1234"));
    };
    const char* cases[][2] = {
        {"Connecting to SunSDR2 DX at 192.168.1.50 ...", "Connecting to SunSDR2 DX at <address> ..."},
        {"at shackradio, serial SN1234", "at <address>, serial <serial>"},
        {"mac 00:1c:c0:A2:13:dd", "mac <address>"},
        {"could not write C:\\Users\\Some Person\\x\\a.wav\nnext", "could not write <folder>\nnext"},
        {"at D:/My Files/wsprd.exe", "at <folder>"},
        {"on \\\\server\\share name", "on <folder>"},
        {"\"K1ABC FN42 30\" and k1abc/p FN42AB", "\"<my call> <my grid> 30\" and <my call>/p <my grid>"},
        {"write to a.person@example.com", "write to <email>"},
        {"02:11:08  VK0AAA 7.040100 MHz https://wsprnet.org/x FN43", "02:11:08  VK0AAA 7.040100 MHz https://wsprnet.org/x FN43"},
    };
    for (const auto& c : cases) {
        const QString got = scrub(c[0]);
        check(got == QString::fromUtf8(c[1]), QStringLiteral("report: %1").arg(got).replace(QLatin1Char('\n'), QLatin1Char('|')));
    }
    const QUrl u = bugReportUrl(QStringLiteral("0.8"), QStringLiteral("R&D+ #1"), QStringLiteral("Windows 11"));
    const QString body = QUrlQuery(u).queryItemValue(QStringLiteral("body"), QUrl::FullyDecoded);
    check(u.isValid() && u.host() == QLatin1String("github.com") && body.contains(QStringLiteral("**Radio:** R&D+ #1\n")),
          QStringLiteral("bug form address"));
    check(!u.toString(QUrl::FullyEncoded).contains(QLatin1Char('+')) && u.toEncoded().size() < 2000, QStringLiteral("safely encoded, and short"));
    check(featureRequestUrl(QStringLiteral("0.8")).isValid(), QStringLiteral("feature form address"));
    AboutDialog about([] { return QString(); }, [] {});
    about.grab().save(QDir(work).filePath(QStringLiteral("about.png")));
}

void testClock()
{
    const QDateTime t(QDate(2026, 1, 1), QTime(1, 50), QTimeZone::utc());
    ClockHealth c;
    check(c.verdict() == ClockHealth::Unknown, QStringLiteral("clock: nothing to go on"));
    c.add(t, 5.1);
    check(c.verdict() == ClockHealth::TooFew, QStringLiteral("clock: one odd station is not blamed on us"));
    for (double dt : {0.1, 0.2, 0.0, 0.3}) c.add(t, dt);
    check(c.verdict() == ClockHealth::Good && std::fabs(c.middle() - 0.2) < 1e-9, QStringLiteral("clock: nor among others"));
    for (double dt : {2.4, 2.6, 2.5}) c.add(t.addSecs(1200), dt);
    check(c.stations() == 3 && c.verdict() == ClockHealth::Bad, QStringLiteral("clock: all late means ours is wrong"));
}

// Tray, tooltip, pop-up and mini window, without putting anything on the screen.
void testCompanion(const QString& work)
{
    const QDateTime slot(QDate(2026, 1, 1), QTime(1, 50), QTimeZone::utc());
    CompanionState s;
    s.radio = CompanionState::Receiving;
    s.band = QStringLiteral("40m");
    s.frequency = QStringLiteral("dial 7.0386 MHz");
    s.decodes = {{slot, s.band, QStringLiteral("VK0AAA"), -14, 6200}, {slot, s.band, QStringLiteral("ZL0BBB"), -22, 2100},
                 {slot, s.band, QStringLiteral("<...>"), -25, -1}, {slot, s.band, QStringLiteral("K1ABC"), -27, 16500}};
    check(companionTooltip(s, 65).contains(QStringLiteral("60 s left")) && companionTooltip(s, 65).contains(QStringLiteral("VK0AAA")),
          QStringLiteral("tray tooltip"));
    QSet<QString> told;
    check(dxAlertText(s.decodes, 5000, told).startsWith(QStringLiteral("K1ABC on 40m: 16500 km")), QStringLiteral("pop-up names the farthest"));
    check(dxAlertText(s.decodes, 5000, told).isEmpty(), QStringLiteral("and only once"));

    QMenu menu;
    MiniWindow mini(&menu);
    mini.setClockForTest(slot.toMSecsSinceEpoch() + 83000);
    int stops = 0;
    QObject::connect(&mini, &MiniWindow::disableTxRequested, [&] { ++stops; });
    auto save = [&](const char* name) { mini.grab().save(QDir(work).filePath(QString::fromLatin1(name))); };
    auto stopButton = [&] {
        for (auto* b : mini.findChildren<QPushButton*>()) if (b->text().endsWith(QLatin1String("TX"))) return b;
        return static_cast<QPushButton*>(nullptr);
    };
    mini.setState(s);
    check(stopButton() && stopButton()->isHidden(), QStringLiteral("mini window: no TX button while transmit is off"));
    save("mini-rx.png");
    s.radio = CompanionState::Transmitting;
    s.txEnabled = true;
    s.frequency = QStringLiteral("7.040131 MHz");
    mini.setState(s);
    check(!stopButton()->isHidden() && stopButton()->text() == QLatin1String("STOP TX"), QStringLiteral("STOP TX while transmitting"));
    stopButton()->click();
    check(stops == 1, QStringLiteral("and it asks to stop"));
    save("mini-tx.png");
    mini.setState(CompanionState{});
    save("mini-off.png");
    QImage icons(4 * 48, 48, QImage::Format_ARGB32);
    icons.fill(QColor(32, 32, 32));
    QPainter p(&icons);
    for (int i = 0; i < 4; ++i) p.drawPixmap(i * 48 + 8, 8, companionIcon(CompanionState::Radio(i)).pixmap(32, 32));
    p.end();
    icons.save(QDir(work).filePath(QStringLiteral("icons.png")));
    WsprConfig cfg;
    cfg.freqCorrectionPpm = -1.65;
    SettingsDialog settings(cfg, {}, CompanionPrefs{}, false);
    checkAllHelp(&settings, QStringLiteral("Settings"));
    settings.grab().save(QDir(work).filePath(QStringLiteral("settings.png")));
}

// Run by hand with "ui": the real window minimized for a few seconds. Not connected to anything.
int testOnScreen()
{
    QSettings().clear();
    MainWindow w;
    auto* c = w.findChild<Companion*>();
    w.show();
    waitFor([] { return false; }, 700);
    check(c->tray()->isVisible() && !c->mini()->isVisible(), QStringLiteral("tray icon, and no mini window yet"));
    w.showMinimized();
    check(waitFor([&] { return c->mini()->isVisible(); }, 2000), QStringLiteral("mini window appears when minimized"));
    check(w.isMinimized(), QStringLiteral("and the main window stays minimized"));
    waitFor([] { return false; }, 1500);
    check(c->mini()->isVisible(), QStringLiteral("and stays there"));
    for (auto* b : c->mini()->findChildren<QPushButton*>()) if (b->text() == QLatin1String("Open")) b->click();
    check(waitFor([&] { return !w.isMinimized() && !c->mini()->isVisible(); }, 2000), QStringLiteral("Open brings the window back"));
    CompanionPrefs off;
    off.mini = false;
    c->setPrefs(off);
    w.showMinimized();
    waitFor([] { return false; }, 700);
    check(!c->mini()->isVisible(), QStringLiteral("switched off, it stays away"));
    QTimer::singleShot(0, c, [c] { emit c->quitRequested(); });
    QTimer::singleShot(5000, qApp, [] { QCoreApplication::exit(9); });
    const bool quit = QApplication::exec() == 0;    // 9 = it never ended
    check(!w.isVisible() && !c->tray()->isVisible() && quit, QStringLiteral("Quit closes everything"));
    return g_failures ? 1 : 0;
}
} // namespace

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    if (argc < 2) return 2;
    QApplication::setOrganizationName(QStringLiteral("ArtemisWSPR-test"));
    QApplication::setApplicationName(QStringLiteral("wspr-band-selftest"));
    const QString work = QString::fromLocal8Bit(argv[1]);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, work);
    qRegisterMetaType<artemiswspr::WsprDecodeJob::Spot>("artemiswspr::WsprDecodeJob::Spot");
    qRegisterMetaType<QList<artemiswspr::WsprDecodeJob::Spot>>("QList<artemiswspr::WsprDecodeJob::Spot>");
    qRegisterMetaType<QVector<float>>("QVector<float>");

    if (argc > 2 && qstrcmp(argv[2], "ui") == 0) return testOnScreen();
    testReport(work);
    testCompanion(work);
    testClock();
    testGreyHelp();
    showQuickStart(nullptr);
    for (QWidget* top : QApplication::topLevelWidgets())
        if (top->objectName() == QLatin1String("quickStart")) {
            check(top->findChild<QTextBrowser*>()->toPlainText().contains(QStringLiteral("Before you start")), QStringLiteral("quick start guide"));
            top->grab().save(QDir(work).filePath(QStringLiteral("guide.png")));
            delete top;
        }
    testWaterfall(work);

    QThread radioThread;
    FakeHl2 radio;
    radio.heardHz = 7040100;                           // noise, and a station on 40m
    radio.heard.fill(0);
    radio.moveToThread(&radioThread);
    radioThread.start();
    QMetaObject::invokeMethod(&radio, [&] { radio.open(); }, Qt::BlockingQueuedConnection);
    {
        QSettings s;
        s.clear();
        s.setValue(QStringLiteral("radio/model"), QStringLiteral("hl2"));
        s.setValue(QStringLiteral("radio/host"), QStringLiteral("127.0.0.1"));
        s.setValue(QStringLiteral("radio/port"), int(radio.port));
        s.setValue(QStringLiteral("station/call"), QStringLiteral("K1ABC"));
        s.setValue(QStringLiteral("station/grid"), QStringLiteral("FN42"));
        s.setValue(QStringLiteral("rx/band"), QStringLiteral("40m"));
        s.setValue(QStringLiteral("hop/bands"), QStringList{QStringLiteral("15m")});
        s.setValue(QStringLiteral("log/workDir"), work);
        s.setValue(QStringLiteral("log/debug"), true);
        s.setValue(QStringLiteral("radio/ppm"), -1.65);
        QDir logs(QDir(work).filePath(QStringLiteral("debug-logs")));
        logs.mkpath(QStringLiteral("."));
        for (const auto& f : logs.entryList({QStringLiteral("debug-*.log")}, QDir::Files)) logs.remove(f);
        for (const char* f : {"debug-20200101.log", "debug-notes.log"}) {
            QFile old(logs.filePath(QString::fromLatin1(f)));
            check(old.open(QIODevice::WriteOnly), QStringLiteral("test file"));
        }
    }
    {
        MainWindow w;                                  // not shown
        QPushButton* connectBtn = nullptr;
        for (auto* b : w.findChildren<QPushButton*>()) if (b->text() == QLatin1String("Connect")) connectBtn = b;
        QCheckBox* hop = nullptr;
        for (auto* b : w.findChildren<QCheckBox*>()) if (b->text() == QLatin1String("Hop")) hop = b;
        QComboBox* band = nullptr;
        for (auto* b : w.findChildren<QComboBox*>())
            if (b->findText(QStringLiteral("630m"), Qt::MatchExactly) >= 0) band = b;
        if (!connectBtn || !hop || !band) { check(false, QStringLiteral("finds the controls")); return 1; }

        auto agrees = [&](const QString& name, bool hopping, int ms) {
            const double dial = wsprDialForBand(name);
            const QString want = QStringLiteral("Connected \u2014 %1 \u00b7 %2 MHz \u00b7 USB%3")
                .arg(name, QString::number(dial / 1e6, 'f', 6), hopping ? QStringLiteral(" \u00b7 hopping") : QString());
            const bool ok = waitFor([&] {
                return w.statusBar()->currentMessage() == want && band->currentText() == name
                    && std::abs(double(radio.m_rxHz) - dial) < 100000;
            }, ms);
            check(ok, QStringLiteral("%1%2").arg(name, hopping ? QStringLiteral(", hopping") : QString()));
            if (!ok) std::fprintf(stderr, "      status \"%s\", list %s, radio %u Hz\n",
                qPrintable(w.statusBar()->currentMessage()), qPrintable(band->currentText()), unsigned(radio.m_rxHz));
        };
        const auto buttonNamed = [&](const char* name) {
            for (auto* b : w.findChildren<QPushButton*>()) if (b->text() == QLatin1String(name)) return b;
            return static_cast<QPushButton*>(nullptr);
        };
        auto* reportThis = buttonNamed("Report this");
        check(reportThis && reportThis->isHidden(), QStringLiteral("no Report this button without an error"));
        QMetaObject::invokeMethod(&w, "onLogLine", Q_ARG(QString, QStringLiteral("Connection error: test")));
        check(reportThis && !reportThis->isHidden(), QStringLiteral("and one after an error"));
        auto* enableTx = buttonNamed("Enable TX");
        check(enableTx->toolTip().contains(QStringLiteral("Connect to the radio first")), QStringLiteral("help says why Enable TX is grey"));
        checkAllHelp(&w, QStringLiteral("the main window"));
        auto* cycle = w.findChild<CycleIndicator*>();
        check(cycle && !cycle->isConnected(), QStringLiteral("the cycle clock is grey before connecting"));
        w.resize(960, 720);
        w.grab().save(QDir(work).filePath(QStringLiteral("window-idle.png")));
        connectBtn->click();
        agrees(QStringLiteral("40m"), false, 90000);
        check(cycle->isConnected(), QStringLiteral("and normal once connected"));
        check(enableTx->toolTip().contains(QStringLiteral("after you confirm")), QStringLiteral("and changes once connected"));
        auto* companion = w.findChild<Companion*>();
        check(companion->tray()->toolTip().contains(QStringLiteral("Receiving")), QStringLiteral("the tray says Receiving"));
        QAction* hopItem = nullptr;
        for (auto* a : companion->tray()->contextMenu()->actions()) if (a->text().startsWith(QLatin1String("Hop"))) hopItem = a;
        check(hopItem && hopItem->isEnabled() && !hopItem->isChecked(), QStringLiteral("tray menu: hopping is off"));
        auto* wf = w.findChild<WaterfallWidget*>();
        wf->resize(900, 400);
        auto noiseAbove = [&] { return brightness(wf, 1640, 1690); };
        double wide = 0;
        check(waitFor([&] { return (wide = noiseAbove()) > 55; }, 60000), QStringLiteral("noise shows up to 1700 Hz"));
        drag(wf, 1700, 1600);
        const bool dark = waitFor([&] { return noiseAbove() < wide / 4; }, 15000);
        check(dark, QStringLiteral("dragging the edge to 1600 Hz silences it (%1, was %2)")
            .arg(noiseAbove(), 0, 'f', 0).arg(wide, 0, 'f', 0));
        check(QSettings().value(QStringLiteral("rx/highHz")).toInt() == 1600, QStringLiteral("and is remembered"));
        w.resize(1100, 850);
        w.grab().save(QDir(work).filePath(QStringLiteral("window.png")));
        mouse(wf, QEvent::MouseButtonDblClick, wf->xForHz(1500), 10);
        check(waitFor([&] { return noiseAbove() > wide * 0.7; }, 10000), QStringLiteral("double-click brings it back"));
        hop->setChecked(true);
        agrees(QStringLiteral("40m"), true, 3000);
        agrees(QStringLiteral("15m"), true, 125000);   // moves at the next even minute
        check(hopItem->isChecked(), QStringLiteral("tray menu: hopping is on"));
        hopItem->trigger();
        check(!hop->isChecked(), QStringLiteral("the tray turns hopping off"));
        agrees(QStringLiteral("15m"), false, 3000);
        band->setCurrentText(QStringLiteral("40m"));
        agrees(QStringLiteral("40m"), false, 3000);
        band->setCurrentText(QStringLiteral("20m"));   // two quick changes: the last one counts
        band->setCurrentText(QStringLiteral("30m"));
        agrees(QStringLiteral("30m"), false, 3000);
        connectBtn->click();
        check(!cycle->isConnected(), QStringLiteral("and grey again after disconnecting"));
        check(radio.keyUps == 0, QStringLiteral("never keyed"));
        const QStringList lines = DebugLog::instance().tail(5000);
        auto has = [&](const char* text) { return !lines.filter(QString::fromUtf8(text)).isEmpty(); };
        check(has("40m: dial 7038600.0 Hz, correction -1.650 ppm = 11.6 Hz, radio told 7038611.6 Hz"),
              QStringLiteral("debug log: the tuning sum"));
        check(has(" log ") && has(" clock "), QStringLiteral("debug log: window log and PC clock"));
        const QDir logs(QDir(work).filePath(QStringLiteral("debug-logs")));
        check(!logs.exists(QStringLiteral("debug-20200101.log")) && logs.exists(QStringLiteral("debug-notes.log")),
              QStringLiteral("removes its own old files, and nothing else"));
        DebugLog::instance().setFolder(QString());
        const auto size = QFileInfo(logs.filePath(logs.entryList({QStringLiteral("debug-2*.log")}).value(0))).size();
        DebugLog::write(QStringLiteral("test"), QStringLiteral("off"));
        check(size > 0 && QFileInfo(logs.filePath(logs.entryList({QStringLiteral("debug-2*.log")}).value(0))).size() == size,
              QStringLiteral("writes nothing when off"));
    }
    radioThread.quit();
    radioThread.wait();
    std::fprintf(stderr, g_failures ? "FAIL\n" : "PASS\n");
    return g_failures ? 1 : 0;
}
