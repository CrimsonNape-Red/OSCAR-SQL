/* Colour scheme Unit Tests
 *
 * Checks that progress bars keep their active fill colour while OSCAR's window is inactive
 * (GitLab #490), that other widgets keep the platform's greyed inactive selection, and that dark
 * mode works with the widget style Windows 10 uses (GitLab #503) and on Linux, where Qt's desktop
 * theme plugin may ignore the scheme it is given.
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "colorschemetests.h"
#include "colorscheme.h"

#include <QApplication>
#include <QDialog>
#include <QListView>
#include <QPalette>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

#include "SleepLib/appsettings.h"
#include "SleepLib/profiles.h"
#include "uikit/theme.h"

namespace {

const QColor kAccent("#0067c0");
const QColor kOnAccent("#ffffff");
const QColor kWindow("#f0f0f0");
const QColor kText("#000000");

#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
//! The role the windows11 style fills progress bars with; Accent is new in Qt 6.6
const QPalette::ColorRole kFillRole = QPalette::Accent;
#else
//! The role older Qt fills progress bars with; Accent is new in Qt 6.6
const QPalette::ColorRole kFillRole = QPalette::Highlight;
#endif

//! \brief A palette like Qt's Windows one: the inactive selection takes the window colour
QPalette windowsLikePalette()
{
    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Highlight, kAccent);
    p.setColor(QPalette::HighlightedText, kOnAccent);
    p.setColor(kFillRole, kAccent);
    p.setColor(QPalette::Inactive, QPalette::Highlight, kWindow);
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, kText);
    p.setColor(QPalette::Inactive, kFillRole, kWindow);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor("#cccccc"));
    return p;
}

} // namespace

void ColorSchemeTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);
}

void ColorSchemeTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void ColorSchemeTests::testProgressBarPaletteKeepsActiveColours()
{
    const QPalette source = windowsLikePalette();
    const QPalette p = ColorScheme::progressBarPalette(source);

    QCOMPARE(p.color(QPalette::Inactive, QPalette::Highlight), kAccent);
    QCOMPARE(p.color(QPalette::Inactive, QPalette::HighlightedText), kOnAccent);
    QCOMPARE(p.color(QPalette::Inactive, kFillRole), kAccent);
    // Nothing else changes
    QCOMPARE(p.color(QPalette::Disabled, QPalette::Highlight), source.color(QPalette::Disabled, QPalette::Highlight));
    QCOMPARE(p.color(QPalette::Inactive, QPalette::Window), kWindow);
    QCOMPARE(p.color(QPalette::Active, QPalette::Highlight), kAccent);
}

void ColorSchemeTests::testProgressBarsKeepColourWhenInactive()
{
    QApplication::setPalette(windowsLikePalette());
    // On Windows OSCAR always has an application style sheet (see ToolTipColors::apply())
    qApp->setStyleSheet(QStringLiteral("QComboBox QAbstractItemView::item { padding: 0px 0px; margin: 0px; }"));
    ColorScheme::applyProgressBarPalette();

    // As in ProgressDialog: a progress bar inside a dialog, polished before it is drawn
    QDialog dialog;
    auto *bar = new QProgressBar(&dialog);
    auto *list = new QListView(&dialog);
    bar->ensurePolished();
    list->ensurePolished();
    QCOMPARE(bar->palette().color(QPalette::Inactive, kFillRole), kAccent);
    QCOMPARE(bar->palette().color(QPalette::Inactive, QPalette::Highlight), kAccent);
    // Selections elsewhere still grey out in an inactive window
    QCOMPARE(list->palette().color(QPalette::Inactive, QPalette::Highlight), kWindow);

    // Setting the whole application palette drops class palettes, as a theme change does,
    // which is why apply() and MainWindow's theme change handler apply it again
    QPalette changed = windowsLikePalette();
    changed.setColor(QPalette::Base, QColor("#fafafa"));    // a different palette, or Qt ignores it
    QApplication::setPalette(changed);
    auto *dropped = new QProgressBar(&dialog);
    dropped->ensurePolished();
    QCOMPARE(dropped->palette().color(QPalette::Inactive, kFillRole), kWindow);
    ColorScheme::applyProgressBarPalette();
    auto *restored = new QProgressBar(&dialog);
    restored->ensurePolished();
    QCOMPARE(restored->palette().color(QPalette::Inactive, kFillRole), kAccent);

    qApp->setStyleSheet(QString());
}

void ColorSchemeTests::testDarkModeWithWindows10Style()
{
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Unknown) {
        QSKIP("Windows high contrast is on, which has no light or dark mode");
    }
    Preferences *oldPref = p_pref;
    AppWideSetting *oldSetting = AppSetting;
    p_pref = new Preferences("ColorSchemeTests");      // never opened or saved
    AppSetting = new AppWideSetting(p_pref);

    QApplication::setPalette(QPalette());               // drop the palette set by the test above
    // Windows 10's default style. As in main(): the style sheet is there before the first apply()
    QApplication::setStyle(QStyleFactory::create("windowsvista"));
    ColorScheme::captureStartupStyle();
    qApp->setStyleSheet(QStringLiteral("QComboBox QAbstractItemView::item { padding: 0px 0px; margin: 0px; }"));
    AppSetting->setColorScheme(CSC_Light);
    ColorScheme::apply();
    QPushButton button;
    button.ensurePolished();
    const QPalette light = QApplication::palette();
    const bool lightAtStart = !Theme::isDark(light);
    const bool nativeAtStart = !ColorScheme::fusionForDarkMode();

    AppSetting->setColorScheme(CSC_Dark);               // the moon button
    ColorScheme::apply();
    const bool darkAfterMoon = Theme::isDark(QApplication::palette());
    const bool fusionAfterMoon = ColorScheme::fusionForDarkMode();

    AppSetting->setColorScheme(CSC_Light);              // the sun button
    ColorScheme::apply();
    const bool lightAfterSun = !Theme::isDark(QApplication::palette());
    const QColor baseAfterSun = QApplication::palette().color(QPalette::Base);
    const bool nativeAfterSun = !ColorScheme::fusionForDarkMode();

    // Qt reports a light/dark change made in Windows itself the same way as this one, without
    // a call to apply()
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    const bool darkAfterSystem = Theme::isDark(QApplication::palette());

    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Unknown);
    qApp->setStyleSheet(QString());
    delete AppSetting;
    delete p_pref;
    AppSetting = oldSetting;
    p_pref = oldPref;

    QVERIFY(lightAtStart);
    QVERIFY(nativeAtStart);
    QVERIFY(darkAfterMoon);
    QVERIFY(fusionAfterMoon);
    QVERIFY(lightAfterSun);
    QCOMPARE(baseAfterSun, light.color(QPalette::Base));
    QVERIFY(nativeAfterSun);
    QVERIFY(darkAfterSystem);
#else
    QSKIP("Only Windows with Qt 6.8 or later switches between the native style and Fusion");
#endif
}

void ColorSchemeTests::testChoiceWorksOnLinux()
{
#ifdef Q_OS_LINUX
    // The result must be the same whether Qt changes the scheme or ignores the request, as it does
    // with Qt 6.8's GTK theme plugin (QT_QPA_PLATFORMTHEME=gtk3) and on the offscreen platform
    Preferences *oldPref = p_pref;
    AppWideSetting *oldSetting = AppSetting;
    p_pref = new Preferences("ColorSchemeTests");      // never opened or saved
    AppSetting = new AppWideSetting(p_pref);

    QApplication::setPalette(QPalette());               // drop the palette set by the tests above
    ColorScheme::captureStartupStyle();
    const bool systemDark = Theme::isDark(QApplication::palette());

    const QList<ColorSchemeChoice> choices = { CSC_Dark, CSC_Light, CSC_Dark, CSC_System, CSC_Light, CSC_System };
    QList<bool> dark;
    QList<bool> readable;
    for (ColorSchemeChoice choice : choices) {
        AppSetting->setColorScheme(choice);
        ColorScheme::apply();
        const QPalette p = QApplication::palette();
        dark << Theme::isDark(p);
        readable << (qAbs(p.color(QPalette::Text).lightness() - p.color(QPalette::Base).lightness()) > 128
                     && qAbs(p.color(QPalette::WindowText).lightness() - p.color(QPalette::Window).lightness()) > 128);
    }

    delete AppSetting;
    delete p_pref;
    AppSetting = oldSetting;
    p_pref = oldPref;

    QCOMPARE(dark, QList<bool>({ true, false, true, systemDark, false, systemDark }));
    QVERIFY(!readable.contains(false));
#else
    QSKIP("Linux only");
#endif
}
