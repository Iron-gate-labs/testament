#pragma once
#include <QHostAddress>
#include <QString>

struct DccOffer {
    QString name;
    QHostAddress address;
    int port=0;
    qint64 size=0;
    QString sender, network;
};

DccOffer parseDccSend(const QString &body);
bool allowedDccEndpoint(const QHostAddress &address, bool fixtureLoopback=false);
