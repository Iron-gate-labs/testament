#include "newsattachment.h"
#include "mimetext.h"

#include <QHash>
#include <QRegularExpression>
#include <QStringDecoder>

namespace {
bool safeFilename(const QString &name) {
    if (name.isEmpty() || name.startsWith('.') || name!=name.trimmed() || name.toUtf8().size()>100) return false;
    static const QRegularExpression allowed(R"(^[\p{L}\p{N} _().-]+\z)");
    return allowed.match(name).hasMatch();
}

struct MimeField {
    QByteArray type;
    QHash<QByteArray,QByteArray> parameters;
};
bool parseMimeField(const QByteArray &text,MimeField &field) {
    const auto semicolon=text.indexOf(';');
    field.type=(semicolon<0?text:text.first(semicolon)).trimmed().toLower();
    if (semicolon<0) return true;
    auto pos=semicolon;
    while (pos<text.size()) {
        if (text.at(pos++)!=';') return false;
        while (pos<text.size() && (text.at(pos)==' ' || text.at(pos)=='\t')) ++pos;
        const auto eq=text.indexOf('=',pos);
        if (eq<0) return false;
        const auto key=text.mid(pos,eq-pos).trimmed().toLower();
        if (key.isEmpty() || key.contains(';') || field.parameters.contains(key)) return false;
        pos=eq+1;
        while (pos<text.size() && (text.at(pos)==' ' || text.at(pos)=='\t')) ++pos;
        QByteArray value;
        if (pos<text.size() && text.at(pos)=='"') {
            ++pos;
            while (pos<text.size() && text.at(pos)!='"') {
                if (text.at(pos)=='\\' && ++pos==text.size()) return false;
                value+=text.at(pos++);
            }
            if (pos==text.size()) return false;
            ++pos;
            while (pos<text.size() && (text.at(pos)==' ' || text.at(pos)=='\t')) ++pos;
        } else {
            const auto next=text.indexOf(';',pos);
            value=(next<0?text.mid(pos):text.mid(pos,next-pos)).trimmed();
            pos=next<0?text.size():next;
        }
        field.parameters.insert(key,value);
    }
    return true;
}
int hexDigit(char ch) {
    if (ch>='0' && ch<='9') return ch-'0';
    if (ch>='A' && ch<='F') return ch-'A'+10;
    if (ch>='a' && ch<='f') return ch-'a'+10;
    return -1;
}
bool decodePercent(const QByteArray &encoded, QByteArray &bytes) {
    for (qsizetype i = 0; i < encoded.size(); ++i) {
        if (encoded.at(i) != '%') bytes += encoded.at(i);
        else {
            if (i + 2 >= encoded.size()) return false;
            const auto hi = hexDigit(encoded.at(i + 1)), lo = hexDigit(encoded.at(i + 2));
            if (hi < 0 || lo < 0) return false;
            bytes += char(hi * 16 + lo);
            i += 2;
        }
    }
    return true;
}

QString mimeFilename(const MimeField &disposition, bool mail) {
    const auto &fields = disposition.parameters;
    QByteArray bytes, charset;
    const auto extended = [&charset, &bytes](const QByteArray &part) {
        const auto first = part.indexOf(char(39)), second = part.indexOf(char(39), first + 1);
        if (first <= 0 || second < 0) return false;
        charset = part.left(first);
        return decodePercent(part.mid(second + 1), bytes);
    };
    if (fields.contains("filename*")) {
        if (!extended(fields.value("filename*"))) return {};
    } else if (fields.contains("filename*0") || fields.contains("filename*0*")) {
        int seen = 0;
        for (int index = 0; index < 16; ++index) {
            const auto key = "filename*" + QByteArray::number(index);
            const bool encoded = fields.contains(key + '*');
            if (fields.contains(key) && encoded) return {};
            if (!encoded && !fields.contains(key)) break;
            ++seen;
            auto value = fields.value(encoded ? key + '*' : key);
            if (!encoded) bytes += value;
            else if (!index) {
                if (!extended(value)) return {};
            } else if (charset.isEmpty() || !decodePercent(value, bytes)) return {};
            if (bytes.size() > 400) return {};
        }
        int segments = 0;
        for (auto it = fields.cbegin(); it != fields.cend(); ++it)
            if (it.key().startsWith("filename*")) ++segments;
        if (segments != seen) return {};
    } else {
        bytes = fields.value("filename");
        if (mail && bytes.startsWith("=?"))
            return decodeMimeHeader(bytes).normalized(QString::NormalizationForm_C);
    }
    return decodeMimeCharset(bytes, charset).normalized(QString::NormalizationForm_C);
}

QHash<QByteArray,QByteArray> yFields(const QByteArray &line,bool filename=false) {
    QHash<QByteArray,QByteArray> fields;
    auto remaining=line;
    while (!remaining.isEmpty()) {
        const auto eq=remaining.indexOf('=');
        if (eq<=0 || eq>12) return {};
        const auto key=remaining.first(eq);
        if (key.contains(' ') || fields.contains(key) || fields.size()>=12) return {};
        remaining.remove(0,eq+1);
        if (filename && key=="name") {
            fields.insert(key,remaining);
            return fields;
        }
        const auto space=remaining.indexOf(' ');
        fields.insert(key,space<0?remaining:remaining.first(space));
        if (space<0) break;
        remaining.remove(0,space+1);
        while (remaining.startsWith(' ')) remaining.remove(0,1);
    }
    return fields;
}
qint64 yNumber(const QHash<QByteArray,QByteArray> &fields,const QByteArray &name,qint64 absent=-1) {
    if (!fields.contains(name)) return absent;
    const auto bytes=fields.value(name);
    if (bytes.isEmpty() || bytes.size()>9) return -1;
    for (auto ch:bytes) if (ch<'0' || ch>'9') return -1;
    return bytes.toLongLong();
}

}

quint32 NewsAttachmentDecoder::updateCrc(quint32 crc,const QByteArray &data) {
    for (const auto byte:data) {
        crc^=static_cast<unsigned char>(byte);
        for (int i=0;i<8;++i) crc=(crc>>1) ^ (crc&1 ? 0xedb88320u : 0u);
    }
    return crc;
}

bool NewsAttachmentDecoder::startBody() {
    QHash<QByteArray,QByteArray> fields;
    QByteArray field;
    for (const auto &line : headers.trimmed().split('\n')) {
        if ((line.startsWith(' ') || line.startsWith('\t')) && !field.isEmpty()) {
            fields[field]+=' '+line.trimmed();
            continue;
        }
        const auto colon=line.indexOf(':');
        if (colon<1) return false;
        field=line.left(colon).toLower();
        if (fields.contains(field) &&
            (field=="content-transfer-encoding" || field=="content-disposition" || field=="content-type")) return false;
        fields[field]=line.mid(colon+1).trimmed();
    }
    headers.clear();
    MimeField type, disposition;
    if (!parseMimeField(fields.value("content-type"),type) ||
        !parseMimeField(fields.value("content-disposition"),disposition)) return false;
    if (type.type.startsWith("multipart/")) {
        if (!mailMode && type.type!="multipart/mixed" && type.type!="multipart/alternative" && type.type!="multipart/related") return false;
        const auto boundary=type.parameters.value("boundary");
        static const QRegularExpression syntax(R"(^[A-Za-z0-9'()+_,./:=? -]{1,70}\z)");
        if (boundaries.size()>=8 || boundaries.contains(boundary) || boundary.endsWith(' ') ||
            !syntax.match(QString::fromLatin1(boundary)).hasMatch()) return false;
        boundaries.append(boundary);
        mimeRoot=true;
        state=State::Skip;
        return true;
    }
    const auto transfer=fields.value("content-transfer-encoding").toLower();
    auto named = disposition;
    if (mailMode && !named.parameters.contains("filename") &&
        !named.parameters.contains("filename*") && !named.parameters.contains("filename*0") &&
        !named.parameters.contains("filename*0*")) {
        for (auto it=type.parameters.cbegin(); it!=type.parameters.cend(); ++it)
            if (it.key()=="name" || it.key().startsWith("name*"))
                named.parameters.insert("filename"+it.key().mid(4),it.value());
    }
    const auto name=mimeFilename(named,mailMode);
    const bool attachment=disposition.type=="attachment" ||
        (mailMode && !name.isEmpty() && (disposition.type=="inline" || disposition.type.isEmpty()));
    if (!boundaries.isEmpty() && !attachment) {
        state=State::Skip;
        return true;
    }
    if (!attachment && transfer!="base64") {
        state=State::Begin;
        return true;
    }
    if (mailMode && (!attachment || !safeFilename(name) ||
        (transfer != "base64" && transfer != "quoted-printable"))) {
        state=State::Skip;
        return true;
    }
    if (!attachment || !safeFilename(name) || attachments.size()>=32) return false;
    attachments.append(name);
    if (attachments.size()-1!=selected) {
        state=State::Skip;
        return true;
    }
    filename=name;
    if (transfer=="base64") {
        encoding="MIME Base64";
        state=State::Base64;
    } else if (transfer=="quoted-printable") {
        encoding="MIME quoted-printable";
        state=State::QuotedPrintable;
    } else return false;
    return true;
}

bool NewsAttachmentDecoder::line(const QByteArray &input,QByteArray &decoded) {
    decoded.clear();
    if (!boundaries.isEmpty() && input.startsWith("--")) {
        auto delimiter=input;
        while (delimiter.endsWith(' ') || delimiter.endsWith('\t')) delimiter.chop(1);
        for (int i=boundaries.size()-1;i>=0;--i) {
            const auto marker="--"+boundaries.at(i);
            if (delimiter!=marker && delimiter!=marker+"--") continue;
            if (i!=boundaries.size()-1 || state==State::Headers ||
                ((state==State::Base64 || state==State::QuotedPrintable) && !bodyComplete())) return false;
            if (delimiter==marker+"--") {
                boundaries.removeLast();
                state=State::Skip;
            } else state=State::Headers;
            return true;
        }
    }
    if (state==State::Skip) return true;
    if (state==State::Headers) {
        if (input.isEmpty()) return startBody();
        if (headers.size()+input.size()+1>32*1024) return false;
        headers+=input+'\n';
        return true;
    }
    if (state==State::Begin) {
        if (!input.startsWith("=ybegin ") || selected!=0) return false;
        const auto fields=yFields(input.mid(8),true);
        filename=QString::fromUtf8(fields.value("name"));
        fileSize=yNumber(fields,"size");
        const auto lineWidth=yNumber(fields,"line");
        const auto number=yNumber(fields,"part",0), total=yNumber(fields,"total",0);
        if (!safeFilename(filename) || fileSize<1 || fileSize>maximum || lineWidth<1 || lineWidth>4096 ||
            number<0 || number>256 || total<0 || total>256 ||
            (!number && fields.contains("part")) || (!total && fields.contains("total")) ||
            (total && (!number || total<2 || number>total))) return false;
        width=int(lineWidth);
        part=int(number);
        parts=int(total);
        if (!part && fileSize>decodedLimit) return false;
        size=part ? -1 : fileSize;
        encoding=part ? "multipart yEnc" : "single-part yEnc";
        state=part ? State::Range : State::YEnc;
        return true;
    }
    if (state==State::Range) {
        if (!input.startsWith("=ypart ")) return false;
        const auto fields=yFields(input.mid(7));
        begin=yNumber(fields,"begin");
        end=yNumber(fields,"end");
        if (begin<1 || begin>end || end>fileSize) return false;
        size=end-begin+1;
        if (size>decodedLimit) return false;
        state=State::YEnc;
        return true;
    }
    if (state==State::End) return input.isEmpty();
    if (state==State::Base64) {
        if (input.isEmpty()) return true;
        if (padded) return false;
        pending+=input;
        const auto length=(pending.size()/4)*4;
        if (!length) return true;
        const auto whole=pending.first(length);
        pending.remove(0,length);
        const auto result=QByteArray::fromBase64Encoding(whole,QByteArray::AbortOnBase64DecodingErrors);
        if (!result || result.decoded.toBase64()!=whole) return false;
        padded=whole.endsWith('=');
        if (padded && !pending.isEmpty()) return false;
        decoded=result.decoded;
        integrity="Canonical Base64 decoded";
    } else if (state==State::QuotedPrintable) {
        if (qpHard) decoded+="\r\n";
        auto line=input;
        while (line.endsWith(' ') || line.endsWith('\t')) line.chop(1);
        qpSoft=line.endsWith('=');
        if (qpSoft) line.chop(1);
        for (qsizetype i=0;i<line.size();++i) {
            const auto ch=line.at(i);
            if (ch=='=') {
                if (i+2>=line.size()) return false;
                const auto hi=hexDigit(line.at(i+1)),lo=hexDigit(line.at(i+2));
                if (hi<0 || lo<0) return false;
                decoded+=char(hi*16+lo);
                i+=2;
            } else if ((ch>=32 && ch<=126) || ch=='\t') decoded+=ch;
            else return false;
        }
        qpHard=!qpSoft;
        integrity="Quoted-printable decoded";
    } else {
        if (input.startsWith("=yend ")) {
            const auto tail=yFields(input.mid(6));
            const auto expected=tail.value(part?"pcrc32":"crc32");
            const auto final=tail.value("crc32");
            const auto partNumber=yNumber(tail,"part",part);
            static const QRegularExpression hex(R"(^[0-9a-fA-F]{8}\z)");
            if (yNumber(tail,"size")!=size || received!=size || partNumber!=part ||
                (part && expected.isEmpty()) || (!part && (tail.contains("pcrc32") || tail.contains("part"))) ||
                (tail.contains("crc32") && !hex.match(QString::fromLatin1(final)).hasMatch()) ||
                (!expected.isEmpty() && (!hex.match(QString::fromLatin1(expected)).hasMatch() ||
                 (crc^0xffffffff)!=expected.toUInt(nullptr,16)))) return false;
            if (part) finalCrc=QString::fromLatin1(final.toLower());
            integrity=expected.isEmpty() ? "Declared size matched" : "Declared size and CRC32 matched";
            state=State::End;
            return true;
        }
        if (input.isEmpty() || input.size()>width+1 || input.startsWith("=ypart ") || input.startsWith("=ybegin ")) return false;
        decoded.reserve(input.size());
        for (qsizetype i=0;i<input.size();++i) {
            auto byte=static_cast<unsigned char>(input.at(i));
            if (byte=='=') {
                if (++i==input.size()) return false;
                byte=static_cast<unsigned char>(static_cast<unsigned char>(input.at(i))-64);
            } else if (!byte || byte=='\r') return false;
            decoded.append(char(static_cast<unsigned char>(byte-42)));
        }
        crc=updateCrc(crc,decoded);
    }
    received+=decoded.size();
    return received<=decodedLimit && (size<0 || received<=size);
}

bool NewsAttachmentDecoder::bodyComplete() const {
    return pending.isEmpty() && !qpSoft;
}

bool NewsAttachmentDecoder::complete() const {
    return received>0 && boundaries.isEmpty() && !filename.isEmpty() &&
        (mimeRoot ? state==State::Skip : (state==State::End ||
         ((state==State::Base64 || state==State::QuotedPrintable) && bodyComplete())));
}

NewsAttachment decodeNewsAttachment(const QByteArray &article,int selection,QStringList *attachments,qint64 limit,bool mail) {
    if (article.size()>2*1024*1024) return {};
    NewsAttachmentDecoder decoder(qBound(qint64(1), limit, qint64(1536*1024)),selection,mail);
    QByteArray bytes, decoded;
    for (auto line : article.split('\n')) {
        if (mail && line.endsWith('\r')) line.chop(1);
        if (!decoder.line(line,decoded)) return {};
        bytes+=decoded;
    }
    if (attachments) *attachments=decoder.attachments;
    if (!decoder.complete() || decoder.part) return {};
    return {decoder.filename,decoder.encoding,decoder.integrity,bytes};
}
