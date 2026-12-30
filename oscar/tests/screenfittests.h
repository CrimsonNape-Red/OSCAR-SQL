/* Screen Fit Unit Tests
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef SCREENFITTESTS_H
#define SCREENFITTESTS_H

#include "tests/AutoTest.h"

class QApplication;

/*! \class ScreenFitTests
    \brief ScreenFit: dialogs sized and placed to be all on the screen, and the Restore
    Profile form, which grows as it is filled in. */
class ScreenFitTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void testGeometryOnScreen_data();
    void testGeometryOnScreen();
    void testPlaceOverTallDialog();
    void testRestoreButtonsInViewAtAnyHeight();
    void testRestoreGrowsForConflict();

private:
    //! The tests use widgets, which need a QApplication; each suite owns its own
    QApplication *m_app = nullptr;
};
DECLARE_TEST(ScreenFitTests)

#endif // SCREENFITTESTS_H
