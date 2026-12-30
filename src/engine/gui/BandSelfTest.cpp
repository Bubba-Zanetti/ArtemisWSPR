// ArtemisWSPR -- the real window against a simulated Hermes-Lite 2 on 127.0.0.1: the
// status bar, band list and radio must agree after hopping, stopping and changing band.
// Never transmits. Settings go to a file in the work folder, not the user's own.
//
// Usage: wspr-band-selftest <workdir>
#include "FakeHl2.h"
#include "MainWindow.h"
#include "WsprBands.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>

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

    QThread radioThread;
    FakeHl2 radio;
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
        connectBtn->click();
        agrees(QStringLiteral("40m"), false, 90000);
        hop->setChecked(true);
        agrees(QStringLiteral("40m"), true, 3000);
        agrees(QStringLiteral("15m"), true, 125000);   // moves at the next even minute
        hop->setChecked(false);
        agrees(QStringLiteral("15m"), false, 3000);
        band->setCurrentText(QStringLiteral("40m"));
        agrees(QStringLiteral("40m"), false, 3000);
        band->setCurrentText(QStringLiteral("20m"));   // two quick changes: the last one counts
        band->setCurrentText(QStringLiteral("30m"));
        agrees(QStringLiteral("30m"), false, 3000);
        check(radio.keyUps == 0, QStringLiteral("never keyed"));
    }
    radioThread.quit();
    radioThread.wait();
    std::fprintf(stderr, g_failures ? "FAIL\n" : "PASS\n");
    return g_failures ? 1 : 0;
}
