/* PDF Report Dialog
 *
 * File -> Combined PDF Report: picks the period and the sections and writes one PDF.
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pdfreportdialog.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

#include "Graphs/gGraphView.h"
#include "SleepLib/appsettings.h"
#include "SleepLib/profiles.h"
#include "SleepLib/progressdialog.h"
#include "daily.h"
#include "overview.h"
#include "pdfreportwriter.h"

namespace {

// A row of controls indented under the checkbox of their section.
QWidget *indented(QLayout *layout)
{
    auto *w = new QWidget;
    layout->setContentsMargins(24, 0, 0, 0);
    w->setLayout(layout);
    return w;
}

// The graphs of gv a printed report shows: those visible and with data.
int printedGraphs(gGraphView *gv)
{
    int count = 0;
    for (int i = 0; gv && i < gv->size(); ++i) {
        if ((*gv)[i]->visible() && !(*gv)[i]->isEmpty()) ++count;
    }
    return count;
}

} // namespace

PdfReportDialog::PdfReportDialog(Daily *daily, Overview *overview, QWidget *parent)
    : QDialog(parent), m_daily(daily), m_overview(overview)
{
    setWindowTitle(tr("Combined PDF Report"));
    m_lastNight = p_profile->LastDay(MT_CPAP);
    if (!m_lastNight.isValid()) m_lastNight = p_profile->LastDay();
    auto *layout = new QVBoxLayout(this);

    // the period, for every section
    auto *periodBox = new QGroupBox(tr("Period"));
    auto *periodLayout = new QGridLayout(periodBox);
    m_period = new QButtonGroup(this);
    const QStringList periods { tr("Last 7 days"), tr("Last 30 days"), tr("Last 90 days"), tr("From") };
    for (int i = 0; i < periods.size(); ++i) {
        auto *b = new QRadioButton(periods[i]);
        if (i < 3) b->setToolTip(tr("Counted back from the last night with CPAP data"));
        m_period->addButton(b, i);
        periodLayout->addWidget(b, i < 3 ? 0 : 1, i < 3 ? i : 0);
    }
    m_from = new QDateEdit;
    m_to = new QDateEdit;
    for (QDateEdit *e : { m_from, m_to }) {
        e->setCalendarPopup(true);
        e->setDisplayFormat(QLocale().dateFormat(QLocale::ShortFormat));
        if (p_profile->FirstDay().isValid() && m_lastNight.isValid()) e->setDateRange(p_profile->FirstDay(), m_lastNight);
    }
    periodLayout->addWidget(m_from, 1, 1);
    periodLayout->addWidget(new QLabel(tr("to")), 1, 2, Qt::AlignCenter);
    periodLayout->addWidget(m_to, 1, 3);
    layout->addWidget(periodBox);

    // the sections, in the order the report prints them
    auto *sections = new QGroupBox(tr("Include"));
    auto *sectionsLayout = new QVBoxLayout(sections);

    m_statistics = new QCheckBox(tr("Statistics of the period"));
    sectionsLayout->addWidget(m_statistics);
    auto *stats = new QVBoxLayout;
    m_statsSettings = new QCheckBox(tr("Changes to device settings"));
    m_statsOximetry = new QCheckBox(tr("Oximetry (if there is data)"));
    m_statsDevices = new QCheckBox(tr("Device information"));
    stats->addWidget(m_statsSettings);
    stats->addWidget(m_statsOximetry);
    stats->addWidget(m_statsDevices);
    sectionsLayout->addWidget(indented(stats));

    m_overview_ = new QCheckBox(tr("Overview: the graphs now shown on the Overview tab, over the period"));
    sectionsLayout->addWidget(m_overview_);

    m_daily_ = new QCheckBox(tr("Daily: each night as the Daily tab prints it"));
    sectionsLayout->addWidget(m_daily_);
    auto *nights = new QHBoxLayout;
    m_nights = new QButtonGroup(this);
    const QStringList nightLabels { tr("Last night"), tr("Last 3"), tr("Last 7"), tr("All nights of the period") };
    for (int i = 0; i < nightLabels.size(); ++i) {
        auto *b = new QRadioButton(nightLabels[i]);
        m_nights->addButton(b, i);
        nights->addWidget(b);
        if (i == PdfReportOptions::AllNights) m_allNights = b;
    }
    nights->addStretch();
    sectionsLayout->addWidget(indented(nights));
    layout->addWidget(sections);

    auto *privacy = new QGroupBox(tr("Personal data"));
    auto *privacyLayout = new QVBoxLayout(privacy);
    m_serial = new QCheckBox(tr("Device serial numbers"));
    privacyLayout->addWidget(m_serial);
    // not a choice of this window: say which way the setting the reports follow is
    auto *personal = new QLabel(AppSetting->showPersonalData()
        ? tr("Your name and contact details are printed, because View > Show Personal Data is on.")
        : tr("Your name and contact details are left out, because View > Show Personal Data is off."));
    personal->setWordWrap(true);
    privacyLayout->addWidget(personal);
    layout->addWidget(privacy);

    auto *bottom = new QHBoxLayout;
    m_pages = new QLabel;
    bottom->addWidget(m_pages, 1);
    auto *buttons = new QDialogButtonBox;
    QPushButton *cancel = buttons->addButton(tr("Cancel"), QDialogButtonBox::RejectRole);
    m_create = buttons->addButton(tr("Create Report..."), QDialogButtonBox::ActionRole);
    cancel->setAutoDefault(false);   // focus on Cancel must not make Return cancel
    m_create->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_create, &QPushButton::clicked, this, &PdfReportDialog::create);
    bottom->addWidget(buttons);
    layout->addLayout(bottom);

    // every change re-estimates the pages
    for (QCheckBox *c : findChildren<QCheckBox *>()) connect(c, &QCheckBox::toggled, this, &PdfReportDialog::update);
    connect(m_period, &QButtonGroup::idToggled, this, [this](int, bool on) { if (on) update(); });
    connect(m_nights, &QButtonGroup::idToggled, this, [this](int, bool on) { if (on) update(); });
    connect(m_from, &QDateEdit::dateChanged, this, &PdfReportDialog::update);
    connect(m_to, &QDateEdit::dateChanged, this, &PdfReportDialog::update);

    PdfReportOptions o = PdfReportOptions::fromMap(p_profile->general->pdfReportOptions());
    if (!o.from.isValid() || !o.to.isValid()) {
        const QPair<QDate, QDate> last30 = PdfReportOptions().range(m_lastNight);
        o.from = last30.first;
        o.to = last30.second;
    }
    setOptions(o);
}

PdfReportOptions PdfReportDialog::options() const
{
    PdfReportOptions o;
    o.period = PdfReportOptions::PeriodKind(std::max(0, m_period->checkedId()));
    o.from = m_from->date();
    o.to = m_to->date();
    o.daily = m_daily_->isChecked();
    o.nights = PdfReportOptions::NightsKind(std::max(0, m_nights->checkedId()));
    o.overview = m_overview_->isChecked();
    o.statistics = m_statistics->isChecked();
    o.statsSettings = m_statsSettings->isChecked();
    o.statsOximetry = m_statsOximetry->isChecked();
    o.statsDevices = m_statsDevices->isChecked();
    o.serialNumbers = m_serial->isChecked();
    return o;
}

void PdfReportDialog::setOptions(const PdfReportOptions &o)
{
    m_loading = true;
    if (QAbstractButton *b = m_period->button(o.period)) b->setChecked(true);
    m_from->setDate(o.from);
    m_to->setDate(o.to);
    m_daily_->setChecked(o.daily);
    if (QAbstractButton *b = m_nights->button(o.nights)) b->setChecked(true);
    m_overview_->setChecked(o.overview);
    m_statistics->setChecked(o.statistics);
    m_statsSettings->setChecked(o.statsSettings);
    m_statsOximetry->setChecked(o.statsOximetry);
    m_statsDevices->setChecked(o.statsDevices);
    m_serial->setChecked(o.serialNumbers);
    m_loading = false;
    update();
}

QList<QDate> PdfReportDialog::cpapNights(const QPair<QDate, QDate> &range) const
{
    QList<QDate> nights;
    for (QDate d = range.first; d.isValid() && d <= range.second; d = d.addDays(1)) {
        Day *day = p_profile->GetDay(d, MT_CPAP);
        if (day && day->hours(MT_CPAP) > 0) nights << d;
    }
    return nights;
}

void PdfReportDialog::update()
{
    if (m_loading) return;
    const PdfReportOptions o = options();
    const bool custom = o.period == PdfReportOptions::Custom;
    m_from->setEnabled(custom);
    m_to->setEnabled(custom);
    for (QAbstractButton *b : m_nights->buttons()) b->setEnabled(o.daily);
    for (QCheckBox *c : { m_statsSettings, m_statsOximetry, m_statsDevices }) c->setEnabled(o.statistics);

    const QPair<QDate, QDate> range = o.range(m_lastNight);
    const QList<QDate> all = cpapNights(range);
    m_allNights->setText(tr("All nights of the period (%1)").arg(all.size()));

    const int dailyGraphs = m_daily ? m_daily->graphView()->visibleGraphs() : 0;
    const int overviewGraphs = m_overview ? printedGraphs(m_overview->graphView()) : 0;
    const int pages = estimatePages(o, int(o.nightsToPrint(all).size()), dailyGraphs, overviewGraphs,
                                    o.statsSettings ? 3 : 2);
    m_pages->setText(all.isEmpty() ? tr("No nights with CPAP data in this period")
                                   : tr("About %1 pages").arg(pages));
    m_create->setEnabled(o.anySection() && !all.isEmpty() && !(custom && o.from > o.to));
}

void PdfReportDialog::reject()
{
    if (!m_writing) QDialog::reject();
}

QString PdfReportDialog::suggestedFileName(const QDate &from, const QDate &to, const QString &userName)
{
    const QString dates = from == to ? from.toString(Qt::ISODate)
                                     : tr("%1 to %2").arg(from.toString(Qt::ISODate), to.toString(Qt::ISODate));
    QString name = userName.trimmed().isEmpty() ? tr("OSCAR report %1").arg(dates)
                                                : tr("OSCAR report %1 %2").arg(userName.trimmed(), dates);
    // what Windows, the strictest of the three, refuses in a file name
    name.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")), QStringLiteral("_"));
    return name + QStringLiteral(".pdf");
}

void PdfReportDialog::create()
{
    if (m_writing) return;
    const PdfReportOptions o = options();
    const QPair<QDate, QDate> range = o.range(m_lastNight);
    // no name in the file name when the report leaves it out
    const QString name = suggestedFileName(range.first, range.second,
                                           AppSetting->showPersonalData() ? p_profile->user->userName() : QString());
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString path = QFileDialog::getSaveFileName(this, tr("Save PDF Report"), folder + QLatin1Char('/') + name,
                                                      tr("PDF files (*.pdf)"));
    if (path.isEmpty()) return;

    PdfReportWriter writer(m_daily, m_overview);
    ProgressDialog progress(this);
    progress.setMessage(tr("Creating the report..."));
    progress.addAbortButton();
    connect(&progress, &ProgressDialog::abortClicked, this, [&writer, &progress]() {
        // shown at once; the writer stops after the graph it is drawing
        progress.setMessage(tr("Cancelling..."));
        writer.cancel();
    });
    connect(&progress, &QDialog::rejected, this, [&writer]() { writer.cancel(); });   // Esc
    progress.open();
    // the writer processes events: no second report, no closing, no changes meanwhile
    m_writing = true;
    // the name argument is spelled out: the overload that takes only the options is Qt 6.3+
    const QList<QWidget *> controls = findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget *w : controls) if (!w->isWindow()) w->setEnabled(false);
    QString error;
    const bool written = writer.write(o, m_lastNight, path, &progress, &error);
    for (QWidget *w : controls) if (!w->isWindow()) w->setEnabled(true);
    m_writing = false;
    update();   // the enabling the choices call for, not everything
    progress.allowClose();
    progress.close();
    if (!written) {
        if (!writer.cancelled()) QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    p_profile->general->setPdfReportOptions(o.toMap());

    QMessageBox done(QMessageBox::Information, windowTitle(), tr("The report is saved."), QMessageBox::Close, this);
    QPushButton *open = done.addButton(tr("Open"), QMessageBox::AcceptRole);
    done.exec();
    if (done.clickedButton() == open) QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    accept();
}
