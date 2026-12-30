/* Screen Fit Header
 *
 * Sizes and places dialogs so that all of them can be seen, also on small laptop screens and
 * on a second monitor with another scale factor.
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef SCREENFIT_H
#define SCREENFIT_H

#include <QMargins>
#include <QRect>
#include <QSize>

class QDialog;
class QScrollArea;
class QWidget;

//! Sizes and places dialogs so that all of them is on the screen.
namespace ScreenFit {

/*! \brief Where to put a dialog so that all of it is on the screen: centred on \p owner as
    far as the screen's edges allow, and made smaller if it doesn't fit.
    \param wanted    the size it would like to be, without the window frame
    \param frame     what the title bar and borders add on each side
    \param owner     the window it belongs to
    \param available the part of the screen not taken by the task bar
    \return the dialog's geometry, without the window frame */
QRect geometryOnScreen(const QSize &wanted, const QMargins &frame, const QRect &owner, const QRect &available);

/*! \brief Places \p dialog over \p parent's window, at its present size or as much of it as the
    screen has room for. Call it once the dialog is built, before it is shown.

    Qt moves a new dialog onto the screen but doesn't make it smaller, so the bottom of a tall
    one, usually with its buttons, would be behind the task bar. The dialog must be able to
    shrink: what doesn't fit has to scroll, with the buttons outside the scroll area. */
void placeOver(QDialog *dialog, const QWidget *parent);

/*! \brief Makes the shown \p dialog taller if the contents of its scroll area \p area need it,
    as far as the screen has room, and moves it if part of it would be off the screen. Call it
    after showing more in the scroll area. */
void growToShow(QDialog *dialog, QScrollArea *area);

} // namespace ScreenFit

#endif // SCREENFIT_H
