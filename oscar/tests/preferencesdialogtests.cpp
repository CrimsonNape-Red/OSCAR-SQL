/* Preferences Dialog Unit Tests
 *
 * Checks that OK and Cancel can be seen without scrolling however short the dialog is
 * (GitLab #512). ScreenFitTests checks how it is fitted to the screen.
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
