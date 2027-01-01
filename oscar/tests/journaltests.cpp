/* Journal Unit Tests
 *
 * Adds bookmarks of an exported journal to a profile in an empty database, and reads them
 * back from the database: what is only in memory is gone when OSCAR closes. Also sets and
 * removes the note of a day.
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "journaltests.h"

#include <QDomDocument>
#include <QTextDocument>

#include "daily.h"
#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/journal.h"
#include "SleepLib/machine_common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"

namespace {

const QString kProfileName = QStringLiteral("JournalTests");

/*! \brief The element of a day with one bookmark, as Journal::BackupJournal() writes it
    \param doc holds the element, and must outlive it */
QDomElement dayWithBookmark(QDomDocument & doc, const QString & name, qint64 start)
{
    QDomElement day = doc.createElement("day");
    QDomElement list = doc.createElement("bookmarks");
    QDomElement bookmark = doc.createElement("bookmark");
    bookmark.setAttribute("notes", name);
    bookmark.setAttribute("start", QString::number(start));
    bookmark.setAttribute("end", QString::number(start + 60000));
    list.appendChild(bookmark);
    day.appendChild(list);
    return day;
}

} // namespace

void JournalTests::initTestCase()
{
    // QtSql needs an app, and the notes' QTextDocument a GUI one (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);

    if (DatabaseManager::instance().isOpen())
        DatabaseManager::instance().close();

    m_tempDir = new QTemporaryDir();
    QVERIFY(m_tempDir->isValid());
    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());

    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(GetAppData() + QStringLiteral("/oscar.db")));
    schema::init();
    Profiles::Scan();

    const QString profileDir = m_tempDir->path() + QStringLiteral("/Profiles/") + kProfileName;
    p_profile = Profiles::Create(kProfileName, &profileDir);
    QVERIFY(p_profile != nullptr);
    // Opening a profile sets this; a profile that was just created doesn't have it yet
    p_profile->setDatabaseId(ProfileRepository().findByUsername(kProfileName).id);
    QVERIFY(p_profile->getDatabaseId() > 0);
}

QStringList JournalTests::storedBookmarks(QDate date) const
{
    Session * journal = GetOrCreateJournalSession(date);
    if (!journal) return QStringList("no journal session");
    Session stored(journal->machine(), journal->session());
    if (!stored.LoadFromDatabase()) return QStringList("not in the database");
    return stored.settings.value(Bookmark_Notes).toStringList();
}

// GitLab #517: a day on which bookmarks are all there is to restore.
void JournalTests::testRestoredBookmarksAreStored()
{
    const QDate date(2026, 3, 1);
    QDomDocument doc;
    QVERIFY(Journal::RestoreBookmarks(dayWithBookmark(doc, "Leak", 1000000), date));
    QCOMPARE(storedBookmarks(date), QStringList("Leak"));
}

// The day's own bookmarks stay, and restoring the same file again changes nothing.
void JournalTests::testRestoredBookmarksJoinThoseOfTheDay()
{
    const QDate date(2026, 3, 2);
    QDomDocument doc;
    QVERIFY(Journal::RestoreBookmarks(dayWithBookmark(doc, "First", 1000000), date));
    QVERIFY(Journal::RestoreBookmarks(dayWithBookmark(doc, "Second", 2000000), date));
    QVERIFY(!Journal::RestoreBookmarks(dayWithBookmark(doc, "Second", 2000000), date));
    QCOMPARE(storedBookmarks(date), QStringList({ "First", "Second" }));
}

// Imports by early 2.0 test versions stored a 0 in place of each bookmark list (GitLab #127).
void JournalTests::testRestoredBookmarksReplaceDamagedOnes()
{
    const QDate date(2026, 3, 3);
    Session * journal = GetOrCreateJournalSession(date);
    QVERIFY(journal != nullptr);
    journal->settings[Bookmark_Start] = 0.0;
    journal->settings[Bookmark_End] = 0.0;
    journal->settings[Bookmark_Notes] = 0.0;

    QDomDocument doc;
    QVERIFY(Journal::RestoreBookmarks(dayWithBookmark(doc, "Leak", 1000000), date));
    QCOMPARE(storedBookmarks(date), QStringList("Leak"));
}

// GitLab #518: no Daily page is open here, so only the note itself can decide. A second note
// takes the place of the first.
void JournalTests::testNoteIsSet()
{
    QDate date(2026, 3, 4);
    for (const QString text : { QStringLiteral("Slept well"), QStringLiteral("Slept badly") }) {
        QTextDocument note;
        note.setPlainText(text);
        Daily::set_JournalNotesHtml(date, note.toHtml());
        Session * journal = Daily::GetJournalSession(date);
        QVERIFY(journal != nullptr);
        QCOMPARE(Daily::convertHtmlToPlainText(journal->settings.value(Journal_Notes).toString()), text);
    }
}

// An emptied notes box still gives a whole HTML document.
void JournalTests::testNoteWithoutTextIsRemoved()
{
    QDate date(2026, 3, 5);
    Session * journal = Daily::CreateJournalSession(date);
    QVERIFY(journal != nullptr);
    journal->settings[Journal_Notes] = QStringLiteral("<p>Old note</p>");

    Daily::set_JournalNotesHtml(date, QTextDocument().toHtml());
    QVERIFY(!journal->settings.contains(Journal_Notes));
    QVERIFY(journal->IsChanged());
}

void JournalTests::cleanupTestCase()
{
    Profiles::profiles.clear();
    delete p_profile;
    p_profile = nullptr;
    delete AppSetting;
    AppSetting = nullptr;
    delete p_pref;
    p_pref = nullptr;

    DatabaseManager::instance().close();
    SetAppData(m_previousAppData);

    delete m_tempDir;
    m_tempDir = nullptr;
    delete m_app;
    m_app = nullptr;
}
