#pragma once

#include "dccoffer.h"
#include "sftpclient.h"
#include "ftptransfer.h"
#include "nntpclient.h"
#include "newsattachment.h"
#include <QCryptographicHash>
#include <QBuffer>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QList>
#include <QJsonArray>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <memory>
#include <functional>

class QTcpSocket;

struct TransferJob {
    QString id, name, protocol, source, state, digest, expectedDigest, error;
    QDateTime created, started, finished;
    qint64 received = 0, total = -1;
    int attempts = 0;
    bool imported = false;
    QString note;
    qint64 expectedBytes=-1;
};

class TransferQueue : public QObject {
    Q_OBJECT
public:
    explicit TransferQueue(QString directory, QObject *parent = nullptr);
    ~TransferQueue() override;
    static bool validAcquisitionUrl(const QUrl &url);
    static bool validUrl(const QUrl &url);
    static bool mayRememberUrl(const QUrl &url);
    QString addUrl(const QUrl &url, const QString &expectedDigest = {}, bool remember = false, qint64 expectedBytes = -1);
    QString requestXdcc(const QString &bot,const QString &network,int pack,const QString &expectedName);
    bool noteXdccQueue(const QString &bot,const QString &network,const QString &message);
    void cancelXdcc(const QString &bot,const QString &network);
    QString addDcc(const DccOffer &offer, bool fixtureLoopback=false);
    QString addSftp(const QString &path);
    SftpClient &sftpClient() { return sftp; }
    void connectSftp(const QString &host, int port, const QString &user, const QString &knownHosts);
    QString addNewsArticle(const QString &host,int port,const QString &group,const QString &id,const QString &subject,int selection=0);
    QString addNewsMultipart(const QString &host,int port,const QString &group,const QString &subject,const QStringList &ids);
    bool containsNewsPlan(const QString &host,int port,const QStringList &ids) const;
    bool isNewsMultipart(const QString &id) const { return newsPlans.contains(id); }
    bool isNewsStream(const QString &id) const { return newsSources.contains(id); }
    static qint64 stagingReserve() { return 32LL*1024*1024; }
    qint64 stagingFreeBytes() const;
    void setNewsLimits(qint64 decoded,qint64 encoded);
    bool setNewsLogin(const QString &id,QByteArray username,QByteArray password);
    QString addXmppAttachment(const QString &name, const QByteArray &bytes);
    QString addMailAttachment(const QString &name,const QByteArray &bytes);
    QString addNewsAttachment(const QString &name,const QString &source,const QString &integrity,const QByteArray &bytes);
    QString addLocal(const QString &path);
    QList<TransferJob> jobs() const { return entries; }
    QString destination(const QString &id) const;
    QString verifiedPath(const QString &id,const std::function<bool(qint64,qint64)> &progress={}) const;
    QString saveVerifiedCopy(const QString &id, const QString &target,
                             const std::function<bool(qint64,qint64)> &progress = {}) const;
    QString format(const QString &id) const;
    bool start(const QString &id, const QUrl &replacement = {});
    void cancel(const QString &id);
    bool canPause(const QString &id) const;
    bool pause(const QString &id);
    bool discardPartial(const QString &id);
    bool hasPartial(const QString &id) const { return partials.contains(id) || newsHasParts(id); }
    bool remove(const QString &id);
    void markImported(const QString &id);
    bool moveEarlier(const QString &id);
    bool moveLater(const QString &id);
    qint64 transferRate(const QString &id) const;
    QString stagingSummary() const;
    int activeCount() const { return current.isEmpty()?0:1; }
signals:
    void changed();
private:
    QString verifyStaged(const QString &id, QIODevice *copy,
                         const std::function<bool(qint64,qint64)> &progress) const;
    QString addStagedAttachment(const QString &protocol,const QString &name,const QString &source,
                                const QString &integrity,const QByteArray &bytes);
    QString root, current;
    QElapsedTimer liveElapsed;
    qint64 liveStartBytes=0;
    bool acquireQueueLock();
    bool queueLocked() const;
#ifdef Q_OS_LINUX
    QFile queueLock;
#else
    std::unique_ptr<QLockFile> queueLock;
#endif
    QList<TransferJob> entries;
    QHash<QString,QUrl> sources, rememberedSources;
    QStringList scheduled;
    SftpClient sftp;
    QString sftpOrigin, sftpOperation;
    bool sftpOnline = false, sftpConnecting = false;
    QHash<QString,QString> sftpPaths;
    QNetworkAccessManager network;
    QNetworkReply *reply = nullptr;
    QFile input;
    QBuffer newsInput;
    struct NewsSource { QString host, articleId; int port, selection=0; };
    QHash<QString,NewsSource> newsSources;
    QHash<QString,QPair<QByteArray,QByteArray>> newsLogins;
    NntpClient news;
    std::unique_ptr<NewsAttachmentDecoder> newsDecoder;
    QByteArray newsBatch;
    qint64 newsEncoded=0, newsDecodedLimit=NewsAttachmentDecoder::maximum, newsEncodedLimit=1024LL*1024*1024;
    struct NewsPart { QString id, digest; qint64 begin=0,end=0; };
    struct NewsPlan {
        QList<NewsPart> parts;
        QString filename, finalCrc;
        qint64 bytes=0;
    };
    QHash<QString,NewsPlan> newsPlans;
    int partIndex=-1, assemblyIndex=-1;
    qint64 partBytes=0;
    QSet<int> missingNewsParts;
    quint32 assembledCrc=0xffffffff;
    std::unique_ptr<QSaveFile> partFile;
    QCryptographicHash partHash{QCryptographicHash::Sha256};
    QJsonObject serializePlan(const QString &id) const;
    void restorePlan(const QString &id,const QJsonObject &data);
    QString segmentPath(const QString &id,int index) const;
    bool nextNewsSegment();
    bool finishNewsSegment();
    void assembleNews();
    bool newsHasParts(const QString &id) const;
    bool discardNewsParts(const QString &id);
    bool newsRequested=false;
    void receiveNewsLine(const QByteArray &line);
    bool flushNews();
    void finishNews();
    QHash<QString,QByteArray> newsPayloads;
    QTcpSocket *dcc = nullptr;
    QHash<QString,DccOffer> offers;
    struct XdccRequest { QString bot, network, expectedName; int pack; };
    QHash<QString,XdccRequest> xdcc;
    void startDcc(const DccOffer &offer);
    std::unique_ptr<QSaveFile> output;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    std::unique_ptr<FtpTransfer> ftp;
    QTimer timeout, copyTimer, ftpTimer;
    bool headers = false;
    struct Partial {
        qint64 size=0, total=0;
        QByteArray tag, modified;
        QString digest, originalUrl, finalUrl;
    };
    QHash<QString,Partial> partials;
    Partial currentVersion;
    bool resuming=false, rangeRequested=false;
    int redirects = 0;
    qint64 diskBudget = 0;
    QString partialPath(const QString &id) const;
    bool openStaging();
    bool save() const;
    bool prepareRoot();
    TransferJob *job(const QString &id);
    void advance();
    void request(const QUrl &url);
    bool restartHttpStaging();
    void readReply();
    bool write(const QByteArray &data);
    void finish(const QString &state, const QString &error = {});
};
