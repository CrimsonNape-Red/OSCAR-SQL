/* Graph theme Unit Tests
 *
 * Checks the dark-mode colour of graph text (GitLab #482): axis labels, units and header
 * summaries are greys chosen for a white background, and turning them over for a dark one left
 * them too close to it. Text must reach the usual minimum contrast for text, a grey must be at
 * least as legible as it is in light mode, and lines must keep their quieter grey.
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "graphthemetests.h"
#include "Graphs/graphtheme.h"
#include "uikit/theme.h"

namespace {

const QColor kDarkBackground(0x25, 0x25, 0x25);    //!< The graphs' dark background
const QColor kSummaryGrey(90, 90, 90);             //!< A graph header's summary text
const double kTextMinimum = 4.5;                   //!< WCAG minimum contrast for text

//! \brief Contrast of \a c against the graphs' dark background
double onDark(const QColor &c)
{
    return Theme::contrast(c, kDarkBackground);
}

//! \brief \a c and its contrast, for a failure message
QByteArray describe(const QColor &c)
{
    return QString("%1 at %2:1").arg(c.name()).arg(onDark(c), 0, 'f', 2).toLatin1();
}

} // namespace

void GraphThemeTests::testAxisGreyTextIsLegible()
{
    // Axis labels and the units in a card's header: 4.4:1 on white, and 3.1:1 when merely
    // turned over for dark mode
    const QColor text = GraphTheme::darkText(GraphTheme::kAxisGrey);
    QVERIFY2(onDark(text) >= kTextMinimum, describe(text).constData());
    QVERIFY2(onDark(text) < 5.5, describe(text).constData());   // still the quietest text on the graph
    QCOMPARE(text.hslSaturation(), 0);                          // and still grey
}

void GraphThemeTests::testGreyTextKeepsItsLightModeContrast()
{
    // The header summary is 6.9:1 on white; it was 4.1:1 in dark mode
    const double light = Theme::contrast(kSummaryGrey, Qt::white);
    const QColor text = GraphTheme::darkText(kSummaryGrey);
    QVERIFY2(onDark(text) >= light, describe(text).constData());
    QVERIFY2(onDark(text) < light + 1.0, describe(text).constData());   // and no brighter than it needs
}

void GraphThemeTests::testShadesOfGreyTextStayDistinct()
{
    // A header reads title, units, summary: the summary must still stand out from the units
    const QColor units = GraphTheme::darkText(GraphTheme::kAxisGrey);
    const QColor summary = GraphTheme::darkText(kSummaryGrey);
    QVERIFY2(summary.lightness() >= units.lightness() + 20,
             qPrintable(QString("units %1, summary %2").arg(units.name(), summary.name())));
}

void GraphThemeTests::testBlackTextIsTheDarkInk()
{
    // Black text is already the lightest ink there is and is left alone, not turned white
    const QColor text = GraphTheme::darkText(Qt::black);
    QVERIFY2(qAbs(text.red() - 0xe6) <= 1 && text.hslSaturation() == 0, describe(text).constData());
}

void GraphThemeTests::testFaintGreyTextIsLegible()
{
    // The large "no data" messages are a faint grey in light mode (2.6:1); they get the minimum
    const QColor text = GraphTheme::darkText(Qt::gray);
    QVERIFY2(onDark(text) >= kTextMinimum, describe(text).constData());
    QVERIFY2(onDark(text) < 5.5, describe(text).constData());
}

void GraphThemeTests::testColouredTextIsLegibleAndKeepsItsHue()
{
    const QColor blue(0, 0, 255);
    const QColor text = GraphTheme::darkText(blue);
    QVERIFY2(onDark(text) >= kTextMinimum, describe(text).constData());
    // Pure blue can't be lightened without leaving the screen's range, so it leans towards
    // azure, as a blue line already does (19 degrees at a line's 3:1)
    QVERIFY2(qAbs(text.hslHue() - blue.hslHue()) <= 30, describe(text).constData());
    QVERIFY2(text.blue() > text.red() && text.blue() > text.green(), describe(text).constData());

    // A colour that already shows up is not touched
    const QColor yellow(255, 220, 0);
    QCOMPARE(GraphTheme::darkText(yellow), yellow);
}

void GraphThemeTests::testTextKeepsTransparency()
{
    QCOMPARE(GraphTheme::darkText(QColor(120, 120, 120, 100)).alpha(), 100);
    QCOMPARE(GraphTheme::darkText(QColor(0, 0, 255, 60)).alpha(), 60);
}

void GraphThemeTests::testLinesKeepTheQuietGrey()
{
    // Axis lines and ticks stay quieter than the labels beside them
    const QColor label = GraphTheme::darkText(GraphTheme::kAxisGrey);
    const QColor line = GraphTheme::darkInk(GraphTheme::kAxisGrey);
    QVERIFY2(onDark(line) < 3.5, describe(line).constData());
    QVERIFY2(label.lightness() > line.lightness(), describe(label).constData());
}

void GraphThemeTests::testPrintedTextIsUnchanged()
{
    // Printed graphs go on white paper and keep the light-mode colours, whatever the palette
    GraphTheme::PrintScope printing(true);
    QCOMPARE(GraphTheme::text(GraphTheme::kAxisGrey), GraphTheme::kAxisGrey);
    QCOMPARE(GraphTheme::text(kSummaryGrey), kSummaryGrey);
    QCOMPARE(GraphTheme::text(Qt::black), QColor(Qt::black));
}
