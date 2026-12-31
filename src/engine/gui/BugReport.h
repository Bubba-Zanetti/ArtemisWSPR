#pragma once
#include <QString>
#include <QUrl>

namespace artemiswspr {

// Takes out what should not be posted in public: network addresses, folder names, email
// addresses, and the operator's own call, grid, radio address and serial number.
QString scrubReport(QString text, const QString& call, const QString& grid,
                    const QString& radioHost, const QString& radioSerial);

// GitHub's new-issue page with a few questions filled in. Nothing is posted until the
// person presses GitHub's own button.
QUrl bugReportUrl(const QString& version, const QString& radio, const QString& windows);
QUrl featureRequestUrl(const QString& version);

} // namespace artemiswspr
