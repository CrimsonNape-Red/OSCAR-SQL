/* Preferences Dialog Unit Tests
 *
 * Checks that the dialog is made to fit the screen, and that OK and Cancel can be seen without
 * scrolling however short the dialog is (GitLab #512).
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "preferencesdialogtests.h"

#include <QApplication>
#include <QDialog>
#include <QPushButton>

#include "preferencesdialog.h"
#include "ui_preferencesdialog.h"

void PreferencesDialogTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);
}

void PreferencesDialogTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void PreferencesDialogTests::testGeometryOnScreen_data()
{
    QTest::addColumn<QRect>("available");
    QTest::addColumn<QRect>("owner");
    QTest::addColumn<QRect>("expected");

    QTest::newRow("large screen: as designed, centred")
        << QRect(0, 0, 2560, 1392) << QRect(500, 150, 1400, 1100) << QRect(729, 203, 942, 994);
    QTest::newRow("1920x1080 at 125%")
        << QRect(0, 0, 1536, 816) << QRect(0, 30, 1536, 786) << QRect(297, 40, 942, 768);
    QTest::newRow("1366x768")
        << QRect(0, 0, 1366, 720) << QRect(0, 30, 1366, 690) << QRect(212, 40, 942, 672);
    QTest::newRow("second screen, main window at its right edge")
        << QRect(1920, -100, 1097, 731) << QRect(2500, 0, 900, 560) << QRect(2067, -60, 942, 683);
    QTest::newRow("narrow screen")
        << QRect(0, 0, 900, 1392) << QRect(0, 30, 900, 1300) << QRect(8, 183, 884, 994);
}

void PreferencesDialogTests::testGeometryOnScreen()
{
    QFETCH(QRect, available);
    QFETCH(QRect, owner);
    QFETCH(QRect, expected);
    const QMargins frame(8, 40, 8, 8);
    const QRect rect = PreferencesDialog::geometryOnScreen(QSize(942, 994), frame, owner, available);
    QCOMPARE(rect, expected);
    QVERIFY(available.contains(rect.marginsAdded(frame)));
}

// The real form, without a profile: the buttons are inside the dialog's visible area, in a
// tall dialog and in ones much shorter than the tabs need.
void PreferencesDialogTests::testButtonsInViewAtAnyHeight()
{
    QDialog dialog;
    Ui::PreferencesDialog ui;
    ui.setupUi(&dialog);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();

    for (int height : {994, 768, 672, 500}) {
        dialog.resize(942, height);
        QCoreApplication::processEvents();
        QCOMPARE(dialog.height(), height);
        for (QPushButton *button : {ui.okButton, ui.cancelButton}) {
            QVERIFY2(button->visibleRegion().boundingRect() == button->rect(),
                     qPrintable(QStringLiteral("%1 cut off at height %2").arg(button->objectName()).arg(height)));
        }
    }
}
