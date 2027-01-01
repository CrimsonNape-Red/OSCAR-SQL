/* Profile Importer Implementation
 *
 * Copyright (c) 2026-2027 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

//#define DBDEBUG

#include "profileimporter.h"
#include "SleepLib/profiles.h"
#include "SleepLib/machine.h"
#include "SleepLib/session.h"
#include "SleepLib/journal.h"
#include "SleepLib/progressdialog.h"
#include "database/migration_manager.h"
#include "database/app_preferences_repository.h"
#include "database/database_manager.h"
#include "database/preferences_repository.h"
#include "database/profile_repository.h"
#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "datafolderdialog.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDirIterator>
#include <QHash>
#include <QSet>
#include <QStorageInfo>
#include <QDomDocument>
#include <QDebug>
#include <QApplication>

#include <algorithm>

namespace {

/*! \brief True if \a name, a folder in a file-based profile, can be a device's folder:
    anything but the journal's folder and stray Summaries and Events folders */
bool isMachineFolderName(const QString& name)
{
    return !name.startsWith("Journal_") && (name != "Summaries") && (name != "Events");
}

/*! \brief Total size in bytes of the files in \a path and the folders below it */
qint64 folderSize(const QString& path)
{
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

/*! \brief True if QFile::copy() from \a source to \a dest shares the data instead of
    writing it again, as it can within one volume of these file systems */
bool copiesShareSpace(const QStorageInfo& source, const QStorageInfo& dest)
{
    static const QList<QByteArray> cloning = { "apfs", "btrfs", "xfs" };
    return source.isValid() && (source == dest) && cloning.contains(dest.fileSystemType().toLower());
}

/*! \brief Less free space than this after a failed import means the disk filled up */
constexpr qint64 kDiskFullBytes = 64 * 1024 * 1024;

/*! \brief app_preferences category that records unfinished imports: the key is the profile's
    name, the value its id in the database, or kNotStarted. Stored as a blob, because
    Preferences::Open() takes every other row, of any category, for an app setting. */
const QString kUnfinishedCategory = QStringLiteral("unfinished_import");
constexpr qint64 kNotStarted = 0;

bool recordUnfinished(const QString& profileName, qint64 id)
{
    return AppPreferencesRepository().saveBlob(kUnfinishedCategory, profileName, QByteArray::number(id));
}

} // namespace

ProfileImporter::ProfileImporter(QObject *parent)
    : QObject(parent)
    , m_progress(nullptr)
    , m_cancelled(false)
    , m_totalSessions(0)
    , m_loadedSessions(0)
    , m_copyFilesDone(0)
    , m_copyFilesTotal(0)
{
}

ProfileImporter::~ProfileImporter()
{
}

ProfileImporter::UnfinishedImports ProfileImporter::unfinishedImports()
{
    UnfinishedImports result;
    AppPreferencesRepository records;
    ProfileRepository profiles;
    const QList<AppPrefData> rows = records.loadByCategory(kUnfinishedCategory);
    for (const AppPrefData& row : rows) {
        const qint64 id = row.blobValue.toLongLong();
        if (id == kNotStarted) {
            if (!profiles.exists(row.key)) {
                result.notStarted.append(row.key);
                continue;
            }
        } else {
            const ProfileData profile = profiles.findById(id);
            if (profile.id == id) {
                result.incomplete.append(profile.username);
                continue;
            }
        }
        records.remove(kUnfinishedCategory, row.key);   // deleted, or imported, since
    }
    return result;
}

void ProfileImporter::recordWaiting(const QStringList& profileNames)
{
    for (const QString& name : profileNames) {
        recordUnfinished(name, kNotStarted);
    }
}

void ProfileImporter::forgetWaiting()
{
    AppPreferencesRepository records;
    const QList<AppPrefData> rows = records.loadByCategory(kUnfinishedCategory);
    for (const AppPrefData& row : rows) {
        if (row.blobValue.toLongLong() == kNotStarted) {
            records.remove(kUnfinishedCategory, row.key);
        }
    }
}

void ProfileImporter::forgetUnfinished()
{
    AppPreferencesRepository().removeCategory(kUnfinishedCategory);
}

bool ProfileImporter::importProfile(const QString& sourcePath,
                                    const QString& newProfileName,
                                    ProgressDialog* progress)
{
    const bool imported = runImport(sourcePath, newProfileName, progress);
    // A failed import removes what it had stored. If that failed too, the record has to stay.
    if (imported || !ProfileRepository().exists(newProfileName)) {
        AppPreferencesRepository().remove(kUnfinishedCategory, newProfileName);
    }
    return imported;
}

bool ProfileImporter::runImport(const QString& sourcePath,
                                const QString& newProfileName,
                                ProgressDialog* progress)
{
    m_progress = progress;
    m_lastError.clear();
    m_unmatchedFolders.clear();
    m_cancelled = false;
    m_totalSessions = 0;
    m_loadedSessions = 0;
    m_lastEventFailFile.clear();
    m_lastEventFailDbError.clear();
    
    reportProgress(0, 100, tr("Validating source profile..."));
    
    if (!validateSourceProfile(sourcePath)) {
        m_lastError = tr("Invalid source profile: %1").arg(m_lastError);
        return false;
    }

    reportProgress(0, 100, tr("Checking free disk space..."));
    if (!checkFreeSpace(sourcePath)) {
        qWarning() << "ProfileImporter:" << m_lastError;
        return false;
    }
    
    // ===== BEGIN SINGLE TRANSACTION FOR ENTIRE IMPORT =====
    // Wrap the entire import process in one transaction for maximum performance
    // If anything fails, everything rolls back cleanly
    DatabaseManager& dbMgr = DatabaseManager::instance();
    if (!dbMgr.transaction()) {
        m_lastError = tr("Failed to begin database transaction: %1").arg(dbMgr.lastError().text());
        return false;
    }
    
    qDebug() << "ProfileImporter: Started database transaction for entire import";
    
    // Create new profile folder
    QString newPath = GetAppData() + "/Profiles/" + newProfileName;
    QDir().mkpath(newPath);
    
    reportProgress(10, 100, tr("Copying profile structure..."));
    
    if (!copyProfileStructure(sourcePath, newPath)) {
        dbMgr.rollback();
        qWarning() << "ProfileImporter: Rolled back transaction due to copyProfileStructure failure";
        rollbackImport(newPath);
        return false;
    }
    
    // Copy machines.xml BEFORE creating Profile so MigrationManager can find it
    QString sourceMachinesXml = sourcePath + "/machines.xml";
    QString destMachinesXml = newPath + "/machines.xml";
    if (!QFile::copy(sourceMachinesXml, destMachinesXml)) {
        m_lastError = tr("Failed to copy machines.xml");
        dbMgr.rollback();
        qWarning() << "ProfileImporter: Rolled back transaction due to machines.xml copy failure";
        rollbackImport(newPath);
        return false;
    }
    
    reportProgress(20, 100, tr("Creating profile in database..."));
    
    // Create profile object - this initializes the database
    Profile* profile = new Profile(newPath, false);
    
    // Set username first, before migration
    profile->user->setUserName(newProfileName);
    
    reportProgress(25, 100, tr("Migrating profile metadata..."));

    // Initialize schema before migrateMetadata (uses channel IDs like Journal_Notes)
    // and before loadSessionsFromFiles (uses schema::channel[] for event parsing).
    // During startup migration, main.cpp's schema::init() has not yet been called.
    schema::init();

    if (!migrateMetadata(profile, sourcePath)) {
        dbMgr.rollback();
        qWarning() << "ProfileImporter: Rolled back transaction due to migrateMetadata failure";
        rollbackImport(newPath);
        delete profile;
        return false;
    }
    
    reportProgress(30, 100, tr("Copying user information..."));
    
    // IMPORTANT: Copy user data AFTER migration to prevent MigrationManager from overwriting it
    // Load source profile to copy user data
    Profile* sourceProfile = new Profile(sourcePath, true);
    if (sourceProfile && sourceProfile->isOpen()) {
        
        // Copy user info (keep the new username we already set)
        profile->user->setDOB(sourceProfile->user->DOB());
        profile->user->setHeight(sourceProfile->user->height());
        profile->user->setFirstName(sourceProfile->user->firstName());
        profile->user->setLastName(sourceProfile->user->lastName());
        profile->user->setAddress(sourceProfile->user->address());
        profile->user->setPhone(sourceProfile->user->phone());
        profile->user->setEmail(sourceProfile->user->email());
        profile->user->setGender(sourceProfile->user->gender());
        profile->user->setCountry(sourceProfile->user->country());
        // Copy doctor info
        profile->doctor->setName(sourceProfile->doctor->name());
        profile->doctor->setPracticeName(sourceProfile->doctor->practiceName());
        profile->doctor->setAddress(sourceProfile->doctor->address());
        profile->doctor->setPhone(sourceProfile->doctor->phone());
        profile->doctor->setEmail(sourceProfile->doctor->email());
        profile->doctor->setPatientID(sourceProfile->doctor->patientID());
        // Copy preferences (cpap, oxi, session, appearance, general) from source profile.
        // migrateExtendedData() runs on the freshly-created destination profile (which holds
        // only defaults), so we must explicitly overwrite with the source values here.
        ProfileRepository profileRepo;
        ProfileData profileData = profileRepo.findByUsername(newProfileName);
        if (profileData.id > 0) {
            PreferencesRepository prefRepo;
            if (!prefRepo.saveAllPreferences(profileData.id,
                                             sourceProfile->cpap,
                                             sourceProfile->oxi,
                                             sourceProfile->session,
                                             sourceProfile->appearance,
                                             sourceProfile->general)) {
                qWarning() << "ProfileImporter: Failed to save source preferences to database";
            }
        } else {
            qWarning() << "ProfileImporter: Could not find destination profile in database to save preferences";
        }

        // Copy source profile's raw preference hash into the destination profile.
        // profile->Save() calls saveProfilePreferencesToDatabase() which persists p_preferences
        // to the "profile" DB category. That category is authoritative over "session"/"cpap"/etc.
        // per loadExtendedDataFromDatabase(). Without this copy, the new-profile defaults
        // written by Save() would overwrite the source settings on next open.
        static const QSet<QString> skipKeys = {
            STR_GEN_DataFolder, STR_UI_UserName, STR_PREF_VersionString
        };
        for (auto it = sourceProfile->p_preferences.begin();
             it != sourceProfile->p_preferences.end(); ++it) {
            if (!skipKeys.contains(it.key())) {
                profile->p_preferences[it.key()] = it.value();
            }
        }

        // Note: We'll save user/doctor info in Profile::Save() below
        // Don't save here because profile might not be in database yet
    } else {
        qWarning() << "ProfileImporter: Failed to open source profile or profile not open";
    }
    delete sourceProfile;

    // Migrate app-level data that lives in the OSCAR 1.x data root
    // (two levels up from the profile folder: OSCAR_Data/Profiles/ProfileName → OSCAR_Data)
    QString sourceDataPath = QDir::cleanPath(QDir(sourcePath).absolutePath() + "/../..");
    copyLayoutSettings(sourceDataPath);
    if (!migrateAppSettings(sourceDataPath)) {
        qWarning() << "ProfileImporter: App settings migration failed; continuing import";
    }

    // ===== COMMIT TRANSACTION 1: profile metadata (small, fast) =====
    // Profile record, machines, user/doctor info, and preferences are now committed.
    // Session data is loaded separately so each machine's commit is small and the
    // UI stays responsive throughout.
    //
    // Look up the profile's DB id NOW, before the commit, so we can clean up via
    // cascade delete if the commit fails. (The profile row is visible to the same
    // connection inside the uncommitted transaction.)
    ProfileRepository profileRepo2;
    qint64 profileId = profileRepo2.findByUsername(newProfileName).id;

    // Committed with the profile: from here until the end the profile is there without all its
    // data, and only this record tells if OSCAR is cut off (see unfinishedImports()).
    if (profileId > 0 && !recordUnfinished(newProfileName, profileId)) {
        qWarning() << "ProfileImporter: Could not record that the import is unfinished";
    }

    reportProgress(35, 100, tr("Saving profile metadata..."));
    if (!dbMgr.commit()) {
        m_lastError = tr("Failed to commit profile metadata: %1").arg(dbMgr.lastError().text());
        qWarning() << "ProfileImporter: Failed to commit metadata transaction";
        // Belt-and-braces: remove any metadata that may have been committed outside
        // DatabaseManager's transaction tracking (guard against future regressions).
        if (profileId > 0) {
            ProfileRepository cleanupRepo;
            cleanupRepo.remove(profileId);
        }
        rollbackImport(newPath);
        delete profile;
        return false;
    }

    reportProgress(40, 100, tr("Loading session data from files..."));

    // IMPORTANT: Set p_profile before loading sessions - Session objects need it.
    // NOTE: p_profile is a global that is temporarily replaced here. reportProgress()
    // calls QApplication::processEvents(), which can dispatch Qt events while the swap
    // is active. This is safe in practice because the import dialog is modal (blocking
    // UI interaction with the main window) and no known timer touches p_profile during
    // import. If future timers or background tasks are added that read p_profile, this
    // swap should be eliminated and progress updates driven via queued signals instead.
    extern Profile* p_profile;
    Profile* savedProfile = p_profile;
    p_profile = profile;

    // loadSessionsFromFiles commits one small transaction per machine so that each
    // individual commit covers only one machine's session data rather than the entire
    // import, keeping the UI responsive.
    bool sessionsLoaded = loadSessionsFromFiles(profile, sourcePath);

    if (!sessionsLoaded) {
        p_profile = savedProfile;
        qWarning() << "ProfileImporter: Session loading failed; cleaning up committed metadata";
        if (profileId > 0) {
            ProfileRepository cleanupRepo;
            cleanupRepo.remove(profileId);
        }
        rollbackImport(newPath);
        delete profile;
        return false;
    }

    // ===== TRANSACTION 2: summaries + profile save (small, fast) =====
    if (!dbMgr.transaction()) {
        m_lastError = tr("Failed to begin transaction for summaries: %1").arg(dbMgr.lastError().text());
        p_profile = savedProfile;
        if (profileId > 0) {
            ProfileRepository cleanupRepo;
            cleanupRepo.remove(profileId);
        }
        rollbackImport(newPath);
        delete profile;
        return false;
    }

    reportProgress(85, 100, tr("Calculating daily summaries..."));

    if (!calculateSummaries(profile)) {
        // Don't fail for this - summaries can be regenerated
        qWarning() << "Failed to calculate summaries, but import succeeded";
    }

    reportProgress(92, 100, tr("Saving profile data..."));

    // IMPORTANT: Set opened state to true so Profile::Save() doesn't return early
    profile->setOpened(true);

    // Save profile (still needs p_profile set)
    if (!profile->Save()) {
        m_lastError = tr("Failed to save profile to database");
        qWarning() << "ProfileImporter: Rolled back summaries transaction due to profile Save() failure";
        dbMgr.rollback();
        p_profile = savedProfile;
        if (profileId > 0) {
            ProfileRepository cleanupRepo;
            cleanupRepo.remove(profileId);
        }
        rollbackImport(newPath);
        delete profile;
        return false;
    }

    reportProgress(96, 100, tr("Committing final data..."));

    if (!dbMgr.commit()) {
        m_lastError = tr("Failed to commit final data: %1").arg(dbMgr.lastError().text());
        qWarning() << "ProfileImporter: Failed to commit summaries transaction";
        dbMgr.rollback();
        p_profile = savedProfile;
        if (profileId > 0) {
            ProfileRepository cleanupRepo;
            cleanupRepo.remove(profileId);
        }
        rollbackImport(newPath);
        delete profile;
        return false;
    }

    // Import channel customizations for this profile immediately after import.
    // Read channels.dat directly from the source profile so user customizations
    // (colors, labels, thresholds, enabled state) are preserved without copying the file.
    // A source with no channels.dat has no customizations, and so needs no rows.
    profile->migrateChannelsToDatabase(sourcePath);

    reportProgress(100, 100, tr("Import complete!"));

    // Delete profile (still needs p_profile set - destructor may call Session methods)
    delete profile;

    // Restore p_profile AFTER profile is deleted
    p_profile = savedProfile;

    return true;
}

ProfileImporter::SourceFolderKind ProfileImporter::classifySourceFolder(const QString& path)
{
    const QDir dir(QDir(path).absolutePath());
    if (dir.exists("machines.xml"))
        return SourceFolderKind::Oscar1Profile;

    // Nearest folder first: an OSCAR 1.x data folder kept inside an OSCAR 2 data folder is
    // still OSCAR 1.x data.
    QDir level(dir);
    for (int up = 0; up <= 2; ++up) {
        const DataFolderStatus status = classifyDataFolder(level.absolutePath());
        if (status == DataFolderStatus::Oscar2)
            return SourceFolderKind::Oscar2Data;
        if (status == DataFolderStatus::Oscar1) {
            // The data folder itself, or its Profiles folder.
            if (up == 0 || (up == 1 && dir.dirName().compare("Profiles", Qt::CaseInsensitive) == 0))
                return SourceFolderKind::AboveOscar1Profile;
        }
        if (!level.cdUp())
            break;
    }

    // A Profiles folder that was copied without the rest of its data folder.
    const QStringList children = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& child : children) {
        if (QFileInfo::exists(dir.filePath(child + "/machines.xml")))
            return SourceFolderKind::AboveOscar1Profile;
    }
    return SourceFolderKind::Other;
}

bool ProfileImporter::validateSourceProfile(const QString& path)
{
    QDir dir(path);
    
    if (!dir.exists()) {
        m_lastError = tr("Source path does not exist");
        return false;
    }
    
    if (!QFile::exists(path + "/machines.xml")) {
        m_lastError = tr("Source is not a valid OSCAR profile (missing machines.xml)");
        return false;
    }
    
    return true;
}

qint64 ProfileImporter::estimateSpaceNeeded(const QString& profilePath, bool countBackups, qint64* sessionBytes)
{
    qint64 sessions = 0;
    qint64 largest = 0;
    qint64 backups = 0;
    const QStringList entries = QDir(profilePath).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& entry : entries) {
        if (!isMachineFolderName(entry)) {
            continue;
        }
        const QString folder = profilePath + "/" + entry;
        // SQLite needs a little more than the files do: 4% in a profile of 7 GB. Allow for 10%.
        const qint64 files = folderSize(folder + "/Summaries") + folderSize(folder + "/Events");
        const qint64 size = files + files / 10;
        sessions += size;
        largest = qMax(largest, size);
        if (countBackups) {
            backups += folderSize(folder + "/Backup");
        }
    }
    if (sessionBytes) {
        *sessionBytes = sessions;
    }
    return sessions + largest + backups;
}

bool ProfileImporter::fileTooLargeForFat(const QByteArray& fileSystemType, qint64 fileSize)
{
    // Linux says vfat, macOS msdos, Windows FAT or FAT32. exFAT has no such limit.
    static const QList<QByteArray> fat = { "vfat", "msdos", "fat", "fat32" };
    constexpr qint64 kFatMaxFileBytes = 0xFFFFFFFFLL;   // 4 GB less one byte
    return (fileSize > kFatMaxFileBytes) && fat.contains(fileSystemType.toLower());
}

bool ProfileImporter::checkFreeSpace(const QString& sourcePath)
{
    const QStorageInfo volume(GetAppData());
    if (!volume.isValid()) {
        return true;    // Can't tell, so try
    }
    qint64 sessionBytes = 0;
    const qint64 needed = estimateSpaceNeeded(sourcePath, !copiesShareSpace(QStorageInfo(sourcePath), volume),
                                              &sessionBytes);

    // The sessions are added to the one database file, whatever it holds already
    const qint64 databaseSize = QFileInfo(DatabaseManager::instance().databasePath()).size() + sessionBytes;
    if (fileTooLargeForFat(volume.fileSystemType(), databaseSize)) {
        m_lastError = tr("The disk that holds %1 is formatted as FAT32, which cannot hold a file larger than 4 GB. The OSCAR database would need about %2 MB. Please use a data folder on another disk.")
                          .arg(QDir::toNativeSeparators(GetAppData()))
                          .arg(databaseSize / (1024 * 1024));
        return false;
    }

    const qint64 available = volume.bytesAvailable();
    qDebug() << "ProfileImporter: import needs about" << needed / (1024 * 1024) << "MB,"
             << available / (1024 * 1024) << "MB available on" << volume.rootPath();
    if (available >= needed) {
        return true;
    }
    m_lastError = tr("Not enough free disk space: the import needs about %1 MB but only %2 MB is available on the disk that holds %3.")
                      .arg(needed / (1024 * 1024))
                      .arg(available / (1024 * 1024))
                      .arg(QDir::toNativeSeparators(GetAppData()));
    return false;
}

bool ProfileImporter::copyProfileStructure(const QString& oldPath, 
                                          const QString& newPath)
{
    QDir oldDir(oldPath);
    QDir newDir(newPath);
    
    // 1. Copy journal folders (structure only, empty)
    if (!copyJournalFolders(oldPath, newPath)) {
        return false;
    }

    // 2. Copy graph layout files from profile root (daily.shg, overview.shg, etc.)
    QStringList shgFiles = oldDir.entryList(QStringList() << "*.shg", QDir::Files);
    for (const QString& shgFile : shgFiles) {
        if (!QFile::copy(oldPath + "/" + shgFile, newPath + "/" + shgFile)) {
            qWarning() << "ProfileImporter::copyProfileStructure: Failed to copy" << shgFile;
            // Not fatal - graph layout will revert to defaults
        }
    }

    // 3. Copy machine folders with their Backup subfolder structure
    QStringList entries = oldDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    
    for (const QString& entry : entries) {
        // Skip journal folders (already handled)
        if (entry.startsWith("Journal_")) continue;
        
        // Skip generated files/folders
        if (entry == "Summaries" || entry == "Events") continue;
        
        // This is a machine folder - create it and its Backup subfolder
        QString oldMachinePath = oldPath + "/" + entry;
        QString newMachinePath = newPath + "/" + entry;
        
        // Create machine folder
        if (!QDir().mkpath(newMachinePath)) {
            m_lastError = tr("Failed to create machine folder: %1").arg(newMachinePath);
            return false;
        }
        
        // Copy Backup subfolder recursively if it exists in source
        QString oldBackupPath = oldMachinePath + "/Backup";
        if (QDir(oldBackupPath).exists()) {
            QString newBackupPath = newMachinePath + "/Backup";
            reportProgress(10, 100, tr("Scanning backup files..."));
            m_copyFilesTotal = countFilesRecursively(oldBackupPath);
            m_copyFilesDone = 0;
            m_copyTimer.start();
            if (!copyDirectoryRecursively(oldBackupPath, newBackupPath)) {
                qWarning() << "Failed to copy Backup folder recursively:" << oldBackupPath;
                // Don't fail - Backup is optional
            }
        }
    }
    
    return true;
}

int ProfileImporter::countFilesRecursively(const QString& path)
{
    int count = 0;
    QDir dir(path);
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& info : entries) {
        if (m_cancelled) break;
        if (info.isDir())
            count += countFilesRecursively(info.filePath());
        else
            count++;
    }
    return count;
}

bool ProfileImporter::copyDirectoryRecursively(const QString& sourcePath, const QString& destPath)
{
    QDir sourceDir(sourcePath);
    if (!sourceDir.exists()) {
        return false;
    }
    
    QDir destDir(destPath);
    if (!destDir.exists()) {
        if (!QDir().mkpath(destPath)) {
            return false;
        }
    }
    
    // Copy all files in this directory
    QStringList files = sourceDir.entryList(QDir::Files);
    for (const QString& fileName : files) {
        if (m_cancelled) return false;

        QString srcFilePath = sourcePath + "/" + fileName;
        QString dstFilePath = destPath + "/" + fileName;

        if (!QFile::copy(srcFilePath, dstFilePath)) {
            qWarning() << "Failed to copy file:" << srcFilePath << "to" << dstFilePath;
        }
        m_copyFilesDone++;
        if (m_copyTimer.elapsed() >= 500) {
            int pct = (m_copyFilesTotal > 0)
                ? 10 + m_copyFilesDone * 10 / m_copyFilesTotal
                : 10;
            reportProgress(pct, 100,
                tr("Copying backup files: %1 / %2")
                    .arg(m_copyFilesDone)
                    .arg(m_copyFilesTotal));
            m_copyTimer.restart();
        }
    }

    // Recursively copy subdirectories
    QStringList subdirs = sourceDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& subdir : subdirs) {
        if (m_cancelled) return false;

        QString srcSubdirPath = sourcePath + "/" + subdir;
        QString dstSubdirPath = destPath + "/" + subdir;

        if (!copyDirectoryRecursively(srcSubdirPath, dstSubdirPath)) {
            qWarning() << "Failed to copy subdirectory:" << srcSubdirPath;
        }
    }
    
    return true;
}

bool ProfileImporter::copyJournalFolders(const QString& oldPath, 
                                        const QString& newPath)
{
    QDir oldDir(oldPath);
    QStringList entries = oldDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    
    for (const QString& entry : entries) {
        if (entry.startsWith("Journal_")) {
            // Create empty journal folder structure (files will be read from source and migrated to database)
            QString newJournalPath = newPath + "/" + entry;
            QDir().mkpath(newJournalPath);
            

        }
    }
    
    return true;
}

bool ProfileImporter::migrateMetadata(Profile* profile, const QString& oldPath)
{
    // machines.xml was already copied to profile folder before Profile creation
    // Now use MigrationManager to migrate it to the database
    MigrationManager migrator;
    
    // Use the Profile* overload which will read machines.xml from profile->path()
    if (!migrator.migrateProfile(profile)) {
        m_lastError = migrator.lastError();
        return false;
    }
    
    // Migration successful - remove machines.xml since all data is now in database
    QString machinesXml = profile->Get("{DataFolder}") + "/machines.xml";
    QFile::remove(machinesXml);
    
    // Reload machines from database now that they're migrated
    if (!profile->OpenMachines()) {
        m_lastError = tr("Failed to load machines from database");
        return false;
    }
    
    // Migrate journal data from source directory (read directly, don't copy files)
    if (!migrateJournalFromSource(profile, oldPath)) {
        qWarning() << "ProfileImporter::migrateMetadata() - Journal migration failed, but continuing";
        // Don't fail the import - journal is not critical
    }
    
    return true;
}

QString ProfileImporter::findJournalFolder(Machine* journal, const QString& sourcePath)
{
    const QStringList folders = QDir(sourcePath).entryList(QStringList("Journal_*"),
                                                           QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (folders.isEmpty())
        return QString();

    QString found;
    for (const QString& folder : folders) {
        if (matchMachineFolder({ journal }, folder)) {
            found = folder;
            break;
        }
    }
    if (found.isEmpty()) {
        found = folders.first();
        qWarning() << "ProfileImporter: no journal folder is named after the journal device; reading" << found;
    }
    if (folders.size() > 1) {
        qWarning() << "ProfileImporter:" << folders.size() << "journal folders; reading only" << found;
    }
    return found;
}

bool ProfileImporter::migrateJournalFromSource(Profile* profile, const QString& sourcePath)
{
    
    // Get journal machine
    Machine* journalMachine = profile->GetMachine(MT_JOURNAL);
    if (!journalMachine) {
        qDebug() << "ProfileImporter::migrateJournalFromSource() - No journal machine";
        return true;  // Not an error - profile may not have journal
    }
    
    // Verify machine is in database
    qint64 machineDbId = journalMachine->getDatabaseId();
    if (machineDbId == 0) {
        qWarning() << "ProfileImporter::migrateJournalFromSource() - Journal machine not in database";
        return false;
    }
    
    
    // Find journal folder in source directory
    const QString journalFolderName = findJournalFolder(journalMachine, sourcePath);
    if (journalFolderName.isEmpty()) {
        qDebug() << "ProfileImporter::migrateJournalFromSource() - No journal folder in source";
        return true;  // Not an error - no journal to migrate
    }
    
    // Read journal .000 files from SOURCE directory
    QString sourceSummariesPath = sourcePath + "/" + journalFolderName + "/Summaries";
    QDir dir(sourceSummariesPath);
    
    if (!dir.exists()) {
        qDebug() << "ProfileImporter::migrateJournalFromSource() - No summaries directory in source";
        return true;  // Not an error
    }
    
    QStringList filters;
    filters << "*.000";
    dir.setNameFilters(filters);
    QStringList files = dir.entryList(QDir::Files);
    
    if (files.isEmpty()) {
        return true;  // Not an error
    }

    // Read the source user's height to backfill Journal_BMI during migration.
    // Height is not yet copied into `profile` at this stage of the import, so
    // open the source profile briefly just to read it.
    double userHeightCm = 0.0;
    {
        Profile* srcProfile = new Profile(sourcePath, true);
        if (srcProfile && srcProfile->isOpen()) {
            userHeightCm = srcProfile->user->height();
        }
        delete srcProfile;
    }


    // Migrate each file
    int migratedCount = 0;
    int errorCount = 0;

    for (const QString& filename : files) {
        // Parse date from filename
        QString baseName = filename.section(".", 0, -2);  // Remove .000 extension
        bool ok;
        SessionID sessionId = baseName.toLongLong(&ok, 16);
        
        if (!ok) {
            qWarning() << "ProfileImporter::migrateJournalFromSource() - Invalid filename format:" << filename;
            errorCount++;
            continue;
        }
        
        QDateTime dateTime = QDateTime::fromSecsSinceEpoch(sessionId);
        QDate date = dateTime.date();
        if (!date.isValid()) {
            qWarning() << "ProfileImporter::migrateJournalFromSource() - Invalid date for session:" << sessionId;
            errorCount++;
            continue;
        }
        
        // Load the .000 file from SOURCE directory
        QString fullPath = sourceSummariesPath + "/" + filename;
        
        // Create session object
        Session* sess = new Session(journalMachine, sessionId);
        
        // Load the session data from the file (this populates settings, first, last, etc.)
        if (!sess->LoadSummaryFromFile(fullPath)) {
            qWarning() << "ProfileImporter::migrateJournalFromSource() - Failed to load file" << fullPath;
            delete sess;
            errorCount++;
            continue;
        }

        // Validate Journal_Notes: discard if present but wrong type or empty.
        if (sess->settings.contains(Journal_Notes)) {
            QVariant noteVar = sess->settings[Journal_Notes];
            if (noteVar.typeId() != QMetaType::QString || noteVar.toString().isEmpty()) {
                qWarning() << "migrateJournalFromSource: Journal_Notes for session" << sessionId
                           << "has unexpected type or empty value — discarding";
                sess->settings.remove(Journal_Notes);
            }
        }

        // Backfill Journal_BMI: OSCAR 1.7.1 stored weight but never stored BMI.
        // Inject it now so the Overview BMI graph is populated after import.
        if (userHeightCm > 0.0 && sess->settings.contains(Journal_Weight)) {
            double kg = sess->settings[Journal_Weight].toDouble();
            if (kg > 0.0) {
                double h = userHeightCm / 100.0;
                sess->settings[Journal_BMI] = kg / (h * h);
            }
        }

        // Normalise Journal_ZombieMeter (Feelings) to a clean 0–100 range.
        // OSCAR 1.x used two encodings in the same field:
        //   Old encoding: 0–10, where 5 was a sentinel meaning "not set".
        //   New encoding: user_value + 20 (stored 20–120 for 0–100), with 0 meaning "not set".
        // Convert both to a 0–100 range (0 = not set) so the database holds clean values.
        if (sess->settings.contains(Journal_ZombieMeter)) {
            int feelings = sess->settings[Journal_ZombieMeter].toInt();
            int converted;
            if (feelings >= 20) {
                converted = feelings - 20;      // new encoding: strip the +20 offset
            } else if (feelings == 5) {
                converted = 0;                  // old "not set" sentinel
            } else {
                converted = feelings * 10;      // old 1–10 scale → 0–100
            }
            if (converted == 0) {
                sess->settings.remove(Journal_ZombieMeter);   // 0 = not set; omit the key
            } else {
                sess->settings[Journal_ZombieMeter] = converted;
            }
        }

        // IMPORTANT: Store session to database with the machine's database ID
        // The session must be associated with the correct machine_id for foreign keys to work
        if (!sess->StoreToDatabase()) {
            qWarning() << "ProfileImporter::migrateJournalFromSource() - Failed to store to database for" << date.toString();
            delete sess;
            errorCount++;
            continue;
        }
        
        migratedCount++;
        
        delete sess;
    }
    
//    qDebug() << "ProfileImporter::migrateJournalFromSource() - Migration complete:"
//             << migratedCount << "sessions migrated,"
    
    return (errorCount == 0);
}

bool ProfileImporter::loadSessionsFromFiles(Profile* profile,
                                           const QString& oldPath)
{
    // NOTE: p_profile is already set by caller (importProfile)
    // We don't set or restore it here

    DatabaseManager& dbMgr = DatabaseManager::instance();

    // Scan for machine folders in old profile
    const QStringList entries = QDir(oldPath).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    if (std::none_of(entries.cbegin(), entries.cend(), isMachineFolderName)) {
        m_lastError = tr("No machine folders found in source profile");
        return false;
    }

    const FolderPlan plan = planMachineFolders(profile->m_machlist, oldPath);
    m_unmatchedFolders = plan.unmatched;
    if (!plan.unmatched.isEmpty()) {
        qWarning() << "ProfileImporter: No machine for folder(s)" << plan.unmatched
                   << "- available machines:" << profile->m_machlist.size();
        for (Machine* m : profile->m_machlist) {
            qWarning() << "  - Machine hexid:" << m->hexid() << "serial:" << m->serial()
                       << "loader:" << m->loaderName() << "type:" << m->type();
        }
        if (plan.matched.isEmpty()) {
            m_lastError = tr("Could not match machine folder(s) to imported profile: %1")
                              .arg(plan.unmatched.join(", "));
            return false;
        }
    }

    const int machineCount = plan.matched.size();
    int currentMachine = 0;
    for (const auto& [folder, machine] : plan.matched) {
        currentMachine++;
        reportProgress(40 + (currentMachine * 45 / machineCount), 100,
            tr("Loading machine %1 of %2...").arg(currentMachine).arg(machineCount));

        // Each machine gets its own transaction so the commit covers only one machine's
        // session data, keeping individual commits small and the UI responsive.
        if (!dbMgr.transaction()) {
            m_lastError = tr("Failed to start transaction for machine: %1").arg(folder);
            return false;
        }
        if (!loadMachineSessions(machine, oldPath + "/" + folder)) {
            dbMgr.rollback();
            return false;
        }
        int saveProgress = 40 + (m_loadedSessions * 45 / qMax(1, m_totalSessions));
        reportProgress(saveProgress, 100,
            tr("Saving sessions for machine %1 of %2...").arg(currentMachine).arg(machineCount));
        if (!dbMgr.commit()) {
            m_lastError = tr("Failed to commit sessions for machine: %1").arg(folder);
            return false;
        }
    }

    return true;
}

QHash<quint32, bool> ProfileImporter::readSummariesEnabledMap(const QString& machinePath)
{
    QHash<quint32, bool> enabledMap;

    // Sessions.info is the authoritative source: 1.7.1 writes it on every Machine
    // destructor call (OSCAR exit), so it always reflects the latest enabled state.
    // Summaries.xml is only written during SD card imports and can be stale.
    static const quint32 OSCAR_MAGIC       = 0xC73216AB;
    static const quint16 FILETYPE_SESSENABLED = 5;

    QString sessInfoPath = machinePath + "/Sessions.info";
    QFile sessFile(sessInfoPath);
    if (sessFile.open(QIODevice::ReadOnly)) {
        QDataStream in(&sessFile);
        in.setByteOrder(QDataStream::LittleEndian);
        in.setVersion(QDataStream::Qt_5_0);

        quint32 magic;  in >> magic;
        quint16 ftype;  in >> ftype;
        quint16 ver;    in >> ver;

        if (magic == OSCAR_MAGIC && ftype == FILETYPE_SESSENABLED) {
            if (ver == 1) {
                // Legacy: skip a QHash<ChannelID,bool> that used to be here
                QHash<quint32, bool> crap;
                in >> crap;
            }
            int size;
            in >> size;
            for (int i = 0; i < size && !in.atEnd(); ++i) {
                quint32 sid;
                quint8  b;
                in >> sid >> b;
                enabledMap[sid] = (b & 0x1) != 0;
            }
            sessFile.close();
            return enabledMap;
        }
        sessFile.close();
        qWarning() << "ProfileImporter::readSummariesEnabledMap: Sessions.info has unexpected"
                   << "magic/filetype in" << sessInfoPath;
    }

    // Fallback: Summaries.xml (uncompressed — 1.7.1 SaveSummaryCache writes this)
    // or Summaries.xml.gz (compressed — written by older OSCAR builds).
    // These may be stale relative to Sessions.info, but are better than nothing
    // when Sessions.info is absent (very old profiles).
    QByteArray xmlData;
    QString xmlPath = machinePath + "/Summaries.xml";
    QString gzPath  = machinePath + "/Summaries.xml.gz";

    if (QFile::exists(xmlPath)) {
        QFile f(xmlPath);
        if (f.open(QIODevice::ReadOnly)) { xmlData = f.readAll(); f.close(); }
    }
    if (xmlData.isEmpty() && QFile::exists(gzPath)) {
        QFile f(gzPath);
        if (f.open(QIODevice::ReadOnly)) { xmlData = gUncompress(f.readAll()); f.close(); }
    }
    if (xmlData.isEmpty()) {
        return enabledMap;
    }

    QDomDocument doc;
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    QString errorMsg;
    int errorLine = 0;
    if (!doc.setContent(xmlData, false, &errorMsg, &errorLine)) {
        qWarning() << "ProfileImporter::readSummariesEnabledMap: XML parse error in"
                   << xmlPath << "line" << errorLine << ":" << errorMsg;
        return enabledMap;
    }
#else
    auto result = doc.setContent(xmlData);
    if (!result) {
        qWarning() << "ProfileImporter::readSummariesEnabledMap: XML parse error in"
                   << xmlPath << "line" << result.errorLine << ":" << result.errorMessage;
        return enabledMap;
    }
#endif

    QDomElement root = doc.documentElement();
    if (root.tagName().compare("sessions", Qt::CaseInsensitive) != 0) {
        return enabledMap;
    }

    QDomNodeList sessionNodes = root.childNodes();
    for (int i = 0; i < sessionNodes.size(); ++i) {
        QDomElement e = sessionNodes.at(i).toElement();
        if (e.isNull()) continue;
        bool ok;
        quint32 id = e.attribute("id", "0").toUInt(&ok);
        if (!ok) continue;
        enabledMap[id] = e.attribute("enabled", "1").toInt() != 0;
    }

    return enabledMap;
}

bool ProfileImporter::loadMachineSessions(Machine* machine,
                                         const QString& oldMachinePath)
{
    // Scan for .000 files in Summaries subdirectory
    QString summariesPath = oldMachinePath + "/Summaries";
    QDir summariesDir(summariesPath);
    
    if (!summariesDir.exists()) {
        qDebug() << "ProfileImporter::loadMachineSessions: No Summaries folder for" << oldMachinePath;
        return true;  // Not an error - machine may have no sessions
    }
    
    QStringList filters;
    filters << "*.000";
    QFileInfoList files = summariesDir.entryInfoList(filters, QDir::Files);
    
    if (files.isEmpty()) {
        qDebug() << "ProfileImporter::loadMachineSessions: No session files found in" << summariesPath;
        return true;  // Not an error
    }
    
    m_totalSessions += files.size();

    // Read Summaries.xml(.gz) to recover each session's enabled/disabled state.
    // OSCAR 1.7.1 stores this in the XML index, not in the .000 binary files.
    QHash<quint32, bool> enabledMap = readSummariesEnabledMap(oldMachinePath);

    int sessionFailures = 0;
    int eventFailures = 0;

    for (const QFileInfo& fileInfo : files) {
        if (m_cancelled) {
            m_lastError = tr("Import cancelled by user");
            return false;
        }

        // Parse session ID from filename (hex)
        QString baseName = fileInfo.baseName();
        bool ok;
        SessionID sessionId = baseName.toLongLong(&ok, 16);

        if (!ok) {
            qWarning() << "ProfileImporter::loadMachineSessions: Invalid session filename:" << fileInfo.fileName();
            continue;
        }

        // Create session
        Session* session = new Session(machine, sessionId);

        // Load summary from .000 file (always sets enabled=true; corrected below)
        if (!session->LoadSummaryFromFile(fileInfo.absoluteFilePath())) {
            qWarning() << "ProfileImporter::loadMachineSessions: Failed to load summary:" << fileInfo.fileName();
            delete session;
            continue;
        }

        // Restore enabled/disabled state from Summaries.xml.  The session ID stored
        // in the XML is a quint32 (truncated from quint64), matching how 1.7.1 writes
        // it: el.setAttribute("id", (quint32)sess->session()).
        quint32 xmlId = static_cast<quint32>(sessionId);
        if (enabledMap.contains(xmlId) && !enabledMap[xmlId]) {
            session->setEnabled(false);
        }

        // Load events from .001 file (if exists)
        QString eventsPath = oldMachinePath + "/Events/" + baseName + ".001";
        if (QFile::exists(eventsPath)) {
            if (!session->LoadEventsFromFile(eventsPath)) {
                qWarning() << "ProfileImporter::loadMachineSessions: Failed to load events:" << eventsPath;
                // Continue anyway - summary data is still valid
            }
        }

        // Save session metadata to database
        if (!session->StoreToDatabase()) {
            qWarning() << "ProfileImporter::loadMachineSessions: Failed to store session to database:" << fileInfo.fileName();
            delete session;
            sessionFailures++;
            continue;
        }

        // Store events if they were loaded
        if (session->eventlist.size() > 0) {
            if (!session->StoreEventsToDatabase()) {
                QString dbErr = DatabaseManager::instance().lastError().text();
                qWarning() << "ProfileImporter::loadMachineSessions: Failed to store events for session:"
                           << fileInfo.fileName()
                           << (dbErr.isEmpty() ? QString() : QString("(SQL: %1)").arg(dbErr));
                if (m_lastEventFailFile.isEmpty()) {
                    m_lastEventFailFile = fileInfo.fileName();
                    m_lastEventFailDbError = dbErr;
                }
                eventFailures++;
            }
        }
        
        // Add to machine
        machine->AddSession(session);

        // The events are in the database now. Keeping those of every session in memory would take
        // about as much as the whole profile does on disk; the summaries stay.
        session->TrashEvents();
        
        m_loadedSessions++;
        
        // Update progress every 5 sessions to keep the UI responsive
        if (m_loadedSessions % 5 == 0 || m_loadedSessions == m_totalSessions) {
            int progress = 40 + (m_loadedSessions * 45 / qMax(1, m_totalSessions));
            reportProgress(progress, 100,
                tr("Loaded %1 of %2 sessions...").arg(m_loadedSessions).arg(m_totalSessions));
        }
    }

    if (sessionFailures > 0 || eventFailures > 0) {
        m_lastError = tr("Session persistence failures: %1 session(s) and %2 event set(s) failed to store")
                          .arg(sessionFailures).arg(eventFailures);
        if (!m_lastEventFailFile.isEmpty()) {
            m_lastError += tr(" (first failure: %1").arg(m_lastEventFailFile);
            if (!m_lastEventFailDbError.isEmpty()) {
                m_lastError += tr("; SQL: %1").arg(m_lastEventFailDbError);
            }
            m_lastError += ")";
        }
        return false;
    }

    return true;
}

bool ProfileImporter::calculateSummaries(Profile* profile)
{
    try {
        profile->calculateDailySummaries();
        return true;
    } catch (...) {
        qWarning() << "ProfileImporter::calculateSummaries: Exception while calculating summaries";
        return false;
    }
}

bool ProfileImporter::rollbackImport(const QString& profilePath)
{
    // Before the files are removed: SQLite and the file copies don't say that the disk is full
    const QStorageInfo volume(GetAppData());
    if (!m_cancelled && volume.isValid() && (volume.bytesAvailable() < kDiskFullBytes)) {
        m_lastError = tr("The disk that holds %1 is full.").arg(QDir::toNativeSeparators(GetAppData()))
                      + " " + m_lastError;
    }

    // Delete the partially created profile
    QDir dir(profilePath);
    if (dir.exists()) {
        bool success = dir.removeRecursively();
        if (!success) {
            qWarning() << "Failed to rollback import - could not remove" << profilePath;
        }
        return success;
    }
    return true;
}

Machine* ProfileImporter::matchMachineFolder(const QList<Machine*>& machines, const QString& folderName)
{
    // The name OSCAR 1.7.1 gives the folder (Machine::getDataPath()): the loader name, then
    // the serial number, or the device id in hex when there is no serial number.
    for (Machine* machine : machines) {
        const QString serial = machine->serial();
        const QString expected = machine->loaderName() + "_" + (serial.isEmpty() ? machine->hexid() : serial);
        if (folderName.compare(expected, Qt::CaseInsensitive) == 0) {
            return machine;
        }
    }

    // Folders named some other way. The part after the last underscore is the serial
    // number or the hex id.
    QString key = folderName;
    if (folderName.contains('_')) {
        key = folderName.section('_', -1);
    }

    // A device without a serial number takes no part in the serial tests: an empty serial
    // equals an empty key and is contained in every folder name.
    for (Machine* machine : machines) {
        const QString serial = machine->serial();
        if (!serial.isEmpty() && (serial == key)) {
            return machine;
        }
    }

    // By hex id: the whole name (older formats) or the part after the underscore.
    for (Machine* machine : machines) {
        const QString hexid = machine->hexid();
        if ((hexid == folderName) || (hexid.compare(key, Qt::CaseInsensitive) == 0)) {
            return machine;
        }
    }

    // Partial match
    for (Machine* machine : machines) {
        const QString serial = machine->serial();
        if ((!serial.isEmpty() && folderName.contains(serial)) || folderName.contains(machine->hexid())) {
            return machine;
        }
    }

    return nullptr;
}

ProfileImporter::FolderPlan ProfileImporter::planMachineFolders(const QList<Machine*>& machines, const QString& profilePath)
{
    FolderPlan plan;
    QSet<Machine*> taken;       // devices that have a folder
    QStringList leftOver;       // folders with sessions, not matched by name

    // The journal has no device folder; migrateJournalFromSource() reads its data.
    QList<Machine*> devices;
    for (Machine* machine : machines) {
        if (machine->type() != MT_JOURNAL) {
            devices.append(machine);
        }
    }

    const QStringList entries = QDir(profilePath).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString& entry : entries) {
        if (!isMachineFolderName(entry)) {
            continue;
        }
        const QDir summaries(profilePath + "/" + entry + "/Summaries");
        if (summaries.entryList(QStringList("*.000"), QDir::Files).isEmpty()) {
            qDebug() << "ProfileImporter: No session files in folder" << entry;
            continue;
        }
        if (Machine* machine = matchMachineFolder(devices, entry)) {
            plan.matched.append({ entry, machine });
            taken.insert(machine);
        } else {
            leftOver.append(entry);
        }
    }

    // Process of elimination: the only folder left of a brand goes to the only device of
    // that brand without a folder.
    for (const QString& entry : leftOver) {
        const QString prefix = entry.section('_', 0, -2);
        QList<Machine*> candidates;
        for (Machine* machine : devices) {
            if (!taken.contains(machine) && (machine->loaderName().compare(prefix, Qt::CaseInsensitive) == 0)) {
                candidates.append(machine);
            }
        }
        const auto samePrefix = [&prefix](const QString& other) {
            return other.section('_', 0, -2).compare(prefix, Qt::CaseInsensitive) == 0;
        };
        const auto rivals = std::count_if(leftOver.cbegin(), leftOver.cend(), samePrefix);
        if ((candidates.size() == 1) && (rivals == 1)) {
            qWarning() << "ProfileImporter: Using process of elimination to assign folder" << entry
                       << "to machine serial:" << candidates.first()->serial()
                       << "hexid:" << candidates.first()->hexid();
            plan.matched.append({ entry, candidates.first() });
            taken.insert(candidates.first());
        } else {
            plan.unmatched.append(entry);
        }
    }

    // Last resort: a single folder still left goes to the profile's only CPAP device, if
    // that has no folder of its own.
    if (plan.unmatched.size() == 1) {
        QList<Machine*> cpapMachines;
        for (Machine* machine : devices) {
            if (machine->type() == MT_CPAP) {
                cpapMachines.append(machine);
            }
        }
        if ((cpapMachines.size() == 1) && !taken.contains(cpapMachines.first())) {
            qWarning() << "ProfileImporter: Assigning folder" << plan.unmatched.first()
                       << "to the only CPAP device, serial:" << cpapMachines.first()->serial();
            plan.matched.append({ plan.unmatched.takeFirst(), cpapMachines.first() });
        }
    }

    return plan;
}

void ProfileImporter::reportProgress(int current, int total, const QString& message)
{
    emit progressChanged(current, total, message);

    if (m_progress) {
        m_progress->setMessage(message);
        m_progress->setProgressMax(total);
        m_progress->setProgressValue(current);

        // Process events to keep UI responsive
        QApplication::processEvents();
    }
}

/*!
 * \brief Copy the layoutSettings folder from the OSCAR 1.x data root to OSCAR 2.0.
 *
 * layoutSettings is stored at the data-root level (shared across profiles), not inside
 * any individual profile folder.  Only files not already present in the destination are
 * copied, so existing OSCAR 2.0 layouts are never overwritten.
 */
void ProfileImporter::copyLayoutSettings(const QString& sourceDataPath)
{
    QString sourceLayoutPath = sourceDataPath + "/layoutSettings";
    QString destLayoutPath   = GetAppData() + "/layoutSettings";

    QDir sourceDir(sourceLayoutPath);
    if (!sourceDir.exists()) {
        qDebug() << "ProfileImporter::copyLayoutSettings: No layoutSettings folder in source";
        return;
    }

    QStringList files = sourceDir.entryList(QDir::Files);
    int copied = 0;
    bool destCreated = false;
    for (const QString& fileName : files) {
        QString destFile = destLayoutPath + "/" + fileName;
        if (!QFile::exists(destFile)) {
            if (!destCreated) {
                QDir().mkpath(destLayoutPath);
                destCreated = true;
            }
            if (QFile::copy(sourceLayoutPath + "/" + fileName, destFile)) {
                copied++;
            } else {
                qWarning() << "ProfileImporter::copyLayoutSettings: Failed to copy" << fileName;
            }
        }
    }
    qDebug() << "ProfileImporter::copyLayoutSettings: Copied" << copied << "of"
             << files.size() << "file(s) from" << sourceLayoutPath;
}

/*!
 * \brief Migrate app-level preferences from OSCAR 1.x Preferences.xml.
 *
 * All user-configurable app settings (graph appearance, tab selection, startup behaviour,
 * etc.) live in the global Preferences.xml (backed by p_pref / AppSetting), not in the
 * profile.  Copy every key from the source file, skipping a handful of OSCAR 2.0-specific
 * tracking values that should not be overwritten.
 */
bool ProfileImporter::migrateAppSettings(const QString& sourceDataPath)
{
    QString sourcePrefFile = sourceDataPath + "/Preferences.xml";
    if (!QFile::exists(sourcePrefFile)) {
        qDebug() << "ProfileImporter::migrateAppSettings: No Preferences.xml in source data folder";
        return true;
    }

    Preferences sourcePref("Preferences", sourcePrefFile);
    if (!sourcePref.Open()) {
        qWarning() << "ProfileImporter::migrateAppSettings: Failed to open" << sourcePrefFile;
        return false;
    }

    // Keys that must NOT be overwritten with source values:
    //   VersionString    — keep OSCAR 2.0's own version identifier
    //   Profile          — last-opened profile name may differ in OSCAR 2.0; leave as-is
    //   Skipped*Version  — update-skip tracking is version-specific to this installation
    //   UpdatesLastChecked — let OSCAR 2.0 do its own update check
    static const QSet<QString> skipKeys = {
        STR_PREF_VersionString,
        STR_GEN_Profile,
        STR_GEN_SkippedReleaseVersion,
        STR_GEN_SkippedTestVersion,
        STR_GEN_UpdatesLastChecked,
    };

    int copied = 0;
    for (auto it = sourcePref.begin(); it != sourcePref.end(); ++it) {
        if (!skipKeys.contains(it.key())) {
            p_pref->Set(it.key(), it.value());
            copied++;
        }
    }

    if (copied > 0) {
        if (!p_pref->Save()) {
            qWarning() << "ProfileImporter::migrateAppSettings: Failed to save migrated app settings";
            return false;
        }
        qDebug() << "ProfileImporter::migrateAppSettings: Migrated" << copied
                 << "app settings from" << sourcePrefFile;
        // Refresh AppSetting's in-memory cache so migrated values (e.g. GraphHeight)
        // are visible immediately without requiring a restart.
        delete AppSetting;
        AppSetting = new AppWideSetting(p_pref);
    }
    return true;
}
