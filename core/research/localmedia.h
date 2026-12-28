#pragma once
#include <QString>
#include <QStringList>

struct LocalMedia {
    QString id, path, title;
};
LocalMedia inspectLocalMedia(const QString &selectedPath);
QStringList localPlaybackArguments(const LocalMedia &item);
