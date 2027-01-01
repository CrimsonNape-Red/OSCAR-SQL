/* Profile Import Run Unit Tests
 *
 * Imports small file-based (OSCAR 1.x) profiles into an empty database with
 * ProfileImporter::importProfile(), and checks what happens to folders that belong to no
 * device. The session files are empty: the importer logs and skips them, which is enough
 * to see which folders it accepts.
 *
 * Copyright (c) 2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "profileimportruntests.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlQuery>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/machine_common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/app_preferences_repository.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"
#include "profileimporter.h"

namespace {

/*! \brief Create the empty file \a path, and the folders above it
    \return true if the file is there afterwards */
bool touch(const QString & path)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QFile file(path);
    return file.open(QIODevice::WriteOnly);
}

/*! \brief Give the profile folder \a profile a device folder \a name with one session file */
bool sessionFolder(const QString & profile, const QString & name)
{
    return touch(profile + "/" + name + "/Summaries/5f000000.000");
}

/*! \brief Add a journal device with id 0x2222 to the machines.xml of the profile folder \a profile */
bool addJournalDevice(const QString & profile)
{
    QFile file(profile + "/machines.xml");
    if (!file.open(QIODevice::ReadOnly)) return false;
    QByteArray xml = file.readAll();
    file.close();
    xml.replace("</machines>", "<machine id=\"8738\" type=\"4\" class=\"Journal\"><properties/>"
                "<brand>Journal</brand><model/><serial>00002222</serial></machine></machines>");
    return file.open(QIODevice::WriteOnly) && file.write(xml) == xml.size();
}

/*! \brief Write a journal entry with one bookmark, as OSCAR 1.7.1 stores it
    \param folder the journal's folder
    \param id     session id: the start of the entry in seconds
    \param name   the bookmark's name */
bool journalEntry(const QString & folder, quint32 id, const QString & name)
{
    const QString path = folder + "/Summaries/" + QString("%1.000").arg(id, 8, 16, QLatin1Char('0'));
    if (!touch(path)) return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_4_6);
    out.setByteOrder(QDataStream::LittleEndian);
    const qint64 start = qint64(id) * 1000;
    QHash<ChannelID, QVariant> settings;
    settings[Bookmark_Start] = QVariantList{ QVariant(start) };
    settings[Bookmark_End] = QVariantList{ QVariant(start + 60000) };
    settings[Bookmark_Notes] = QStringList(name);
    out << magic << quint16(18) << filetype_summary << quint32(0x2222) << id
        << start << qint64(start + 3600000) << settings;
    // The rest holds nothing in a journal: 20 channel tables and lists, two flags, the slices
    for (int i = 0; i < 20; ++i) out << quint32(0);
    out << false << false << quint32(0);
    return out.status() == QDataStream::Ok;
}

/*! \brief The bookmark names of \a profile in the database, one JSON list for each entry */
QStringList importedBookmarks(const QString & profile)
{
    QStringList names;
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare("SELECT json_value FROM session_settings WHERE profile_id = ? AND channel_id = ? ORDER BY id");
    query.addBindValue(ProfileRepository().findByUsername(profile).id);
    query.addBindValue(Bookmark_Notes);
    if (!query.exec()) return QStringList("query failed");
    while (query.next()) names << query.value(0).toString();
    return names;
}

} // namespace

void ProfileImportRunTests::initTestCase()
{
    // note: need dummy app for QtSql even though headless (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QCoreApplication(argc, argv);

    if (DatabaseManager::instance().isOpen())
        DatabaseManager::instance().close();

    m_tempDir = new QTemporaryDir();
    QVERIFY(m_tempDir->isValid());
    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path() + "/new");
    QVERIFY(QDir().mkpath(GetAppData()));

    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(GetAppData() + QStringLiteral("/oscar.db")));
    schema::init();
}

QString ProfileImportRunTests::makeSource(const QString & name)
{
    const QString path = m_tempDir->path() + "/old/Profiles/" + name;
    if (!sessionFolder(path, "ResMed_11111111111") || !sessionFolder(path, "PRS1_22222222222"))
        return QString();
    QFile file(path + "/machines.xml");
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write("<!DOCTYPE Machines><machines>"
               "<machine id=\"4097\" type=\"1\" class=\"ResMed\"><properties/><brand>ResMed</brand>"
               "<model>AirSense</model><serial>11111111111</serial></machine>"
               "<machine id=\"8194\" type=\"1\" class=\"PRS1\"><properties/><brand>Philips</brand>"
               "<model>DreamStation</model><serial>22222222222</serial></machine>"
               "</machines>");
    return path;
}

// GitLab #504: what purging a device in OSCAR 1.7.1 leaves behind does not stop the import.
void ProfileImportRunTests::testFolderOfPurgedDevice()
{
    const QString source = makeSource("Purged");
    QVERIFY(!source.isEmpty());
    QVERIFY(touch(source + "/ResMed_33333333333/Backup/STR.edf"));

    ProfileImporter importer;
    QVERIFY2(importer.importProfile(source, "Purged"), qPrintable(importer.lastError()));
    QCOMPARE(importer.unmatchedFolders(), QStringList());
    QVERIFY(ProfileRepository().findByUsername("Purged").id > 0);
}

// A folder with sessions and no device is left out and named; the rest is imported.
void ProfileImportRunTests::testFolderOfNoDeviceIsReported()
{
    const QString source = makeSource("Stray");
    QVERIFY(!source.isEmpty());
    QVERIFY(sessionFolder(source, "ResMed_33333333333"));

    ProfileImporter importer;
    QVERIFY2(importer.importProfile(source, "Stray"), qPrintable(importer.lastError()));
    QCOMPARE(importer.unmatchedFolders(), QStringList("ResMed_33333333333"));
    QVERIFY(ProfileRepository().findByUsername("Stray").id > 0);
}

// When no folder with sessions belongs to any device there is nothing to import, and that
// is a failure, with the folders named.
void ProfileImportRunTests::testNothingMatchedFails()
{
    const QString source = makeSource("Foreign");
    QVERIFY(!source.isEmpty());
    QVERIFY(QDir(source + "/ResMed_11111111111").removeRecursively());
    QVERIFY(QDir(source + "/PRS1_22222222222").removeRecursively());
    QVERIFY(sessionFolder(source, "Zeo_0000beef"));

    ProfileImporter importer;
    QVERIFY(!importer.importProfile(source, "Foreign"));
    QVERIFY2(importer.lastError().contains("Zeo_0000beef"), qPrintable(importer.lastError()));
    QCOMPARE(ProfileRepository().findByUsername("Foreign").id, 0);
}

// While the sessions are read the profile is in the database without all its data, and is
// recorded as unfinished. Nothing is left of that record once the import returns.
void ProfileImportRunTests::testCutOffImportIsRecorded()
{
    const QString source = makeSource("CutOff");
    QVERIFY(!source.isEmpty());

    ProfileImporter importer;
    int committed = 0;
    int recorded = 0;
    connect(&importer, &ProfileImporter::progressChanged, this, [&](int current, int, const QString &) {
        if (current < 40 || current >= 100) return;     // 40: the profile has been committed
        committed++;
        if (ProfileImporter::unfinishedImports().incomplete == QStringList("CutOff")) recorded++;
    });
    QVERIFY2(importer.importProfile(source, "CutOff"), qPrintable(importer.lastError()));
    QVERIFY(committed > 0);
    QCOMPARE(recorded, committed);
    QVERIFY(ProfileImporter::unfinishedImports().isEmpty());

    // A failed or cancelled import cleans up after itself, record included
    const QString foreign = makeSource("CutOffForeign");
    QVERIFY(QDir(foreign + "/ResMed_11111111111").removeRecursively());
    QVERIFY(QDir(foreign + "/PRS1_22222222222").removeRecursively());
    QVERIFY(sessionFolder(foreign, "Zeo_0000beef"));
    ProfileImporter failing;
    QVERIFY(!failing.importProfile(foreign, "CutOffForeign"));
    QVERIFY(ProfileImporter::unfinishedImports().isEmpty());
}

// Destroying the incomplete profile ends the warning, also when it is then imported again.
void ProfileImportRunTests::testDeletedProfileIsNotUnfinished()
{
    const QString source = makeSource("Again");
    QVERIFY(!source.isEmpty());
    QVERIFY2(ProfileImporter().importProfile(source, "Again"), "first import");
    const qint64 id = ProfileRepository().findByUsername("Again").id;
    QVERIFY(id > 0);
    QVERIFY(AppPreferencesRepository().saveBlob("unfinished_import", "Again", QByteArray::number(id)));     // as if cut off
    QCOMPARE(ProfileImporter::unfinishedImports().incomplete, QStringList("Again"));

    QVERIFY(ProfileRepository().remove(id));
    QVERIFY(ProfileImporter::unfinishedImports().isEmpty());
    QVERIFY(AppPreferencesRepository().loadByCategory("unfinished_import").isEmpty());
}

// Profiles the migration had not reached are named, and forgotten when it ends.
void ProfileImportRunTests::testWaitingProfiles()
{
    const QString source = makeSource("First");
    QVERIFY(!source.isEmpty());
    ProfileImporter::recordWaiting({ "First", "Second" });
    QCOMPARE(ProfileImporter::unfinishedImports().notStarted.size(), 2);
    Preferences settings(QStringLiteral("Preferences"));
    settings.Open();
    QVERIFY2(!settings.contains("Second"), "a record was taken for an app setting");
    QVERIFY2(ProfileImporter().importProfile(source, "First"), "import");
    QCOMPARE(ProfileImporter::unfinishedImports().notStarted, QStringList("Second"));
    QVERIFY(ProfileImporter::unfinishedImports().incomplete.isEmpty());

    ProfileImporter::forgetWaiting();
    QVERIFY(ProfileImporter::unfinishedImports().isEmpty());
}

// GitLab #516: a second journal folder, which OSCAR 1.7.1 doesn't read, comes first by name.
void ProfileImportRunTests::testJournalFolderOfTheJournalDevice()
{
    const QString source = makeSource("TwoJournals");
    QVERIFY(!source.isEmpty());
    QVERIFY(addJournalDevice(source));
    QVERIFY(journalEntry(source + "/Journal_00001111", 0x5f000000, "stale"));
    QVERIFY(journalEntry(source + "/Journal_00002222", 0x5f100000, "current"));

    ProfileImporter importer;
    QVERIFY2(importer.importProfile(source, "TwoJournals"), qPrintable(importer.lastError()));
    QCOMPARE(importedBookmarks("TwoJournals"), QStringList("[\"current\"]"));
}

// The only journal folder is read whatever its name is, as before #516.
void ProfileImportRunTests::testJournalFolderNamedAnotherWay()
{
    const QString source = makeSource("OtherJournal");
    QVERIFY(!source.isEmpty());
    QVERIFY(addJournalDevice(source));
    QVERIFY(journalEntry(source + "/Journal_00001111", 0x5f000000, "only"));

    ProfileImporter importer;
    QVERIFY2(importer.importProfile(source, "OtherJournal"), qPrintable(importer.lastError()));
    QCOMPARE(importedBookmarks("OtherJournal"), QStringList("[\"only\"]"));
}

void ProfileImportRunTests::cleanupTestCase()
{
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
