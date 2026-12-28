#include "mailmime.h"
#include "mimetext.h"
#include <QUrl>
#include <algorithm>
#include <QHash>
#include <QRegularExpression>

#include <QTextDocument>

namespace {
using Headers = QHash<QByteArray,QByteArray>;

class TextOnlyDocument : public QTextDocument {
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

bool parseHeaders(const QByteArray &part, Headers &headers, QByteArray &body) {
    const auto split = part.indexOf("\n\n");
    if (part.startsWith('\n')) { body = part.mid(1); return true; }
    if (split <= 0 || split > 64 * 1024) return false;
    QByteArray field;
    for (const auto &line : part.left(split).split('\n')) {
        if ((!field.isEmpty()) && (line.startsWith(' ') || line.startsWith('\t'))) {
            headers[field] += ' ' + line.trimmed();
            continue;
        }
        const auto colon = line.indexOf(':');
        if (colon < 1) return false;
        field = line.left(colon).toLower();
        if (!headers.contains(field)) headers.insert(field, line.mid(colon + 1).trimmed());
    }
    body = part.mid(split + 2);
    return true;
}


QString display(const QByteArray &data, const QByteArray &charset) {
    const auto decoded = decodeMimeCharset(data, charset);
    return decoded.isNull() ? QString::fromUtf8(data) : decoded;
}


QByteArray parameter(const QByteArray &header, const QString &name) {
    const QRegularExpression expression(QStringLiteral(R"mime((?:^|;)\s*%1\s*=\s*(?:"([^"]*)"|([^;\s]+)))mime").arg(name),
                                        QRegularExpression::CaseInsensitiveOption);
    const auto match = expression.match(QString::fromLatin1(header));
    return (match.captured(1).isNull() ? match.captured(2) : match.captured(1)).toLatin1();
}

struct View { QString plain, html; };

void collect(const Headers &headers, QByteArray body, View &view, int depth, int &parts) {
    if (++parts > 80 || depth > 8 ||
        headers.value("content-disposition").toLower().startsWith("attachment")) return;
    const auto content = headers.value("content-type", "text/plain");
    const auto type = content.split(';').first().trimmed().toLower();
    if (type.startsWith("multipart/")) {
        const auto boundary = parameter(content, "boundary");
        if (boundary.isEmpty() || boundary.size() > 70) return;
        const QByteArray marker = "--" + boundary;
        const bool related = type == "multipart/related";
        const auto rootId = parameter(content, "start");
        qsizetype start = -1, offset = 0;
        while (offset < body.size()) {
            const auto newline = body.indexOf('\n', offset);
            const auto end = newline < 0 ? body.size() : newline;
            auto line = body.mid(offset, end - offset);
            while (line.endsWith(' ') || line.endsWith('\t')) line.chop(1);
            if (line == marker || line == marker + "--") {
                if (start >= 0) {
                    Headers inner;
                    QByteArray bytes;
                    if (parseHeaders(body.mid(start, offset - start), inner, bytes) &&
                        (!related || rootId.isEmpty() || inner.value("content-id") == rootId)) {
                        View candidate;
                        collect(inner, bytes, candidate, depth + 1, parts);
                        if (type == "multipart/alternative") {
                            if (!candidate.plain.isEmpty()) view.plain = candidate.plain;
                            if (!candidate.html.isEmpty()) view.html = candidate.html;
                        } else if (!candidate.plain.isEmpty() || !candidate.html.isEmpty()) {
                            view = std::move(candidate);
                            return;
                        }
                        if (related) return;
                    }
                    if (related && rootId.isEmpty()) return;
                }
                if (line.endsWith("--") && line == marker + "--") break;
                start = end + 1;
            }
            offset = end + 1;
        }
        return;
    }
    // Some clients label an inline text attachment by filename without setting
    // Content-Disposition to attachment. It is not the message's reading body.
    const auto disposition = headers.value("content-disposition");
    if (!parameter(disposition, "filename(?:\\*\\d+)?\\*?").isEmpty() || !parameter(content, "name(?:\\*\\d+)?\\*?").isEmpty()) return;
    if ((type != "text/plain" && type != "text/html") || body.size() > 1024 * 1024) return;
    const auto encoding = headers.value("content-transfer-encoding", "7bit").toLower();
    if (encoding == "base64") {
        body.replace("\n", "").replace("\t", "").replace(" ", "");
        auto decoded = QByteArray::fromBase64Encoding(body, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded) return;
        body = *decoded;
    } else if (encoding == "quoted-printable") body = decodeMimeQuotedPrintable(body);
    else if (encoding != "7bit" && encoding != "8bit") return;
    const auto text = display(body, parameter(content, "charset"));
    if (type == "text/plain" && view.plain.isEmpty()) view.plain = text;
    if (type == "text/html" && view.html.isEmpty()) view.html = text;
}
}

std::optional<MailText> decodeMailText(const QByteArray &raw) {
    if (raw.size() > 16 * 1024 * 1024 || raw.contains('\0')) return {};
    auto normalized = raw;
    normalized.replace("\r\n", "\n");
    Headers headers;
    QByteArray body;
    if (!parseHeaders(normalized, headers, body) || (!headers.contains("from") && !headers.contains("subject"))) return {};
    View view;
    int parts = 0;
    collect(headers, body, view, 0, parts);
    if (view.plain.isEmpty() && !view.html.isEmpty()) {
        TextOnlyDocument document;
        document.setHtml(view.html);
        view.plain = document.toPlainText();
    }
    return MailText{decodeMimeHeader(headers.value("from")), decodeMimeHeader(headers.value("to")), decodeMimeHeader(headers.value("subject")),
                    view.plain.isEmpty() ? QStringLiteral("No supported text body. The original message is available as EML.") :
                                          view.plain.left(1024 * 1024)};
}

QByteArray encodeMailSubject(const QString &subject) {
    auto printable = subject;
    static const QRegularExpression controls(R"([\x00-\x1f\x7f])");
    printable.remove(controls);
    const auto utf8 = printable.toUtf8();
    static const QRegularExpression rawAscii(R"(^[ -~]{0,68}\z)");
    if (!printable.contains("=?") && rawAscii.match(printable).hasMatch()) return utf8;
    QByteArray encoded, part;
    const auto flush = [&] {
        if (part.isEmpty()) return;
        if (!encoded.isEmpty()) encoded += "\r\n ";
        encoded += "=?UTF-8?B?" + part.toBase64() + "?=";
        part.clear();
    };
    for (const char32_t scalar : printable.toUcs4()) {
        const auto bytes = QString::fromUcs4(&scalar, 1).toUtf8();
        if (part.size() + bytes.size() > 42) flush();
        part += bytes;
    }
    flush();
    return encoded;
}

QByteArray mailAttachmentParameter(const QString &filename) {
    static const QRegularExpression safe(R"(^[\p{L}\p{N} _().-]+\z)");
    if (filename.isEmpty() || filename.startsWith('.') || filename != filename.trimmed() ||
        filename.toUtf8().size() > 100 || !safe.match(filename).hasMatch()) return {};
    const auto latin = filename.toLatin1();
    if (std::all_of(latin.cbegin(), latin.cend(), [](unsigned char ch) { return ch < 128 && ch != '?'; }))
        return "filename=\"" + latin + "\"";
    return "filename*=UTF-8''" + QUrl::toPercentEncoding(filename);
}
