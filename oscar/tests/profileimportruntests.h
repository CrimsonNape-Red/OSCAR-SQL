/* Profile Import Run Unit Tests Header
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PROFILEIMPORTRUNTESTS_H
#define PROFILEIMPORTRUNTESTS_H

#include <QCoreApplication>
#include <QTemporaryDir>

#include "tests/AutoTest.h"

/*! \class ProfileImportRunTests
    \brief Whole imports of small file-based profiles into an empty database
    (ProfileImporter::importProfile()) */
class ProfileImportRunTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void testFolderOfPurgedDevice();
    void testFolderOfNoDeviceIsReported();
    void testNothingMatchedFails();
    void testCutOffImportIsRecorded();
    void testDeletedProfileIsNotUnfinished();
    void testWaitingProfiles();
    void testJournalFolderOfTheJournalDevice();
    void testJournalFolderNamedAnotherWay();
    void cleanupTestCase();

private:
    /*! \brief Write a file-based profile with two CPAP devices, each with its folder
        \param name profile name
        \return path of the profile folder */
    QString makeSource(const QString & name);

    QCoreApplication * m_app = nullptr;
    QTemporaryDir * m_tempDir = nullptr;
    QString m_previousAppData;
};
DECLARE_TEST(ProfileImportRunTests)

#endif // PROFILEIMPORTRUNTESTS_H
