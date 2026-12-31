#include "SpotDbPanel.h"
#include "WsprMessage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace artemiswspr {

static constexpr int kAutoMinutes = 5;           // new spots come at most every 2 minutes

static QComboBox* choice(const WsprnetQuery::Choices& items, QWidget* parent)
{
    auto* box = new QComboBox(parent);
    for (const auto& i : items) box->addItem(i.first, i.second);
    return box;
}

static void pick(QComboBox* box, const QString& value)
{
    const int i = box->findData(value);
    if (i >= 0) box->setCurrentIndex(i);
}

SpotDbPanel::SpotDbPanel(QWidget* parent)
    : QWidget(parent), m_query(new WsprnetQuery(this)), m_auto(new QTimer(this))
{
    auto* root = new QVBoxLayout(this);

    auto* top = new QHBoxLayout();
    m_show = new QComboBox(this);
    m_show->addItems({tr("Who heard me"), tr("What I heard"), tr("Both"), tr("Other calls")});
    m_show->setToolTip(tr("Which spots to look up. Your call is sent to wsprnet.org to search."));
    m_optionsBtn = new QPushButton(tr("Search options"), this);
    m_optionsBtn->setToolTip(tr("Choose the band, period, stations and order."));
    m_optionsBtn->setCheckable(true);
    m_refreshBtn = new QPushButton(tr("Refresh"), this);
    m_refreshBtn->setToolTip(tr("Ask wsprnet.org again now."));
    m_autoBox = new QCheckBox(tr("Every %1 min").arg(kAutoMinutes), this);
    m_autoBox->setToolTip(tr("Refresh by itself while this panel is open."));
    top->addWidget(m_show);
    top->addWidget(m_optionsBtn);
    top->addWidget(m_refreshBtn);
    top->addWidget(m_autoBox);
    top->addStretch();
    root->addLayout(top);

    m_options = new QWidget(this);
    auto* grid = new QGridLayout(m_options);
    grid->setContentsMargins(0, 0, 0, 0);
    m_band = choice(WsprnetQuery::bands(), m_options);
    m_mode = choice(WsprnetQuery::modes(), m_options);
    m_period = choice(WsprnetQuery::periods(), m_options);
    m_sort = choice(WsprnetQuery::sortKeys(), m_options);
    m_count = new QSpinBox(m_options);
    m_count->setRange(1, 10000);
    m_count->setToolTip(tr("The most spots to show, up to 10000."));
    m_call = new QLineEdit(m_options);
    m_call->setMaxLength(12);
    m_call->setToolTip(tr("The station transmitting. End with * to match any ending. Empty = everyone."));
    m_reporter = new QLineEdit(m_options);
    m_reporter->setMaxLength(12);
    m_reporter->setToolTip(tr("The station receiving. End with * to match any ending. Empty = everyone.\n"
                              "The same as Call = heard by that station, or heard it."));
    m_reverse = new QCheckBox(tr("Reverse order"), m_options);
    m_reverse->setToolTip(tr("Newest, farthest or strongest first."));
    m_unique = new QCheckBox(tr("Unique"), m_options);
    m_unique->setToolTip(tr("Show each pair of stations once."));
    m_noSpecial = new QCheckBox(tr("No special calls"), m_options);
    m_noSpecial->setToolTip(tr("Leaves out calls starting with Q, 0 or 1, mostly balloon telemetry."));
    auto put = [&](int row, int col, const QString& label, QWidget* w) {
        grid->addWidget(new QLabel(label, m_options), row, col * 2);
        grid->addWidget(w, row, col * 2 + 1);
    };
    m_band->setToolTip(tr("Only spots on this band."));
    m_mode->setToolTip(tr("Only spots of this kind. This program uses the two-minute WSPR mode."));
    m_period->setToolTip(tr("How far back to look."));
    m_sort->setToolTip(tr("What to put the list in order of."));
    put(0, 0, tr("Call:"), m_call);
    put(0, 1, tr("Reporter:"), m_reporter);
    put(1, 0, tr("Band:"), m_band);
    put(1, 1, tr("Mode:"), m_mode);
    put(2, 0, tr("In last:"), m_period);
    put(2, 1, tr("Count:"), m_count);
    put(3, 0, tr("Sort by:"), m_sort);
    grid->addWidget(m_reverse, 3, 3);
    auto* ticks = new QHBoxLayout();
    ticks->addWidget(m_unique);
    ticks->addWidget(m_noSpecial);
    ticks->addStretch();
    auto* reset = new QPushButton(tr("Reset"), m_options);
    reset->setToolTip(tr("Back to the usual search for your own call."));
    auto* apply = new QPushButton(tr("Search"), m_options);
    apply->setToolTip(tr("Search wsprnet.org with these options."));
    ticks->addWidget(reset);
    ticks->addWidget(apply);
    grid->addLayout(ticks, 4, 0, 1, 4);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    m_options->hide();
    root->addWidget(m_options);

    m_table = new QTableWidget(this);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->verticalHeader()->setVisible(false);
    QFont small = m_table->font();              // all 12 columns fit the panel's width
    small.setPointSizeF(small.pointSizeF() * 0.9);
    m_table->setFont(small);
    m_table->horizontalHeader()->setFont(small);
    root->addWidget(m_table, 1);

    auto* foot = new QHBoxLayout();
    m_status = new QLabel(this);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(true);
    auto* web = new QPushButton(tr("Open website"), this);
    web->setToolTip(tr("Open the spots page of wsprnet.org in your browser."));
    foot->addWidget(m_status, 1);
    foot->addWidget(web);
    root->addLayout(foot);

    resetQuery();

    m_auto->setInterval(kAutoMinutes * 60 * 1000);
    connect(m_auto, &QTimer::timeout, this, &SpotDbPanel::refresh);
    connect(m_autoBox, &QCheckBox::toggled, this, [this](bool on) {
        if (on && m_active) m_auto->start(); else m_auto->stop();
    });
    connect(m_optionsBtn, &QPushButton::toggled, m_options, &QWidget::setVisible);
    connect(m_refreshBtn, &QPushButton::clicked, this, &SpotDbPanel::refresh);
    connect(apply, &QPushButton::clicked, this, &SpotDbPanel::refresh);
    connect(m_call, &QLineEdit::returnPressed, this, &SpotDbPanel::refresh);
    connect(m_reporter, &QLineEdit::returnPressed, this, &SpotDbPanel::refresh);
    connect(reset, &QPushButton::clicked, this, [this] { resetQuery(); refresh(); });
    connect(m_show, &QComboBox::activated, this, [this](int i) {
        updateFields();
        if (i == OtherCalls) { m_optionsBtn->setChecked(true); m_call->setFocus(); }
        else refresh();
    });
    connect(web, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.wsprnet.org/drupal/wsprnet/spotquery")));
    });
    connect(m_query, &WsprnetQuery::ready, this, &SpotDbPanel::onTable);
    connect(m_query, &WsprnetQuery::failed, this, [this](const QString& why) {
        m_status->setText(m_table->rowCount() ? tr("Not updated: %1. Showing the earlier results.").arg(why)
                                              : tr("Search failed: %1.").arg(why));
    });
}

void SpotDbPanel::resetQuery()
{
    const WsprnetQuery::Params d;
    m_show->setCurrentIndex(HeardMe);
    pick(m_band, d.band);
    pick(m_mode, d.mode);
    pick(m_period, QString::number(d.timeLimitSec));
    pick(m_sort, d.sortBy);
    m_count->setValue(d.count);
    m_reverse->setChecked(d.reverse);
    m_unique->setChecked(d.unique);
    m_noSpecial->setChecked(d.excludeSpecial);
    updateFields();
}

// Call and Reporter follow the operator's own call unless "Other calls" is chosen.
void SpotDbPanel::updateFields()
{
    const int show = m_show->currentIndex();
    if (show != OtherCalls) {
        m_call->setText(show == HeardByMe ? QString() : m_myCall);
        m_reporter->setText(show == HeardMe ? QString() : m_myCall);
    }
    m_call->setEnabled(show == OtherCalls);
    m_reporter->setEnabled(show == OtherCalls);
}

void SpotDbPanel::setMyCall(const QString& call)
{
    const QString c = call.trimmed().toUpper();
    if (c == m_myCall) return;
    m_myCall = c;
    updateFields();
    if (m_active && m_show->currentIndex() != OtherCalls) refresh();
}

void SpotDbPanel::setActive(bool open)
{
    if (open == m_active) return;
    m_active = open;
    if (open && m_autoBox->isChecked()) m_auto->start(); else m_auto->stop();
    if (open && (!m_lastAsked.isValid() || m_lastAsked.secsTo(QDateTime::currentDateTimeUtc()) > 120)) refresh();
}

WsprnetQuery::Params SpotDbPanel::params() const
{
    WsprnetQuery::Params p;
    p.band = m_band->currentData().toString();
    p.mode = m_mode->currentData().toString();
    p.count = m_count->value();
    p.call = m_call->text();
    p.reporter = m_reporter->text();
    p.timeLimitSec = m_period->currentData().toInt();
    p.sortBy = m_sort->currentData().toString();
    p.reverse = m_reverse->isChecked();
    p.unique = m_unique->isChecked();
    p.excludeSpecial = m_noSpecial->isChecked();
    return p;
}

void SpotDbPanel::refresh()
{
    if (m_show->currentIndex() != OtherCalls && !wsprCallValid(m_myCall)) {
        m_status->setText(tr("Enter your call at the top of the window first."));
        return;
    }
    m_lastAsked = QDateTime::currentDateTimeUtc();
    m_status->setText(tr("Asking wsprnet.org…"));
    m_query->fetch(params());
}

void SpotDbPanel::onTable(const WsprnetQuery::Table& t)
{
    m_table->setUpdatesEnabled(false);
    m_table->clear();
    m_table->setColumnCount(int(t.headers.size()));
    m_table->setRowCount(int(t.rows.size()));
    m_table->setHorizontalHeaderLabels(t.headers);
    for (int r = 0; r < t.rows.size(); ++r)
        for (int c = 0; c < t.headers.size(); ++c)
            m_table->setItem(r, c, new QTableWidgetItem(t.rows[r][c]));
    m_table->resizeColumnsToContents();
    m_table->setUpdatesEnabled(true);
    m_table->scrollToTop();
    const QString at = QDateTime::currentDateTimeUtc().toString(QStringLiteral("HH:mm"));
    const int n = int(t.rows.size());
    m_status->setText(!n ? tr("No spots found, %1 UTC").arg(at)
                      : n >= m_count->value() ? tr("First %1 spots, %2 UTC. Raise Count to see more.").arg(n).arg(at)
                      : n == 1 ? tr("1 spot, %1 UTC").arg(at) : tr("%1 spots, %2 UTC").arg(n).arg(at));
}

void SpotDbPanel::load(QSettings& s)
{
    auto v = [&s](const char* key) { return s.value(QStringLiteral("spotdb/") + QLatin1String(key)); };
    if (v("count").isValid()) {
        m_show->setCurrentIndex(qBound(0, v("show").toInt(), int(OtherCalls)));
        pick(m_band, v("band").toString());
        pick(m_mode, v("mode").toString());
        pick(m_period, v("period").toString());
        pick(m_sort, v("sort").toString());
        m_count->setValue(v("count").toInt());
        m_reverse->setChecked(v("reverse").toBool());
        m_unique->setChecked(v("unique").toBool());
        m_noSpecial->setChecked(v("noSpecial").toBool());
        m_autoBox->setChecked(v("auto").toBool());
        m_call->setText(v("call").toString());
        m_reporter->setText(v("reporter").toString());
    }
    updateFields();
}

void SpotDbPanel::save(QSettings& s) const
{
    auto set = [&s](const char* key, const QVariant& v) { s.setValue(QStringLiteral("spotdb/") + QLatin1String(key), v); };
    set("show", m_show->currentIndex());
    set("band", m_band->currentData());
    set("mode", m_mode->currentData());
    set("period", m_period->currentData());
    set("sort", m_sort->currentData());
    set("count", m_count->value());
    set("reverse", m_reverse->isChecked());
    set("unique", m_unique->isChecked());
    set("noSpecial", m_noSpecial->isChecked());
    set("auto", m_autoBox->isChecked());
    set("call", m_call->text());
    set("reporter", m_reporter->text());
}

} // namespace artemiswspr
