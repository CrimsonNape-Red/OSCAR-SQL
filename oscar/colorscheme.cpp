/* Colour scheme
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "colorscheme.h"

#include <QApplication>
#include <QDebug>
#include <QEvent>
#include <QOperatingSystemVersion>
#include <QPalette>
#include <QString>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

#include "SleepLib/appsettings.h"
#include "uikit/theme.h"

namespace ColorScheme {

namespace {

//! \brief True while OSCAR shows a different scheme from the system's; set by apply()
bool s_differsFromSystem = false;

//! \brief True while Fusion stands in for Windows 10's native style; see fusionForDarkMode()
bool s_fusionForDarkMode = false;

//! \brief Name of the widget style OSCAR started with; set by captureStartupStyle()
QString s_startupStyle;

//! \brief A dark palette for the Fusion style, used where Qt can't switch the scheme itself
[[maybe_unused]] QPalette darkPalette()
{
    const QColor window(0x32, 0x32, 0x32);
    const QColor base(0x1e, 0x1e, 0x1e);
    const QColor button(0x3c, 0x3c, 0x3c);
    const QColor text(0xf0, 0xf0, 0xf0);
    const QColor disabledText(0x80, 0x80, 0x80);

    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ToolTipBase, button);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, QColor(0xa0, 0xa0, 0xa0));
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, QColor(0xff, 0x60, 0x60));
    p.setColor(QPalette::Light, QColor(0x55, 0x55, 0x55));
    p.setColor(QPalette::Midlight, QColor(0x48, 0x48, 0x48));
    p.setColor(QPalette::Mid, QColor(0x5a, 0x5a, 0x5a));
    p.setColor(QPalette::Dark, QColor(0x23, 0x23, 0x23));
    p.setColor(QPalette::Shadow, QColor(0x0a, 0x0a, 0x0a));
    p.setColor(QPalette::Highlight, QColor(0x3d, 0x7f, 0xd6));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, QColor(0x6c, 0xb6, 0xff));
    p.setColor(QPalette::LinkVisited, QColor(0xb0, 0x8c, 0xff));
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(0x50, 0x50, 0x50));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, p.color(QPalette::Highlight));
    p.setColor(QPalette::Disabled, QPalette::Accent, QColor(0x50, 0x50, 0x50));
#endif
    return p;
}

/*! \brief Tells every widget that the theme changed, as Qt 6.8+ does when the scheme changes

    The pages rebuild in the new colours on QEvent::ThemeChange (see MainWindow::changeEvent()),
    which a style and palette change alone doesn't send. */
[[maybe_unused]] void sendThemeChange()
{
    const QWidgetList widgets = QApplication::allWidgets();
    for (QWidget *widget : widgets) {
        QEvent event(QEvent::ThemeChange);
        QApplication::sendEvent(widget, &event);
    }
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
/*! \brief A light palette for the Fusion style, used where Qt stays dark when asked for light

    Fusion's own standardPalette() can't be used there: it is dark while Qt reports a dark scheme. */
[[maybe_unused]] QPalette lightPalette()
{
    const QColor window(0xef, 0xef, 0xef);
    const QColor disabledText(0xbe, 0xbe, 0xbe);

    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, Qt::black);
    p.setColor(QPalette::Base, Qt::white);
    p.setColor(QPalette::AlternateBase, QColor(0xf7, 0xf7, 0xf7));
    p.setColor(QPalette::ToolTipBase, QColor(0xff, 0xff, 0xdc));
    p.setColor(QPalette::ToolTipText, Qt::black);
    p.setColor(QPalette::PlaceholderText, QColor(0x80, 0x80, 0x80));
    p.setColor(QPalette::Text, Qt::black);
    p.setColor(QPalette::Button, window);
    p.setColor(QPalette::ButtonText, Qt::black);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Light, Qt::white);
    p.setColor(QPalette::Midlight, QColor(0xca, 0xca, 0xca));
    p.setColor(QPalette::Mid, QColor(0xb8, 0xb8, 0xb8));
    p.setColor(QPalette::Dark, QColor(0x9f, 0x9f, 0x9f));
    p.setColor(QPalette::Shadow, QColor(0x76, 0x76, 0x76));
    p.setColor(QPalette::Highlight, QColor(0x30, 0x8c, 0xc6));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, QColor(0x00, 0x00, 0xff));
    p.setColor(QPalette::LinkVisited, QColor(0xff, 0x00, 0xff));
    p.setColor(QPalette::Accent, p.color(QPalette::Highlight));
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(0x91, 0x91, 0x91));
    p.setColor(QPalette::Disabled, QPalette::Accent, QColor(0x91, 0x91, 0x91));
    return p;
}

/*! \brief Makes the colours match the saved choice on Linux; called whenever the choice or the
           scheme in effect changes

    Qt takes its colours from the desktop's theme here, which needs two corrections:

    Not every desktop theme plugin gives the scheme that is wanted. Qt 6.8's GTK one, which GNOME
    and Cinnamon use on Debian 13, ignores a scheme set by OSCAR and stays with the desktop's. And
    when GNOME itself is dark, it reports a dark scheme but still gives the light colours of the
    GTK theme. So the colours are checked as well as the scheme, and where either is wrong OSCAR
    uses the Fusion style with a palette of its own, as it does with older Qt.

    Some light themes (e.g. Mint-L) give lists and panels the window's own colour and grey text,
    so OSCAR's cards and tables lose their edges. So light mode gets Fusion's standard light
    colours; dark mode keeps the desktop's own. */
[[maybe_unused]] void matchLinuxToScheme()
{
    static bool ownPalette = false;         // OSCAR's palette stands in for the desktop's
    static bool ownPaletteDark = false;
    static bool fusionStandsIn = false;     // ... and so does Fusion, for another widget style

    QApplication::setPalette(QPalette());       // back to the desktop's colours, to judge and to keep when dark
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    const bool dark = scheme == Qt::ColorScheme::Dark
                      || (scheme == Qt::ColorScheme::Unknown && Theme::isDark(QApplication::palette()));

    const ColorSchemeChoice choice = AppSetting->colorScheme();
    const bool wantDark = choice == CSC_System ? dark : choice == CSC_Dark;
    if (wantDark != dark || (wantDark && !Theme::isDark(QApplication::palette()))) {
        const bool changed = !ownPalette || ownPaletteDark != wantDark;
        ownPalette = true;
        ownPaletteDark = wantDark;
        // Native styles ignore much of the palette; Fusion draws with it throughout
        if (QApplication::style()->name().compare(QLatin1String("fusion"), Qt::CaseInsensitive) != 0) {
            fusionStandsIn = true;
            QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        }
        QApplication::setPalette(wantDark ? darkPalette() : lightPalette());
        if (changed) {
            qDebug() << "Colour scheme: the desktop's colours don't match it, so using OSCAR's own"
                     << (wantDark ? "dark" : "light") << "palette";
            sendThemeChange();
        }
        return;
    }

    const bool wasOwnPalette = ownPalette;
    ownPalette = false;
    if (fusionStandsIn) {
        fusionStandsIn = false;
        QStyle *style = QStyleFactory::create(s_startupStyle);
        if (style) QApplication::setStyle(style);
    }
    if (dark) {
        if (wasOwnPalette) sendThemeChange();
        return;
    }
    QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion"));
    if (fusion) {
        QApplication::setPalette(fusion->standardPalette());
        delete fusion;
    }
    if (wasOwnPalette) sendThemeChange();
}

/*! \brief Swaps Windows 10's native style for Fusion while the scheme is dark, and back when light

    The windowsvista style replaces a dark palette with the light system one (see its
    polish(QPalette &) in Qt), so with it OSCAR stays light whatever scheme is set. Windows 11's
    own style and Fusion draw dark themselves and are left alone. */
[[maybe_unused]] void matchWindowsStyleToScheme()
{
    if (AppSetting->useFusionTheme()) return;
    if (s_startupStyle.compare(QLatin1String("windowsvista"), Qt::CaseInsensitive) != 0) return;

    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    if (dark == s_fusionForDarkMode) return;
    QStyle *style = QStyleFactory::create(dark ? QStringLiteral("Fusion") : s_startupStyle);
    if (!style) return;
    s_fusionForDarkMode = dark;
    QApplication::setStyle(style);      // also takes the palette again, from the new style
    qDebug() << "Colour scheme: widget style is now" << (dark ? "Fusion" : "windowsvista");
}

#ifdef Q_OS_WIN
/*! \brief Makes Windows 10 draw the title bars of open windows in the new scheme

    Windows 10 doesn't redraw a title bar in its new colour until the window is activated or
    deactivated. So each window is told that it changed to the other state and back, which only
    redraws its frame. The colour is set here too: Qt sets it from the window's palette, which can
    be later than this while the style is being changed. Windows 11 redraws title bars itself. */
void redrawTitleBars()
{
    if (QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11) return;
    const BOOL dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    const HWND active = GetForegroundWindow();
    const QWidgetList windows = QApplication::topLevelWidgets();
    for (const QWidget *window : windows) {
        if (!window->isVisible() || !window->internalWinId()) continue;
        const HWND hwnd = reinterpret_cast<HWND>(window->internalWinId());
        // Popups and tooltips have no title bar
        if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) continue;
        // DWMWA_USE_IMMERSIVE_DARK_MODE, by number as older SDKs lack it; 19 before Windows 10 20H1
        if (FAILED(DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark)))) {
            DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
        }
        const BOOL isActive = hwnd == active;
        // DefWindowProc, not SendMessage: Qt needn't hear of a change that isn't one
        DefWindowProcW(hwnd, WM_NCACTIVATE, !isActive, 0);
        DefWindowProcW(hwnd, WM_NCACTIVATE, isActive, 0);
    }
}
#endif
#endif

//! \brief Applies the saved choice; apply() without the progress bar palette
void applyScheme();

} // namespace

bool canSwitchLive()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    return true;        // Qt changes the scheme itself
#elif defined(Q_OS_LINUX)
    return true;        // older Qt: apply() swaps the Fusion style and palette while OSCAR runs
#else
    return false;
#endif
}

void captureStartupStyle()
{
    s_startupStyle = QApplication::style()->name();
    s_fusionForDarkMode = false;
}

void apply()
{
    applyScheme();
    applyProgressBarPalette();  // after any change of style or application palette, which drop it
}

namespace {

void applyScheme()
{
    if (!AppSetting) return;
    const ColorSchemeChoice choice = AppSetting->colorScheme();

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    Qt::ColorScheme scheme = Qt::ColorScheme::Unknown;     // Unknown follows the system
    if (choice == CSC_Light) scheme = Qt::ColorScheme::Light;
    else if (choice == CSC_Dark) scheme = Qt::ColorScheme::Dark;
    // Qt reports the system's own scheme only while no choice is forced: before the first
    // call here, and whenever the choice is "System".
    static Qt::ColorScheme systemScheme = QGuiApplication::styleHints()->colorScheme();
    QGuiApplication::styleHints()->setColorScheme(scheme);
    if (scheme == Qt::ColorScheme::Unknown) {
        systemScheme = QGuiApplication::styleHints()->colorScheme();
    }
    s_differsFromSystem = scheme != Qt::ColorScheme::Unknown
                          && systemScheme != Qt::ColorScheme::Unknown && scheme != systemScheme;
#ifdef Q_OS_WIN
    static bool watchingStyle = false;
    if (!watchingStyle) {
        // Qt sends this signal before the widgets hear of the change, so they see it in the
        // right style. It comes for OSCAR's own choice and for a change made in Windows.
        watchingStyle = true;
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
                         qApp, [](Qt::ColorScheme) { matchWindowsStyleToScheme(); });
        // Queued, so that the style and palette have changed by then
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
                         qApp, [](Qt::ColorScheme) { redrawTitleBars(); }, Qt::QueuedConnection);
    }
    matchWindowsStyleToScheme();        // at startup the scheme may be dark already, with no signal
#endif
#ifdef Q_OS_LINUX
    static bool watching = false;
    if (!watching) {
        // Also follows the desktop when it changes between light and dark while OSCAR is open
        watching = true;
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
                         qApp, [](Qt::ColorScheme) { matchLinuxToScheme(); });
    }
    matchLinuxToScheme();
#endif
    qDebug() << "Colour scheme: choice" << int(choice) << "in effect" << int(QGuiApplication::styleHints()->colorScheme());
#else
    // Qt can't change the scheme itself here, so OSCAR swaps the style and palette. The style
    // and colours the system gave at startup are kept, to judge "dark" by and to go back to.
    // Called again after startup only where canSwitchLive() says so (Linux).
    static bool captured = false;
    static QString systemStyle;
    static bool systemDark = false;
    static bool overridden = false;     // Fusion with OSCAR's own palette is in effect
    if (!captured) {
        captured = true;
        systemStyle = QApplication::style()->name();    // after the Fusion preference
        systemDark = Theme::isDark(QApplication::palette());
    }
    const bool wantDark = choice == CSC_Dark || (choice == CSC_System && systemDark);
    s_differsFromSystem = wantDark != systemDark;
    if (choice == CSC_System || wantDark == systemDark) {
        if (overridden) {
            overridden = false;
            QApplication::setStyle(QStyleFactory::create(systemStyle));
            QApplication::setPalette(QPalette());   // back to the system's colours
            sendThemeChange();
        }
        qDebug() << "Colour scheme: following the system, dark =" << systemDark;
        return;
    }
    // Native styles ignore much of the palette, so use Fusion, which draws with it throughout.
    const bool atStartup = !overridden && QApplication::allWidgets().isEmpty();
    overridden = true;
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QApplication::setPalette(wantDark ? darkPalette() : QApplication::style()->standardPalette());
    if (!atStartup) sendThemeChange();
    qDebug() << "Colour scheme: Fusion with a" << (wantDark ? "dark" : "light") << "palette";
#endif
}

} // namespace

QPalette progressBarPalette(const QPalette &palette)
{
    QPalette result = palette;
    const QList<QPalette::ColorRole> roles = {
        QPalette::Highlight, QPalette::HighlightedText,
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        // Accent is new in Qt 6.6; the windows11 style (Qt 6.7) fills progress bars with it.
        // Older Qt fills them with Highlight.
        QPalette::Accent,
#endif
    };
    for (QPalette::ColorRole role : roles) {
        result.setBrush(QPalette::Inactive, role, palette.brush(QPalette::Active, role));
    }
    return result;
}

void applyProgressBarPalette()
{
    QApplication::setPalette(progressBarPalette(QApplication::palette()), "QProgressBar");
}

bool fusionForDarkMode()
{
    return s_fusionForDarkMode;
}

bool nativeDialogsMatch()
{
#ifdef Q_OS_WIN
    return !s_differsFromSystem;
#else
    return true;
#endif
}

void reapplyAfterShow()
{
#if defined(Q_OS_MACOS) && QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (!s_differsFromSystem) return;
    // It takes a change of scheme: setting the chosen one a second time leaves the native
    // controls as they are. No pause is needed between the two steps, so nothing is drawn
    // in macOS's scheme.
    qDebug() << "Colour scheme: applying again now the window is shown";
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Unknown);    // macOS's own scheme
    apply();
#endif
}

} // namespace ColorScheme
