/* CSV oximetry Unit Tests
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef CSVOXIMETRYTESTS_H
#define CSVOXIMETRYTESTS_H

#include "AutoTest.h"

class CsvOximetryTests : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase();
    void cleanupTestCase();
    void testPlainRows();
    void testHeaderInAnyOrder();
    void testSeparateDateAndTimeColumns();
    void testMissingAndOutOfRange();
    void testUnsortedAndRepeated();
    void testGapsSplitRecordings();
    void testOffsetAndVariants();
    void testO2InsightProExport();
    void testBadLinesReported();
    void testUnreadDateIsNamed();
    void testHeaderNamesDateOrder();
    void testUserDateFormat();
    void testUserDateFormatErrors();
    void testUserDateFormatInFile();
    void testTimesWithoutSecondsReported();
    void testUnusableFiles();
    void testContecDetails();
    void testTimeBeforeDate();
    void testViHealthDates();
    void testMotion();
    void testMotionInSession();
    void testComments();
};

DECLARE_TEST(CsvOximetryTests)

#endif // CSVOXIMETRYTESTS_H
