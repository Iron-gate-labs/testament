#pragma once
#include <QByteArray>
#include <QString>

// A null result means the requested character set or some input bytes were invalid.
QString decodeMimeCharset(const QByteArray &bytes, const QByteArray &charset);

QByteArray decodeMimeQuotedPrintable(const QByteArray &input);
QString decodeMimeHeader(const QByteArray &value);
