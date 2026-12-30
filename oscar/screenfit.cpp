/* Screen Fit Implementation
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "screenfit.h"

#include <QDialog>
#include <QGuiApplication>
#include <QLayout>
#include <QScreen>
#include <QScrollArea>

namespace {

//! What the title bar and borders add to \p window on each side.
QMargins frameOf(const QWidget *window)
{
    const QRect inner = window->geometry();
    const QRect outer = window->frameGeometry();
    return QMargins(inner.left() - outer.left(), inner.top() - outer.top(),
                    outer.right() - inner.right(), outer.bottom() - inner.bottom());
}

} // namespace

QRect ScreenFit::geometryOnScreen(const QSize &wanted, const QMargins &frame, const QRect &owner,
                                  const QRect &available)
{
    const QRect room = available.marginsRemoved(frame);
    QRect rect(QPoint(0, 0), wanted.boundedTo(room.size()));
    rect.moveCenter(owner.center());
    if (rect.right() > room.right()) rect.moveRight(room.right());
    if (rect.bottom() > room.bottom()) rect.moveBottom(room.bottom());
    if (rect.left() < room.left()) rect.moveLeft(room.left());
    if (rect.top() < room.top()) rect.moveTop(room.top());
    return rect;
}

void ScreenFit::placeOver(QDialog *dialog, const QWidget *parent)
{
    const QWidget *window = parent ? parent->window() : nullptr;
    const QScreen *screen = window ? window->screen() : QGuiApplication::primaryScreen();
    if (!screen) return;

    // The dialog has no frame until it is shown: go by the parent window's, but allow for a
    // title bar even if that one has none (full screen)
    QMargins frame(8, 40, 8, 8);
    const QRect available = screen->availableGeometry();
    QRect owner = available;
    if (window) {
        owner = window->geometry();
        frame = frame | frameOf(window);
    }
    // Setting the position too, not only the size, creates the window on the right screen. Left
    // to Qt it is created on the main screen, and on another one with a higher scale factor
    // Windows then enlarges it past the edges.
    dialog->setGeometry(geometryOnScreen(dialog->size(), frame, owner, available));
}

void ScreenFit::growToShow(QDialog *dialog, QScrollArea *area)
{
    const QWidget *contents = area->widget();
    if (!contents || !contents->layout() || !dialog->screen() || dialog->isMaximized()) return;

    // Lay out what has just been shown, so that the sizes below are the new ones
    contents->layout()->activate();
    if (dialog->layout()) dialog->layout()->activate();

    const QSize room = area->viewport()->size();
    const QLayout *layout = contents->layout();
    const int needed = layout->hasHeightForWidth() ? layout->totalHeightForWidth(room.width())
                                                   : layout->totalSizeHint().height();
    QSize wanted = dialog->size();
    if (needed > room.height()) wanted.rheight() += needed - room.height();
    // "Centred" on itself, so it stays where the user has it unless it would be off the screen
    const QRect owner(dialog->geometry().topLeft(), wanted);
    dialog->setGeometry(geometryOnScreen(wanted, frameOf(dialog), owner, dialog->screen()->availableGeometry()));
}
