#include "BugReport.h"

#include <QRegularExpression>

namespace artemiswspr {

QString scrubReport(QString text, const QString& call, const QString& grid,
                    const QString& radioHost, const QString& radioSerial)
{
    using RE = QRegularExpression;
    const auto ci = RE::CaseInsensitiveOption;
    auto word = [&](const QString& value, const QString& with, const QString& tail = QString()) {
        if (value.trimmed().isEmpty()) return;
        text.replace(RE(QStringLiteral("(?<![A-Z0-9])%1%2(?![A-Z0-9])").arg(RE::escape(value.trimmed()), tail), ci), with);
    };
    // A path may have spaces, so where it ends is unknown: drop the rest of the line.
    text.replace(RE(QStringLiteral("(?:\\b[A-Z]:[\\\\/]|\\\\\\\\)[^\\r\\n]*"), ci), QStringLiteral("<folder>"));
    text.replace(RE(QStringLiteral("[\\w.+-]+@[\\w-]+(?:\\.[\\w-]+)+")), QStringLiteral("<email>"));
    word(radioHost, QStringLiteral("<address>"));
    word(radioSerial, QStringLiteral("<serial>"));
    text.replace(RE(QStringLiteral("\\b(?:[0-9A-F]{2}[:-]){5}[0-9A-F]{2}\\b"), ci), QStringLiteral("<address>"));
    text.replace(RE(QStringLiteral("\\b\\d{1,3}(?:\\.\\d{1,3}){3}\\b")), QStringLiteral("<address>"));
    word(call, QStringLiteral("<my call>"));
    word(grid.trimmed().left(4), QStringLiteral("<my grid>"), QStringLiteral("(?:[A-X]{2})?"));
    return text;
}

static QUrl newIssue(const QString& title, const QString& body)
{
    // Encoded by hand: QUrlQuery would leave '+' alone, and GitHub would read it as a space.
    QUrl url;
    url.setUrl(QStringLiteral("https://github.com/Bubba-Zanetti/ArtemisWSPR/issues/new?title=%1&body=%2")
        .arg(QString::fromLatin1(QUrl::toPercentEncoding(title)), QString::fromLatin1(QUrl::toPercentEncoding(body))),
        QUrl::StrictMode);
    return url;
}

QUrl bugReportUrl(const QString& version, const QString& radio, const QString& windows)
{
    return newIssue(QStringLiteral("Bug: "), QStringLiteral(
        "**What happened?**\n\n\n"
        "**What did you expect?**\n\n\n"
        "**What were you doing just before?**\n\n\n"
        "**Version:** %1\n**Radio:** %2\n**Windows:** %3\n\n"
        "**Diagnostics** (the app has copied these: click below and press Ctrl+V, then check them)\n\n")
        .arg(version, radio, windows));
}

QUrl featureRequestUrl(const QString& version)
{
    return newIssue(QStringLiteral("Idea: "), QStringLiteral(
        "**What would you like it to do?**\n\n\n"
        "**What would that help you with?**\n\n\n"
        "**Version:** %1\n").arg(version));
}

} // namespace artemiswspr
