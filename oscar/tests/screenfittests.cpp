/* Screen Fit Unit Tests
 *
 * Checks how dialogs are sized and placed on small and second screens, and that the Restore
 * Profile form makes room for the name conflict options and keeps its buttons in view
 * (GitLab #512, #513).
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "screenfittests.h"

#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>

#include "screenfit.h"
#include "ui_restoredialog.h"

void ScreenFitTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);
}

void ScreenFitTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void ScreenFitTests::testGeometryOnScreen_data()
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

void ScreenFitTests::testGeometryOnScreen()
{
    QFETCH(QRect, available);
    QFETCH(QRect, owner);
    QFETCH(QRect, expected);
    const QMargins frame(8, 40, 8, 8);
    const QRect rect = ScreenFit::geometryOnScreen(QSize(942, 994), frame, owner, available);
    QCOMPARE(rect, expected);
    QVERIFY(available.contains(rect.marginsAdded(frame)));
}

// A dialog taller than any screen ends up inside the free part of it, title bar included
void ScreenFitTests::testPlaceOverTallDialog()
{
    QDialog dialog;
    dialog.resize(400, 20000);
    ScreenFit::placeOver(&dialog, nullptr);
    const QRect available = QGuiApplication::primaryScreen()->availableGeometry();
    QVERIFY(available.contains(dialog.geometry().marginsAdded(QMargins(8, 40, 8, 8))));
    QCOMPARE(dialog.width(), 400);
}

// With every group showing, Restore and Cancel are in view in a dialog of any height
void ScreenFitTests::testRestoreButtonsInViewAtAnyHeight()
{
    QDialog dialog;
    Ui::RestoreDialog ui;
    ui.setupUi(&dialog);
    for (QWidget *w : QList<QWidget *>{ui.infoGroup, ui.nameGroup, ui.conflictGroup, ui.noReplaceLabel}) w->show();
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.show();

    for (int height : {900, 672, 500}) {
        dialog.resize(560, height);
        QCoreApplication::processEvents();
        QCOMPARE(dialog.height(), height);
        for (QPushButton *button : {ui.restoreButton, ui.closeButton}) {
            QVERIFY2(button->visibleRegion().boundingRect() == button->rect(),
                     qPrintable(QStringLiteral("%1 cut off at height %2").arg(button->objectName()).arg(height)));
        }
    }
}

// The conflict options appear: the dialog gets as tall as they need, or as the screen allows
void ScreenFitTests::testRestoreGrowsForConflict()
{
    QDialog dialog;
    Ui::RestoreDialog ui;
    ui.setupUi(&dialog);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.resize(560, 450);
    ScreenFit::placeOver(&dialog, nullptr);
    dialog.show();
    QCoreApplication::processEvents();
    const int before = dialog.height();

    for (QWidget *w : QList<QWidget *>{ui.infoGroup, ui.nameGroup, ui.conflictGroup, ui.noReplaceLabel}) w->show();
    ScreenFit::growToShow(&dialog, ui.scrollArea);
    QCoreApplication::processEvents();

    QVERIFY(dialog.height() > before);
    const QRect available = dialog.screen()->availableGeometry();
    QVERIFY(available.contains(dialog.frameGeometry()));
    const bool allShown = ui.scrollContents->height() <= ui.scrollArea->viewport()->height();
    QVERIFY(allShown || dialog.frameGeometry().height() >= available.height());

    // Nothing more to show: it stays as it is
    const QRect grown = dialog.geometry();
    ScreenFit::growToShow(&dialog, ui.scrollArea);
    QCOMPARE(dialog.geometry(), grown);
}
