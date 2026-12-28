#pragma once

#include <QString>
#include <QStringList>

struct UserBackupPlan {
    QString settingsFile;
    QString appDataDirectory;
    QString personalDatabase;
    QString connectionsDatabase;
};

struct UserBackupResult {
    bool ok = false;
    QString error;
    QString archive;
    QString sha256;
    QStringList files;
};

UserBackupPlan defaultUserBackupPlan();
UserBackupResult createUserBackup(const QString &archivePath, const UserBackupPlan &plan);
UserBackupResult restoreUserBackup(const QString &archivePath, const UserBackupPlan &plan);
