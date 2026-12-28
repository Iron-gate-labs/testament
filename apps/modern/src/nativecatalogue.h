#pragma once
#include <QByteArray>
#include <QString>

struct NativeRelease {
    int version = 0;
    QString edition;
    QByteArray digest;
    qint64 bytes = 0;
    int records = 0;
};

bool nativeSignaturesAvailable();
NativeRelease signedNativeRelease(const QByteArray &envelope, const QByteArray &pinnedKey,
                                  const QString &id, QString &error);
