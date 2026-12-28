#pragma once
#include <QByteArray>
#include <QString>
#include <optional>

struct MailText {
    QString sender, recipient, subject, body;
};

std::optional<MailText> decodeMailText(const QByteArray &raw);

QByteArray encodeMailSubject(const QString &subject);
QByteArray mailAttachmentParameter(const QString &filename);
