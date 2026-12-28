#include "localmedia.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>

LocalMedia inspectLocalMedia(const QString &path) {
    static const QStringList formats{"mp3", "wav", "flac", "ogg", "opus", "m4a", "aac",
                                      "mp4", "mkv", "webm", "mov", "avi", "ogv", "mpeg", "mpg"};
    if (!QDir::isAbsolutePath(path) || path.contains(QChar::Null)) return {};
    const QFileInfo file(path);
    if (!file.isFile() || !file.isReadable() || !formats.contains(file.suffix().toLower())) return {};
    const auto canonical = file.canonicalFilePath();
    if (canonical.isEmpty() || !formats.contains(QFileInfo(canonical).suffix().toLower())) return {};
    const auto hash = QCryptographicHash::hash(canonical.toUtf8(),QCryptographicHash::Sha256).toHex();
    return {QString::fromLatin1(hash),canonical,QFileInfo(canonical).completeBaseName()};
}

QStringList localPlaybackArguments(const LocalMedia &item) {
    const auto current = inspectLocalMedia(item.path);
    if (current.id.isEmpty() || current.id != item.id) return {};
    return {"-autoexit", "-protocol_whitelist", "file", "-i", current.path};
}
