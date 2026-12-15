/* Graph theme Unit Tests
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "tests/AutoTest.h"

/*! \class GraphThemeTests
    \brief The dark-mode colour of graph text: legible against the dark graph background, with
    the light-mode shades of grey still distinct */
class GraphThemeTests : public QObject
{
    Q_OBJECT
private slots:
    void testAxisGreyTextIsLegible();
    void testGreyTextKeepsItsLightModeContrast();
    void testShadesOfGreyTextStayDistinct();
    void testBlackTextIsTheDarkInk();
    void testFaintGreyTextIsLegible();
    void testColouredTextIsLegibleAndKeepsItsHue();
    void testTextKeepsTransparency();
    void testLinesKeepTheQuietGrey();
    void testPrintedTextIsUnchanged();
};
DECLARE_TEST(GraphThemeTests)
