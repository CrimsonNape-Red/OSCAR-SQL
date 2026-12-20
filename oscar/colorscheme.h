/* Colour scheme
 *
 * Makes the whole application light or dark as chosen in Preferences > Appearance (or with the
 * moon/sun button on the main tab bar), or lets it follow the operating system.
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef COLORSCHEME_H
#define COLORSCHEME_H

#include <QPalette>

/*! \namespace ColorScheme
    \brief Applies the user's light/dark choice (AppSetting->colorScheme()) to the application

    Qt 6.8 and later can change the colour scheme while OSCAR runs, so the choice takes effect at
    once. Older Qt cannot, so there the choice is applied with the Fusion style and a light or dark
    palette: on Linux this is done again at once when the choice changes, elsewhere only at
    startup, and changing it means restarting OSCAR.

    On Linux, Qt 6.8 and later can still give the wrong colours: the GTK theme plugin of Qt 6.8,
    used under GNOME and Cinnamon on Debian 13, ignores the request, and gives light colours when
    GNOME is dark. OSCAR checks for that and then uses the Fusion style and its own palette too.

    Windows 10's native style (windowsvista) can't draw dark: Qt gives it light colours whatever the
    scheme. So while the scheme is dark, OSCAR uses the Fusion style instead of it (GitLab #503). */
namespace ColorScheme {

//! \brief True when the colour scheme can change while OSCAR runs (Qt 6.8+, or Linux with older Qt)
bool canSwitchLive();

/*! \brief Remembers the widget style Qt chose for this system
 *
 *  Call once, straight after creating the QApplication: an application style sheet, which
 *  ToolTipColors::apply() sets on Windows, hides the name of the style. Without this call apply()
 *  doesn't know that it is on Windows 10's native style, and dark mode does nothing there.
 */
void captureStartupStyle();

/*! \brief Applies the saved choice to the application
 *
 *  Call once at startup after the preferences are loaded and the widget style is set, and again
 *  after the choice changes (only when canSwitchLive() is true). Pages and graphs see the result
 *  as a palette or theme change event.
 */
void apply();

/*! \brief True while Fusion stands in for Windows 10's native style because the scheme is dark
 *
 *  Not for Fusion chosen in Preferences (AppSetting->useFusionTheme()). Always false where the
 *  native style can draw dark itself (Windows 11, macOS, Linux) and with Qt older than 6.8.
 */
bool fusionForDarkMode();

/*! \brief True when dialogs drawn by the operating system appear in the scheme OSCAR is showing
 *
 *  Windows draws its own file dialog in the system's light or dark mode whatever scheme Qt has
 *  been given, so this is false there while OSCAR's choice differs from the system's; callers
 *  then use Qt's own dialog (see nativeDialogOption()). The system's mode is read at startup
 *  and whenever the choice is "System", so a change made in Windows while OSCAR runs with a
 *  forced choice is not seen until then. Always true on macOS, where Qt passes the choice on
 *  to the system, and on Linux, where the native dialogs have not been checked.
 */
bool nativeDialogsMatch();

/*! \brief Applies the choice again; call once the main window is on screen
 *
 *  For macOS (GitLab #397). When OSCAR's choice differs from macOS's own scheme, the scheme
 *  apply() sets at startup, before any window is shown, reaches Qt's palette but not the parts
 *  the macOS style draws with native controls (tab bars, frames): those are drawn in macOS's
 *  scheme. A change made while the window is on screen reaches both. So this goes back to
 *  macOS's scheme and straight on to the chosen one, as the user would with the moon/sun
 *  button. Both steps happen before anything is drawn.
 *
 *  Does nothing elsewhere, or when the choice doesn't differ from macOS's scheme.
 */
void reapplyAfterShow();

/*! \brief Returns \a palette with its inactive Highlight, HighlightedText and Accent set to the
 *         active ones
 *
 *  Accent only with Qt 6.6 and later, which introduced it.
 *
 *  Qt's Windows palette gives inactive windows the window colour as Highlight and Accent, which
 *  greys out list selections but also empties the progress bar of the windows11 and Fusion
 *  styles whenever OSCAR loses the focus (GitLab #490).
 */
QPalette progressBarPalette(const QPalette &palette);

/*! \brief Gives every QProgressBar the application palette with progressBarPalette()'s change
 *
 *  So a progress bar keeps its colour when another window is active, as native Windows progress
 *  bars do. Qt drops class palettes when the theme changes or the whole application palette is
 *  set, so this is called at the end of apply() and again after every theme change.
 */
void applyProgressBarPalette();

} // namespace ColorScheme

#endif // COLORSCHEME_H
