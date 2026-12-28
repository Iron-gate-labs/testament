#include "mimetext.h"

#include <QRegularExpression>
#include <QStringDecoder>
#include <iconv.h>

QString decodeMimeCharset(const QByteArray &bytes, const QByteArray &charset) {
    if (bytes.size() > 1024 * 1024) return {};
    const auto name = charset.isEmpty() ? QByteArray("UTF-8") : charset.trimmed();
    static const QRegularExpression syntax(R"(^[A-Za-z0-9._-]{1,40}\z)");
    if (!syntax.match(QString::fromLatin1(name)).hasMatch()) return {};
    QStringDecoder decoder(name.constData());
    if (decoder.isValid()) {
        const QString text = decoder(bytes);
        return decoder.hasError() ? QString{} : text;
    }
    const auto handle = iconv_open("UTF-8", name.constData());
    if (handle == reinterpret_cast<iconv_t>(-1)) return {};
    QByteArray utf8(bytes.size() * 4 + 16, '\0');
    char *input = const_cast<char *>(bytes.constData());
    char *output = utf8.data();
    size_t inputLeft = size_t(bytes.size()), outputLeft = size_t(utf8.size());
    const auto converted = iconv(handle, &input, &inputLeft, &output, &outputLeft);
    iconv_close(handle);
    if (converted == size_t(-1) || inputLeft) return {};
    utf8.resize(utf8.size() - qsizetype(outputLeft));
    return QString::fromUtf8(utf8);
}

QByteArray decodeMimeQuotedPrintable(const QByteArray &input) {
    QByteArray output;
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (qsizetype i = 0; i < input.size(); ++i) {
        if (input.at(i) == '=' && i + 1 < input.size()) {
            if (input.at(i + 1) == '\n') { ++i; continue; }
            if (i + 2 < input.size()) {
                const int hi = digit(input.at(i + 1)), lo = digit(input.at(i + 2));
                if (hi >= 0 && lo >= 0) { output.append(char(hi * 16 + lo)); i += 2; continue; }
            }
        }
        output.append(input.at(i));
    }
    return output;
}

QString decodeMimeHeader(const QByteArray &value) {
    const auto input = QString::fromUtf8(value);
    static const QRegularExpression encoded(R"(=\?([^?\s]{1,40})\?([BbQq])\?([^?]*)\?=)");
    QString output;
    qsizetype end = 0;
    auto matches = encoded.globalMatch(input);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto gap = input.mid(end, match.capturedStart() - end);
        if (!end || !gap.trimmed().isEmpty()) output += gap;
        auto bytes = match.captured(3).toLatin1();
        if (match.captured(2).toLower() == "b") bytes = QByteArray::fromBase64(bytes);
        else bytes = decodeMimeQuotedPrintable(bytes.replace('_', ' '));
        const auto decoded = decodeMimeCharset(bytes,match.captured(1).toLatin1());
        output += decoded.isNull() ? QString::fromUtf8(bytes) : decoded;
        end = match.capturedEnd();
    }
    return output + input.mid(end);
}
