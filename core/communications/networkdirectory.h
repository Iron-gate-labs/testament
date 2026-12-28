#pragma once
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

struct NetworkEntry {
    QString name, host, nickname, username, realName, notes;
    int port = 6697;
    bool tls = true;
    QStringList alternates;           // "host:port", same transport security as the primary endpoint
    QStringList alternateNicknames;
};

bool usableEndpoint(const NetworkEntry &entry);
QList<NetworkEntry> readNetworkDirectory(const QByteArray &data);
QByteArray writeNetworkDirectory(const QList<NetworkEntry> &entries);
// Parses "host:port" or "[v6]:port" alternates; invalid items are skipped, at most seven are kept.
QList<QPair<QString,int>> parseAlternateEndpoints(const QStringList &values, int defaultPort);
