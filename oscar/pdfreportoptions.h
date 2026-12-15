/* PDF Report Options Header
 *
 * The choices of the Combined PDF Report: its period, its sections and how much of each.
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PDFREPORTOPTIONS_H
#define PDFREPORTOPTIONS_H

#include <QDate>
#include <QList>
#include <QPair>
#include <QVariantMap>

/*! \brief What a combined PDF report holds: its period, sections and how much of each.

    Two things are not choices of the report and so are not here: the page size (Preferences,
    "PDF page size") and personal data, which follows View -> Show Personal Data as the other
    printed reports do. */
struct PdfReportOptions {
    //! The period: a number of days ending on the last night with CPAP data, or two dates.
    enum PeriodKind { Last7, Last30, Last90, Custom };
    //! How many of the period's nights the Daily section prints, counted from its end.
    enum NightsKind { LastNight, Last3, Last7Nights, AllNights };

    PeriodKind period = Last30;
    QDate from, to;                  //!< the Custom period
    bool daily = false;              //!< nights as the Daily tab prints them
    NightsKind nights = Last7Nights;
    bool overview = false;           //!< the Overview's visible graphs over the period
    bool statistics = true;          //!< the Statistics of the period
    bool statsSettings = true;       //!< Statistics: changes to device settings
    bool statsOximetry = true;       //!< Statistics: the oximetry rows
    bool statsDevices = false;       //!< Statistics: the device list
    bool serialNumbers = false;      //!< device serial numbers, wherever a device is named

    //! The report's dates: the last 7, 30 or 90 days up to \a lastNight, or from and to.
    QPair<QDate, QDate> range(const QDate &lastNight) const;
    //! \a range cut to the days that have data, \a first to \a last (left as is when unknown).
    static QPair<QDate, QDate> clamped(const QPair<QDate, QDate> &range, const QDate &first, const QDate &last);
    //! The nights the Daily section prints: of \a cpapNights, those in range(), the chosen
    //! number from its end, oldest first.
    QList<QDate> nightsToPrint(const QList<QDate> &cpapNights) const;
    bool anySection() const { return daily || overview || statistics; }

    QVariantMap toMap() const;
    //! The options saved by toMap(); anything missing or unknown keeps its default.
    static PdfReportOptions fromMap(const QVariantMap &map);
};

/*! \brief Roughly how many pages the report takes: the title page, \a statisticsPages for the
    statistics, the Overview's \a overviewGraphs, \a nights printed with \a dailyGraphs visible
    on the Daily tab, and the index of nights when more than one night is printed. */
int estimatePages(const PdfReportOptions &o, int nights, int dailyGraphs, int overviewGraphs, int statisticsPages);

#endif // PDFREPORTOPTIONS_H
