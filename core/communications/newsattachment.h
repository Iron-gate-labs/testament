#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QList>

struct NewsAttachment {
    QString filename, encoding, integrity;
    QByteArray bytes;
    bool isValid() const { return !filename.isEmpty() && !bytes.isEmpty(); }
};

class NewsAttachmentDecoder {
public:
    static constexpr qint64 maximum=512LL*1024*1024;
    explicit NewsAttachmentDecoder(qint64 limit=maximum,int selection=0,bool mail=false) : decodedLimit(limit), selected(selection), mailMode(mail) {}
    bool line(const QByteArray &input,QByteArray &decoded);
    bool complete() const;
    static quint32 updateCrc(quint32 crc,const QByteArray &data);
    int part=0, parts=0;
    qint64 begin=0, end=0, fileSize=0;
    QString finalCrc;
    QStringList attachments;
    QString filename, encoding, integrity;
    qint64 size=-1;
private:
    enum class State { Headers, Begin, Range, Base64, QuotedPrintable, Skip, YEnc, End };
    State state=State::Headers;
    qint64 decodedLimit, received=0;
    QByteArray headers, pending;
    QList<QByteArray> boundaries;
    int selected=0;
    bool mailMode=false;
    bool mimeRoot=false, qpSoft=false, qpHard=false;
    bool bodyComplete() const;
    quint32 crc=0xffffffff;
    int width=0;
    bool padded=false;
    bool startBody();
};

NewsAttachment decodeNewsAttachment(const QByteArray &article,int selection=0,QStringList *attachments=nullptr,
                                    qint64 limit=1536*1024,bool mail=false);
