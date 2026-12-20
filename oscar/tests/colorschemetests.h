/* Colour scheme Unit Tests
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef COLORSCHEMETESTS_H
#define COLORSCHEMETESTS_H

#include "tests/AutoTest.h"

class QApplication;

/*! \class ColorSchemeTests
    \brief ColorScheme's progress bar palette (GitLab #490): progress bars keep their active fill
    colour while the window is inactive, and other widgets keep the platform's greyed selection.
    Also dark mode with Windows 10's native style, which can't draw dark (GitLab #503), and on
    Linux where Qt ignores the scheme it is given. */
class ColorSchemeTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void testProgressBarPaletteKeepsActiveColours();
    void testProgressBarsKeepColourWhenInactive();
    void testDarkModeWithWindows10Style();
    void testChoiceWorksOnLinux();

private:
    //! Progress bars are widgets, which need a QApplication; each suite owns its own
    QApplication *m_app = nullptr;
};
DECLARE_TEST(ColorSchemeTests)

#endif // COLORSCHEMETESTS_H
