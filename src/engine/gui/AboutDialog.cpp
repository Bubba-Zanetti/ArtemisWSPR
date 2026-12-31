#include "AboutDialog.h"
#include "BugReport.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QFile>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextTable>
#include <QVBoxLayout>

namespace artemiswspr {

AboutDialog::AboutDialog(std::function<QString()> diagnostics, std::function<void()> reportBug, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("About"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);

    auto text = [this](const QString& s, int px, bool bold) {
        auto* l = new QLabel(s, this);
        l->setWordWrap(true);
        QFont f = l->font();
        f.setPixelSize(px);
        if (bold) f.setWeight(QFont::DemiBold);
        l->setFont(f);
        return l;
    };

    const QSize size(212, 244);
    const qreal dpr = devicePixelRatioF();
    QPixmap cat(QStringLiteral(":/about.jpg"));
    cat = cat.scaled(size * dpr, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    cat.setDevicePixelRatio(dpr);
    auto* photo = new QLabel(this);
    photo->setFixedSize(size);
    photo->setPixmap(cat);
    photo->setAccessibleName(tr("Jimmy the shack cat"));
    auto* caption = text(tr("Jimmy the shack cat"), 13, false);
    caption->setAlignment(Qt::AlignCenter);

    auto* small = text(tr("This is an independent program, not an official WSPRnet or WSJT-X program. "
                          "It uses WSJT-X's wsprd decoder and ArtemisSDR-NXT's radio support.\n"
                          "Free software under the GNU GPL, version 3, with no warranty."), 13, false);
    small->setEnabled(false);       // dimmed, in light and dark themes

    auto* right = new QVBoxLayout;
    right->setSpacing(12);
    right->addWidget(text(QStringLiteral("ArtemisWSPR"), 27, true));
    right->addWidget(text(tr("Version %1, by K6XOZ").arg(QCoreApplication::applicationVersion()), 17, true));
    right->addWidget(text(tr("Sends and receives WSPR directly with a SunSDR2 DX, Hermes-Lite 2 or ANAN radio, "
                             "with no sound cable or other radio program. It can report what it hears "
                             "to WSPRnet."), 14, false));
    right->addWidget(small);
    right->addStretch();

    auto* close = new QPushButton(tr("Close"), this);
    close->setMinimumWidth(120);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);

    // Reports go to the project's public GitHub page, in the browser.
    auto* note = text(tr("Reports are public, and need a GitHub account."), 13, false);
    auto* bug = new QPushButton(tr("Report a bug"), this);
    bug->setToolTip(tr("Copies the diagnostics and opens a form on github.com, with the version, radio type "
                       "and Windows version filled in. Nothing is posted until you submit it there."));
    connect(bug, &QPushButton::clicked, this, [reportBug, note] {
        reportBug();
        note->setText(tr("Diagnostics copied. Paste them into the form, and check them before you post."));
    });
    auto* idea = new QPushButton(tr("Request a feature"), this);
    idea->setToolTip(tr("Opens a form on github.com, with the version filled in."));
    connect(idea, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(featureRequestUrl(QCoreApplication::applicationVersion()));
    });
    auto* copy = new QPushButton(tr("Copy diagnostics"), this);
    copy->setToolTip(tr("Copies the version, main settings and latest log lines. Your call, grid, radio address "
                        "and folder names are left out."));
    connect(copy, &QPushButton::clicked, this, [diagnostics, note] {
        QGuiApplication::clipboard()->setText(diagnostics());
        note->setText(tr("Diagnostics copied. Check them before you post."));
    });
    auto* reports = new QHBoxLayout;
    auto* guide = new QPushButton(tr("Quick start"), this);
    guide->setToolTip(tr("How to connect, receive and transmit. F1 opens it too."));
    connect(guide, &QPushButton::clicked, this, [this] {
        QWidget* window = parentWidget();
        accept();                       // this box would block the guide
        showQuickStart(window);
    });
    for (QPushButton* b : {guide, bug, idea, copy}) {
        b->setAutoDefault(false);
        reports->addWidget(b);
    }
    reports->addStretch();
    right->addLayout(reports);
    right->addWidget(note);

    auto* grid = new QGridLayout(this);
    grid->setContentsMargins(24, 24, 24, 20);
    grid->setHorizontalSpacing(20);
    auto* left = new QVBoxLayout;
    left->addWidget(photo);
    left->addWidget(caption);
    left->addStretch();
    grid->addLayout(left, 0, 0);
    grid->addLayout(right, 0, 1);
    grid->addWidget(close, 1, 1, Qt::AlignRight);
    setFixedSize(752, 400);
}

void showQuickStart(QWidget* parent) {
    if (auto* open = parent ? parent->findChild<QDialog*>(QStringLiteral("quickStart")) : nullptr) {
        open->show();
        open->raise();
        open->activateWindow();
        return;
    }
    auto* d = new QDialog(parent);
    d->setObjectName(QStringLiteral("quickStart"));
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(QObject::tr("ArtemisWSPR quick start"));
    d->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto* page = new QTextBrowser(d);
    page->setOpenExternalLinks(true);
    page->document()->setDocumentMargin(16);
    QFont f = page->font();
    f.setPixelSize(14);
    page->setFont(f);
    QFile text(QStringLiteral(":/QUICKSTART.md"));
    if (text.open(QIODevice::ReadOnly)) page->setMarkdown(QString::fromUtf8(text.readAll()));
    // Markdown comes out with no space between paragraphs.
    for (QTextBlock b = page->document()->begin(); b.isValid(); b = b.next()) {
        QTextCursor at(b);
        if (at.currentTable()) continue;
        QTextBlockFormat space = b.blockFormat();
        space.setTopMargin(space.headingLevel() == 2 ? 20 : b.textList() ? 4 : 10);
        space.setBottomMargin(space.headingLevel() ? 4 : 0);
        at.setBlockFormat(space);
    }
    page->moveCursor(QTextCursor::Start);
    auto* lay = new QVBoxLayout(d);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addWidget(page);
    d->resize(720, 760);
    d->show();
}

} // namespace artemiswspr
