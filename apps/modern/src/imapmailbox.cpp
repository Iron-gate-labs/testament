#include "imapmailbox.h"
#include <QList>
#include <QStringDecoder>

namespace {
constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+,";

int digit(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == ',') return 63;
    return -1;
}

bool directlyPrintable(char16_t c) { return c >= 0x20 && c <= 0x7e; }

// Names must not carry controls or invisible formatting characters that could spoof another folder.
bool acceptableCharacter(QChar c) {
    const auto category = c.category();
    return !(category == QChar::Other_Control || category == QChar::Other_Format ||
             category == QChar::Other_NotAssigned || category == QChar::Other_PrivateUse);
}
}

namespace ImapMailbox {
QByteArray encodeUtf7(const QString &name) {
    QByteArray out;
    qsizetype i = 0;
    while (i < name.size()) {
        const char16_t c = name.at(i).unicode();
        if (directlyPrintable(c)) {
            out += c == u'&' ? QByteArray("&-") : QByteArray(1, char(c));
            ++i;
            continue;
        }
        out += '&';
        quint32 bits = 0;
        int count = 0;
        while (i < name.size() && !directlyPrintable(name.at(i).unicode())) {
            const char16_t unit = name.at(i).unicode();
            for (const quint8 byte : {quint8(unit >> 8), quint8(unit & 0xff)}) {
                bits = (bits << 8) | byte;
                count += 8;
                while (count >= 6) {
                    count -= 6;
                    out += alphabet[(bits >> count) & 0x3f];
                }
            }
            ++i;
        }
        if (count) out += alphabet[(bits << (6 - count)) & 0x3f];
        out += '-';
    }
    return out;
}

QString decodeUtf7(const QByteArray &wire, bool *ok) {
    auto fail = [&] { if (ok) *ok = false; return QString{}; };
    QString out;
    qsizetype i = 0;
    bool previousEncoded = false;
    while (i < wire.size()) {
        const char c = wire.at(i);
        if (c < 0x20 || c > 0x7e) return fail();
        if (c != '&') {
            out += QChar(char16_t(c));
            ++i;
            previousEncoded = false;
            continue;
        }
        const auto end = wire.indexOf('-', i + 1);
        if (end < 0) return fail();
        if (end == i + 1) {
            out += QChar(u'&');
            i = end + 1;
            previousEncoded = false;
            continue;
        }
        // Adjacent encoded runs are non-canonical and would give one folder two spellings.
        if (previousEncoded) return fail();
        quint32 bits = 0;
        int count = 0;
        QList<char16_t> units;
        for (qsizetype j = i + 1; j < end; ++j) {
            const int value = digit(wire.at(j));
            if (value < 0) return fail();
            bits = (bits << 6) | quint32(value);
            count += 6;
            if (count >= 16) {
                count -= 16;
                units.append(char16_t((bits >> count) & 0xffff));
            }
        }
        // Leftover bits must be padding zeros shorter than one base64 digit pair.
        if (count >= 6 || (bits & ((1u << count) - 1)) || units.isEmpty()) return fail();
        for (qsizetype k = 0; k < units.size(); ++k) {
            const char16_t unit = units.at(k);
            if (directlyPrintable(unit)) return fail();
            if (QChar::isHighSurrogate(unit)) {
                if (k + 1 >= units.size() || !QChar::isLowSurrogate(units.at(k + 1))) return fail();
                out += QChar(unit);
                out += QChar(units.at(++k));
                continue;
            }
            if (QChar::isLowSurrogate(unit)) return fail();
            out += QChar(unit);
        }
        i = end + 1;
        previousEncoded = true;
    }
    if (ok) *ok = true;
    return out;
}

QString display(const QString &stored) {
    bool valid = false;
    const auto decoded = decodeUtf7(stored.toLatin1(), &valid);
    // Legacy or non-conforming names remain visible exactly as stored.
    return valid && !stored.contains(QChar(0xfffd)) ? decoded : stored;
}

QString fromDisplay(const QString &typed) {
    bool ascii = true;
    for (const auto c : typed) ascii &= c.unicode() >= 0x20 && c.unicode() <= 0x7e;
    if (ascii) {
        bool valid = false;
        const auto decoded = decodeUtf7(typed.toLatin1(), &valid);
        if (valid && decoded != typed && QString::fromLatin1(encodeUtf7(decoded)) == typed &&
            international(typed)) return typed;
    }
    for (const auto c : typed) if (!acceptableCharacter(c)) return {};
    return QString::fromLatin1(encodeUtf7(typed));
}

QByteArray toWire(const QString &stored, bool utf8) {
    if (!utf8) return stored.toLatin1();
    bool valid = false;
    const auto decoded = decodeUtf7(stored.toLatin1(), &valid);
    return valid ? decoded.toUtf8() : stored.toLatin1();
}

QString fromWire(const QByteArray &wire, bool utf8, bool *ok) {
    if (ok) *ok = false;
    if (!utf8) {
        bool valid = false;
        decodeUtf7(wire, &valid);
        if (!valid) return {};
        if (ok) *ok = true;
        return QString::fromLatin1(wire);
    }
    auto decoder = QStringDecoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decoder(wire);
    if (decoder.hasError()) return {};
    for (const auto c : text) if (!acceptableCharacter(c)) return {};
    if (ok) *ok = true;
    return QString::fromLatin1(encodeUtf7(text));
}

bool international(const QString &stored) {
    bool valid = false;
    const auto decoded = decodeUtf7(stored.toLatin1(), &valid);
    if (!valid) return false;
    for (const auto c : decoded) if (c.unicode() > 0x7e) return true;
    return false;
}
}
