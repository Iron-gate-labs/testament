#include "userbackup.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <archive.h>
#include <archive_entry.h>
#include <ctime>

namespace {
bool sensitiveName(const QString &name) {
    const auto lower = name.toLower();
    return lower.contains("password") || lower.contains("secret") || lower.contains("token")
        || lower.endsWith(".pem") || lower.endsWith(".key") || lower.contains("oauth");
}

bool safeRelative(const QString &relative) {
    if (relative.isEmpty() || relative.startsWith('/') || relative.contains('\\')) return false;
    const auto parts = relative.split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    for (const auto &part : parts) if (part == "." || part == "..") return false;
    return true;
}

QByteArray sha256File(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return hash.result().toHex();
}

bool addMemory(archive *writer, const QString &relative, const QByteArray &bytes, QString *error) {
    archive_entry *entry = archive_entry_new();
    archive_entry_set_pathname(entry, relative.toUtf8().constData());
    archive_entry_set_filetype(entry, AE_IFREG);
    archive_entry_set_perm(entry, 0644);
    archive_entry_set_size(entry, bytes.size());
    archive_entry_set_mtime(entry, time(nullptr), 0);
    if (archive_write_header(writer, entry) != ARCHIVE_OK) {
        *error = QString::fromUtf8(archive_error_string(writer));
        archive_entry_free(entry);
        return false;
    }
    if (!bytes.isEmpty() && archive_write_data(writer, bytes.constData(), bytes.size()) < 0) {
        *error = QString::fromUtf8(archive_error_string(writer));
        archive_entry_free(entry);
        return false;
    }
    archive_entry_free(entry);
    return true;
}

bool addFile(archive *writer, const QString &source, const QString &relative, QStringList *files, QString *error) {
    if (!safeRelative(relative) || sensitiveName(QFileInfo(source).fileName())) return true;
    QFile file(source);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = "Could not read " + source;
        return false;
    }
    const auto bytes = file.readAll();
    if (!addMemory(writer, relative, bytes, error)) return false;
    files->append(relative);
    return true;
}

bool addTree(archive *writer, const QString &root, const QString &prefix, QStringList *files, QString *error) {
    if (root.isEmpty() || !QDir(root).exists()) return true;
    QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const auto path = it.next();
        const auto relative = prefix + '/' + QDir(root).relativeFilePath(path);
        if (!addFile(writer, path, relative, files, error)) return false;
    }
    return true;
}

bool copyFile(const QString &source, const QString &destination, QString *error) {
    QDir().mkpath(QFileInfo(destination).absolutePath());
    if (QFile::exists(destination) && !QFile::remove(destination)) {
        *error = "Could not replace " + destination;
        return false;
    }
    if (!QFile::copy(source, destination)) {
        *error = "Could not restore " + destination;
        return false;
    }
    return true;
}
}

UserBackupPlan defaultUserBackupPlan() {
    UserBackupPlan plan;
    plan.settingsFile = QSettings().fileName();
    plan.appDataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return plan;
}

UserBackupResult createUserBackup(const QString &archivePath, const UserBackupPlan &plan) {
    UserBackupResult result;
    result.archive = archivePath;
    QSettings().sync();
    archive *writer = archive_write_new();
    archive_write_set_format_pax_restricted(writer);
    archive_write_add_filter_gzip(writer);
    if (archive_write_open_filename(writer, QFile::encodeName(archivePath).constData()) != ARCHIVE_OK) {
        result.error = QString::fromUtf8(archive_error_string(writer));
        archive_write_free(writer);
        return result;
    }
    QJsonObject manifest{
        {"format", "testament-user-backup-1"},
        {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"credentials", "excluded"},
        {"downloadableContent", "excluded-unless-present-in-app-data"}
    };
    if (!addMemory(writer, "MANIFEST.json", QJsonDocument(manifest).toJson(QJsonDocument::Indented), &result.error)
        || (QFileInfo::exists(plan.settingsFile)
            && !addFile(writer, plan.settingsFile, "settings/Testament.conf", &result.files, &result.error))
        || !addTree(writer, plan.appDataDirectory, "appdata", &result.files, &result.error)
        || (QFileInfo::exists(plan.personalDatabase)
            && !plan.personalDatabase.startsWith(plan.appDataDirectory)
            && !addFile(writer, plan.personalDatabase, "personal/personal.sqlite", &result.files, &result.error))
        || (QFileInfo::exists(plan.connectionsDatabase)
            && !plan.connectionsDatabase.startsWith(plan.appDataDirectory)
            && !addFile(writer, plan.connectionsDatabase, "personal/connections.sqlite", &result.files, &result.error))) {
        archive_write_close(writer);
        archive_write_free(writer);
        QFile::remove(archivePath);
        return result;
    }
    archive_write_close(writer);
    archive_write_free(writer);
    result.sha256 = QString::fromLatin1(sha256File(archivePath));
    result.ok = !result.sha256.isEmpty();
    if (!result.ok) result.error = "Backup archive could not be hashed.";
    return result;
}

UserBackupResult restoreUserBackup(const QString &archivePath, const UserBackupPlan &plan) {
    UserBackupResult result;
    result.archive = archivePath;
    QTemporaryDir staging;
    if (!staging.isValid()) {
        result.error = "Could not create a restore staging directory.";
        return result;
    }
    archive *reader = archive_read_new();
    archive_read_support_filter_gzip(reader);
    archive_read_support_format_tar(reader);
    if (archive_read_open_filename(reader, QFile::encodeName(archivePath).constData(), 10240) != ARCHIVE_OK) {
        result.error = QString::fromUtf8(archive_error_string(reader));
        archive_read_free(reader);
        return result;
    }
    archive_entry *entry = nullptr;
    bool sawManifest = false;
    while (archive_read_next_header(reader, &entry) == ARCHIVE_OK) {
        const auto relative = QString::fromUtf8(archive_entry_pathname(entry));
        if (!safeRelative(relative) || archive_entry_filetype(entry) != AE_IFREG) {
            result.error = "Backup contains an unsafe path.";
            archive_read_free(reader);
            return result;
        }
        const auto destination = staging.filePath(relative);
        QDir().mkpath(QFileInfo(destination).absolutePath());
        QFile out(destination);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            result.error = "Could not stage " + relative;
            archive_read_free(reader);
            return result;
        }
        char buffer[8192];
        la_ssize_t count = 0;
        while ((count = archive_read_data(reader, buffer, sizeof buffer)) > 0) out.write(buffer, count);
        if (count < 0) {
            result.error = "Backup archive is damaged.";
            archive_read_free(reader);
            return result;
        }
        if (relative == "MANIFEST.json") sawManifest = true;
        else result.files.append(relative);
    }
    archive_read_free(reader);
    if (!sawManifest) {
        result.error = "Backup is missing MANIFEST.json.";
        return result;
    }
    QFile manifestFile(staging.filePath("MANIFEST.json"));
    if (!manifestFile.open(QIODevice::ReadOnly)
        || QJsonDocument::fromJson(manifestFile.readAll()).object().value("format").toString() != "testament-user-backup-1") {
        result.error = "Backup manifest is not a Testament user backup.";
        return result;
    }
    const auto stagedSettings = staging.filePath("settings/Testament.conf");
    if (QFileInfo::exists(stagedSettings) && !plan.settingsFile.isEmpty()
        && !copyFile(stagedSettings, plan.settingsFile, &result.error)) return result;
    const QDir stagedData(staging.filePath("appdata"));
    if (stagedData.exists() && !plan.appDataDirectory.isEmpty()) {
        QDirIterator it(stagedData.path(), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const auto source = it.next();
            const auto relative = stagedData.relativeFilePath(source);
            if (!safeRelative(relative) || sensitiveName(QFileInfo(source).fileName())) continue;
            if (!copyFile(source, QDir(plan.appDataDirectory).filePath(relative), &result.error)) return result;
        }
    }
    const auto stagedPersonal = staging.filePath("personal/personal.sqlite");
    if (QFileInfo::exists(stagedPersonal) && !plan.personalDatabase.isEmpty()
        && !copyFile(stagedPersonal, plan.personalDatabase, &result.error)) return result;
    const auto stagedConnections = staging.filePath("personal/connections.sqlite");
    if (QFileInfo::exists(stagedConnections) && !plan.connectionsDatabase.isEmpty()
        && !copyFile(stagedConnections, plan.connectionsDatabase, &result.error)) return result;
    result.ok = true;
    result.sha256 = QString::fromLatin1(sha256File(archivePath));
    return result;
}
