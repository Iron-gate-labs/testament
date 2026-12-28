#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

inline QString installedResourceRoot() {
    const QDir bin(QCoreApplication::applicationDirPath());
    // Portable trees keep share/ beside bin/. Native packages install the
    // binary in lib/testament and the resources in share/testament.
    const QString candidates[] = {
        bin.absoluteFilePath("../share/testament"),
        bin.absoluteFilePath("../../share/testament"),
    };
    for (const auto &share : candidates) {
        if (QFileInfo(share + "/release-layout").isFile())
            return QDir::cleanPath(share);
    }
    return QString{};
}

inline QString runtimeResourceRoot() {
    const auto installed = installedResourceRoot();
    return installed.isEmpty() ? QStringLiteral(TESTAMENT_SOURCE_DIR) : installed;
}

inline QString runtimeUserPath(const QString &relativePath) {
    if (installedResourceRoot().isEmpty()) return QDir(runtimeResourceRoot()).filePath(relativePath);
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(relativePath);
}
