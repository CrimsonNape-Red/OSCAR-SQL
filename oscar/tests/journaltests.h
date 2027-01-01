/* Journal Unit Tests Header
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef JOURNALTESTS_H
#define JOURNALTESTS_H

#include <QApplication>
#include <QDate>
#include <QStringList>
#include <QTemporaryDir>

#include "tests/AutoTest.h"

/*! \class JournalTests
    \brief Changing the journal of a profile: bookmarks of an exported journal
    (Journal::RestoreBookmarks()) and notes (Daily::set_JournalNotesHtml()) */
class JournalTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void testRestoredBookmarksAreStored();
    void testRestoredBookmarksJoinThoseOfTheDay();
    void testRestoredBookmarksReplaceDamagedOnes();
    void testNoteIsSet();
    void testNoteWithoutTextIsRemoved();
    void cleanupTestCase();

private:
    /*! \brief Names of the day's bookmarks as the database holds them, not as they are in memory */
    QStringList storedBookmarks(QDate date) const;

    QApplication * m_app = nullptr;
    QTemporaryDir * m_tempDir = nullptr;
    QString m_previousAppData;
};
DECLARE_TEST(JournalTests)

#endif // JOURNALTESTS_H
