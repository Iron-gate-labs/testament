#pragma once
#include <QStringList>
#include <QList>
#include <QByteArray>

struct NzbFile {
    QString subject;
    QStringList groups, ids;
    qint64 advertised=0;
};

QList<NzbFile> parseNzb(const QByteArray &xml,QString &error);
