#include <QApplication>
#include <QMetaType>
#include <QList>
#include <QVector>

#include "MainWindow.h"
#include "WsprDecodeJob.h"

// ArtemisWSPR GUI entry point. The engine runs on a worker thread and reports
// through queued signals, so the metatypes those signals carry must be
// registered before any connection fires.
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("ArtemisWSPR"));
    QApplication::setApplicationName(QStringLiteral("ArtemisWSPR"));
    QApplication::setApplicationVersion(QStringLiteral(ARTEMISWSPR_VERSION));

    qRegisterMetaType<artemiswspr::WsprDecodeJob::Spot>("artemiswspr::WsprDecodeJob::Spot");
    qRegisterMetaType<QList<artemiswspr::WsprDecodeJob::Spot>>(
        "QList<artemiswspr::WsprDecodeJob::Spot>");
    qRegisterMetaType<QVector<float>>("QVector<float>");

    artemiswspr::MainWindow w;
    w.show();
    return app.exec();
}
