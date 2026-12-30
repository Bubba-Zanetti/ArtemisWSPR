#include "AboutDialog.h"

#include <QCoreApplication>
#include <QGridLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

namespace artemiswspr {

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent) {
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
    right->addWidget(text(tr("Sends and receives WSPR directly with a SunSDR2 DX or Hermes-Lite 2, "
                             "with no sound cable or other radio program. It can report what it hears "
                             "to WSPRnet."), 14, false));
    right->addWidget(small);
    right->addStretch();

    auto* close = new QPushButton(tr("Close"), this);
    close->setMinimumWidth(120);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);

    auto* grid = new QGridLayout(this);
    grid->setContentsMargins(24, 24, 24, 20);
    grid->setHorizontalSpacing(20);
    grid->addWidget(photo, 0, 0, Qt::AlignTop);
    grid->addLayout(right, 0, 1);
    grid->addWidget(caption, 1, 0);
    grid->addWidget(close, 1, 1, Qt::AlignRight);
    setFixedSize(752, 330);
}

} // namespace artemiswspr
