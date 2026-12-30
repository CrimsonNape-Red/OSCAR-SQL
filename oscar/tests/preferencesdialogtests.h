/* Preferences Dialog Unit Tests
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PREFERENCESDIALOGTESTS_H
#define PREFERENCESDIALOGTESTS_H

#include "tests/AutoTest.h"

class QApplication;

/*! \class PreferencesDialogTests
    \brief The Preferences dialog on small screens: its size and position, and OK and Cancel in view. */
class PreferencesDialogTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void testGeometryOnScreen_data();
    void testGeometryOnScreen();
    void testButtonsInViewAtAnyHeight();

private:
    //! The tests use widgets, which need a QApplication; each suite owns its own
    QApplication *m_app = nullptr;
};
DECLARE_TEST(PreferencesDialogTests)

#endif // PREFERENCESDIALOGTESTS_H
