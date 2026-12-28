#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <atomic>

struct Pop3Mailbox {
    QString host;
    int port = 995;
    bool startTls = false;
    QByteArray user, password;
};

struct Pop3Result {
    QList<QByteArray> messages;
    QString error;
    int oversized = 0;
};

// caFile is used by isolated fixtures. The workspace uses the system trust store.
Pop3Result receivePop3(Pop3Mailbox mailbox, const QByteArray &caFile = {},
                       const std::atomic_bool *cancelled = nullptr);
