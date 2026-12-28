#include "transferqueue.h"
#include "ircclient.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QUuid>
#include <QTcpSocket>
#include <QtEndian>
#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
constexpr qint64 byteLimit = 512LL*1024*1024;
constexpr int jobLimit = 256;
constexpr int chunk = 128*1024;
const qint64 diskReserve = TransferQueue::stagingReserve();

QString safeName(const QString &raw) {
    QString name=raw.left(100);
    static const QRegularExpression unsafe(R"([^ \p{L}\p{N}._()-])");
    name.replace(unsafe,"_");
    while (name.startsWith('.')) name.remove(0,1);
    return name.trimmed().isEmpty()?QString("resource"):name.trimmed();
}

QString origin(const QUrl &url) {
    QUrl redacted;
    redacted.setScheme(url.scheme());
    redacted.setHost(url.host());
    redacted.setPort(url.port());
    return redacted.toString();
}

QString urlFingerprint(const QUrl &url) {
    return QString::fromLatin1(QCryptographicHash::hash(url.toEncoded(),QCryptographicHash::Sha256).toHex());
}
bool strongTag(const QByteArray &tag) {
    return tag.size()>=2 && tag.size()<=256 && tag.startsWith('"') && tag.endsWith('"') &&
           !tag.contains('\r') && !tag.contains('\n');
}
bool privatePermissions(QFileDevice::Permissions permissions) {
    return !(permissions&(QFileDevice::ReadGroup|QFileDevice::WriteGroup|QFileDevice::ExeGroup|
                          QFileDevice::ReadOther|QFileDevice::WriteOther|QFileDevice::ExeOther));
}
}

bool TransferQueue::validUrl(const QUrl &url) {
    return url.isValid() && (url.scheme()=="https" || url.scheme()=="http") &&
           !url.host().isEmpty() && url.userInfo().isEmpty() && url.toEncoded().size()<=4096;
}

bool TransferQueue::validAcquisitionUrl(const QUrl &url) {
    return validUrl(url) || FtpTransfer::validUrl(url);
}

bool TransferQueue::mayRememberUrl(const QUrl &url) {
    return (url.scheme()=="http" || url.scheme()=="https") && validUrl(url) && !url.hasQuery() && !url.hasFragment();
}

TransferQueue::TransferQueue(QString directory,QObject *parent)
    : QObject(parent),root(QDir::cleanPath(std::move(directory))) {
    connect(&news,&NntpClient::status,this,[this](const QString &message,bool ready) {
        if (!newsDecoder) return;
        if (news.isOffline()) {
            finish(message.contains("missing") ? "Failed" : "Interrupted",message);
        } else if (ready && !newsRequested) {
            newsRequested=true;
            if (newsPlans.contains(current) ? !nextNewsSegment() : !news.streamArticle(newsSources.value(current).articleId))
                finish("Failed","Could not request the specified Usenet article.");
        }
    });
    connect(&news,&NntpClient::streamedLine,this,&TransferQueue::receiveNewsLine);
    connect(&news,&NntpClient::streamComplete,this,&TransferQueue::finishNews);
    connect(&news,&NntpClient::streamMissing,this,[this] {
        if (!newsDecoder) return;
        if (!newsPlans.contains(current)) { finish("Failed","Usenet article is missing on the selected server."); return; }
        missingNewsParts.insert(partIndex);
        if (partFile) {
            partFile->cancelWriting();
            partFile.reset();
        }
        if (!nextNewsSegment()) finish("Failed","Missing Usenet segment; verified segments were retained.");
    });
    connect(&sftp,&SftpClient::status,this,[this](const QString &,bool online) {
        sftpOnline=online;
        if (online) sftpConnecting=false;
    });
    connect(&sftp,&SftpClient::disconnected,this,[this] {
        sftpConnecting=false;
        sftpOnline=false;
        for (auto it=sftpPaths.cbegin();it!=sftpPaths.cend();++it) {
            if (scheduled.removeAll(it.key()))
                if (auto *entry=job(it.key())) entry->state="Interrupted";
        }
        sftpPaths.clear();
        if (queueLocked()) save();
        emit changed();
    });
    connect(&sftp,&SftpClient::opened,this,[this](const QString &id,qint64 size) {
        if (id!=sftpOperation || current.isEmpty()) return;
        if (size<0 || size>diskBudget) { finish("Failed","SFTP size or disk space limit exceeded."); return; }
        auto *entry=job(current);
        entry->total=size;
        entry->state="Transferring";
        timeout.start(15000);
        emit changed();
        sftp.read(id);
    });
    connect(&sftp,&SftpClient::block,this,[this](const QString &id,const QByteArray &bytes) {
        if (id==sftpOperation && !current.isEmpty() && write(bytes)) sftp.read(id);
    });
    connect(&sftp,&SftpClient::finished,this,[this](const QString &id,const QString &error) {
        if (id==sftpOperation && !current.isEmpty()) finish(error.isEmpty()?"Completed":"Failed",error);
    });
    network.setProxy(QNetworkProxy::NoProxy);
    timeout.setSingleShot(true);
    connect(&timeout,&QTimer::timeout,this,[this] { finish("Failed","Transfer timed out."); });
    connect(&copyTimer,&QTimer::timeout,this,[this] {
        if (assemblyIndex>=0) { assembleNews(); return; }
        const auto bytes=newsInput.isOpen() ? newsInput.read(chunk) : input.read(chunk);
        if (bytes.isEmpty()) {
            if (!newsInput.isOpen() && input.error()!=QFileDevice::NoError) finish("Failed","Source read failed.");
            else finish("Completed");
        } else write(bytes);
    });
    connect(&ftpTimer,&QTimer::timeout,this,[this] {
        QByteArray bytes;
        bool complete=false;
        QString error;
        if (!ftp->step(bytes,complete,error)) { finish("Failed",error); return; }
        if (!bytes.isEmpty() && !write(bytes)) return;
        if (complete) finish("Completed");
    });
    if (!prepareRoot() || !acquireQueueLock()) return;
    QFile file(QDir(root).filePath("queue.json"));
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size()>1024*1024) return;
    const auto doc=QJsonDocument::fromJson(file.read(1024*1024+1)).object();
    if (doc.value("version").toInt()!=1) return;
    for (const auto &row:doc.value("jobs").toArray()) {
        if (entries.size()>=jobLimit) break;
        const auto o=row.toObject();
        const auto id=o.value("id").toString();
        if (QUuid(id).isNull() || QUuid(id).toString(QUuid::WithoutBraces)!=id || job(id)) continue;
        const auto txt=[&](const char *key){ return o.value(key).toString(); };
        const auto date=[&](const char *key){ return QDateTime::fromString(txt(key),Qt::ISODate); };
        TransferJob entry{id,safeName(txt("name")),txt("protocol"),txt("source"),txt("state"),
                          txt("digest"),txt("expected"),txt("error"),date("created"),date("started"),date("finished"),
                          txt("received").toLongLong(),txt("total").toLongLong(),o.value("attempts").toInt(),o.value("imported").toBool()};
        if (entry.protocol!="HTTP" && entry.protocol!="HTTPS" && entry.protocol!="Local" && entry.protocol!="DCC" && entry.protocol!="XDCC" && entry.protocol!="SFTP" && entry.protocol!="FTP" && entry.protocol!="FTPS" && entry.protocol!="NNTP" && entry.protocol!="Mail" && entry.protocol!="XMPP") continue;
        if (entry.state=="Connecting" || entry.state=="Transferring" || entry.state=="Awaiting remote offer" || ((entry.protocol=="SFTP" || entry.protocol=="NNTP" || entry.protocol=="Mail" || entry.protocol=="XMPP") && entry.state=="Queued"))
            entry.state="Interrupted";
        const auto saved=o.value("partial").toObject();
        Partial part{saved.value("size").toString().toLongLong(),saved.value("total").toString().toLongLong(),
                     saved.value("tag").toString().toLatin1(),saved.value("modified").toString().toLatin1(),
                     saved.value("digest").toString(),saved.value("originalUrl").toString(),saved.value("finalUrl").toString()};
        if ((entry.protocol=="HTTP" || entry.protocol=="HTTPS") && strongTag(part.tag) &&
            part.size>0 && part.size<=32*1024*1024 && part.total>part.size && part.total<=byteLimit &&
            part.digest.size()==64 && part.originalUrl.size()==64 && part.finalUrl.size()==64)
            partials.insert(id,part);
        entry.note=txt("note").left(128);
        if (o.contains("expectedBytes")) {
            bool exact=false;
            const auto value=txt("expectedBytes").toLongLong(&exact);
            if (exact && value>0 && value<=byteLimit) entry.expectedBytes=value;
        }
        const QUrl url(txt("rememberedUrl"),QUrl::StrictMode);
        if (mayRememberUrl(url) && origin(url)==entry.source && url.scheme().toUpper()==entry.protocol) {
            rememberedSources.insert(id,url);
            sources.insert(id,url);
        }
        const auto source=o.value("nntp").toObject();
        const auto host=source.value("host").toString();
        const auto articleId=source.value("article").toString();
        const auto port=source.value("port").toInt();
        if (entry.protocol=="NNTP" && networkHostValid(host) && port>0 && port<=65535 &&
            NntpClient::validMessageId(articleId)) newsSources.insert(id,{host,articleId,port,qBound(0,source.value("attachment").toInt(),31)});
        if (newsSources.contains(id)) {
            restorePlan(id,o.value("parts").toObject());
            if (o.contains("parts") && !newsPlans.contains(id)) {
                newsSources.remove(id);
                entry.state="Failed";
                entry.error="Invalid saved Usenet segment plan.";
            } else if (txt("state")=="Queued") entry.state="Queued";
        }
        entries.append(entry);
    }
    save();
}

TransferQueue::~TransferQueue() {
    if (reply) disconnect(reply,nullptr,this,nullptr);
    if (dcc) disconnect(dcc,nullptr,this,nullptr);
    if (output) output->cancelWriting();
}

bool TransferQueue::acquireQueueLock() {
#ifdef Q_OS_LINUX
    // Keep a stable inode so the kernel releases ownership even after SIGKILL.
    const auto path=QFile::encodeName(QDir(root).filePath("queue.guard"));
    const int fd=::open(path.constData(),O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    if (fd<0) return false;
    struct stat info {};
    if (::fstat(fd,&info)!=0 || !S_ISREG(info.st_mode) || info.st_uid!=::geteuid() ||
        info.st_nlink!=1 || (info.st_mode&077)!=0 || ::flock(fd,LOCK_EX|LOCK_NB)!=0 ||
        !queueLock.open(fd,QIODevice::ReadWrite,QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return false;
    }
    return true;
#else
    queueLock=std::make_unique<QLockFile>(QDir(root).filePath("queue.lock"));
    queueLock->setStaleLockTime(0);
    return queueLock->tryLock(0);
#endif
}

bool TransferQueue::queueLocked() const {
#ifdef Q_OS_LINUX
    return queueLock.isOpen();
#else
    return queueLock && queueLock->isLocked();
#endif
}

bool TransferQueue::prepareRoot() {
    if (!QDir::isAbsolutePath(root) || QFileInfo(root).isSymLink()) return false;
    if (!QFileInfo::exists(root)) {
        if (!QDir().mkpath(root) || !QFile::setPermissions(root,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner))
            return false;
    }
    const QFileInfo info(root);
    return info.isDir() && !info.isSymLink() && privatePermissions(info.permissions());
}

bool TransferQueue::save() const {
    QJsonArray rows;
    for (const auto &j:entries) {
        QJsonObject row{{"id",j.id},{"name",j.name},{"protocol",j.protocol},{"source",j.source},
            {"state",j.state},{"digest",j.digest},{"expected",j.expectedDigest},{"error",j.error},
            {"created",j.created.toString(Qt::ISODate)},{"started",j.started.toString(Qt::ISODate)},
            {"finished",j.finished.toString(Qt::ISODate)},{"received",QString::number(j.received)},
            {"total",QString::number(j.total)},{"attempts",j.attempts},{"imported",j.imported},{"note",j.note}};
        if (j.expectedBytes>0) row.insert("expectedBytes",QString::number(j.expectedBytes));
        if (newsSources.contains(j.id)) {
            const auto source=newsSources.value(j.id);
            row.insert("nntp",QJsonObject{{"host",source.host},{"article",source.articleId},{"port",source.port},{"attachment",source.selection}});
        }
        if (newsPlans.contains(j.id)) row.insert("parts",serializePlan(j.id));
        if (rememberedSources.contains(j.id))
            row.insert("rememberedUrl",QString::fromLatin1(rememberedSources.value(j.id).toEncoded()));
        if (partials.contains(j.id)) {
            const auto p=partials.value(j.id);
            row.insert("partial",QJsonObject{{"size",QString::number(p.size)},{"total",QString::number(p.total)},
                {"tag",QString::fromLatin1(p.tag)},{"modified",QString::fromLatin1(p.modified)},
                {"digest",p.digest},{"originalUrl",p.originalUrl},{"finalUrl",p.finalUrl}});
        }
        rows.append(row);
    }
    const auto path=QDir(root).filePath("queue.json");
    if (QFileInfo(path).isSymLink()) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    const auto bytes=QJsonDocument(QJsonObject{{"version",1},{"jobs",rows}}).toJson(QJsonDocument::Compact);
    return bytes.size()<=1024*1024 && file.write(bytes)==bytes.size() && file.commit();
}

TransferJob *TransferQueue::job(const QString &id) {
    for (auto &entry:entries) if (entry.id==id) return &entry;
    return nullptr;
}

QString TransferQueue::destination(const QString &id) const {
    for (const auto &entry:entries) if (entry.id==id)
        return QDir(root).filePath(id+'/'+entry.name);
    return {};
}

QString TransferQueue::partialPath(const QString &id) const {
    return QDir(QFileInfo(destination(id)).absolutePath()).filePath(".partial");
}

bool TransferQueue::openStaging() {
    const auto path=partialPath(current);
    if (QFileInfo(path).isSymLink()) return false;
    output=std::make_unique<QSaveFile>(path);
    return output->open(QIODevice::WriteOnly) &&
        output->setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
}

QString TransferQueue::verifiedPath(const QString &id,const std::function<bool(qint64,qint64)> &progress) const {
    return verifyStaged(id, nullptr, progress);
}

QString TransferQueue::saveVerifiedCopy(const QString &id, const QString &target,
                                        const std::function<bool(qint64,qint64)> &progress) const {
    const QFileInfo destination(target);
    if (!destination.isAbsolute() || destination.fileName().isEmpty()) return tr("Choose a destination file.");
    if (destination.exists() || destination.isSymLink()) return tr("That destination already exists. Choose another name.");
    QTemporaryFile staging(destination.absolutePath() + "/.testament-copy-XXXXXX");
    if (!staging.open()) return tr("Could not create the temporary copy in the chosen folder.");
    if (verifyStaged(id, &staging, progress).isEmpty())
        return tr("Copy stopped or the staged file failed its size or checksum check.");
    if (!staging.flush() || !staging.rename(destination.absoluteFilePath()))
        return tr("Could not publish the verified copy. The destination may already exist or be unwritable.");
    staging.setAutoRemove(false);
    return {};
}

QString TransferQueue::verifyStaged(const QString &id, QIODevice *copy,
                                    const std::function<bool(qint64,qint64)> &progress) const {
    const auto path=destination(id);
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile() || info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink() ||
        QFileInfo(root).isSymLink() || info.size()>byteLimit) return {};
    QString expected;
    for (const auto &entry:entries)
        if (entry.id==id && entry.state=="Completed" && entry.received==info.size()) expected=entry.digest;
    if (expected.size()!=64) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size()!=info.size()) return {};
    QCryptographicHash verify(QCryptographicHash::Sha256);
    qint64 read=0, notified=0;
    if (progress && !progress(0,info.size())) return {};
    while (read<info.size()) {
        const auto data=file.read(qMin<qint64>(256*1024,info.size()-read));
        if (data.isEmpty() || (copy && copy->write(data) != data.size())) return {};
        verify.addData(data);
        read+=data.size();
        if (progress && (read-notified>=4*1024*1024 || read==info.size())) {
            if (!progress(read,info.size())) return {};
            notified=read;
        }
    }
    const QFileInfo after(path);
    if (!file.atEnd() || file.size()!=info.size() || after.size()!=info.size() ||
        after.isSymLink() || after.lastModified()!=info.lastModified() ||
        after.fileTime(QFileDevice::FileMetadataChangeTime)!=info.fileTime(QFileDevice::FileMetadataChangeTime) ||
        verify.result().toHex()!=expected.toLatin1()) return {};
    for (const auto &entry:entries)
        if (entry.id==id && entry.state=="Completed" && entry.digest==expected && destination(id)==path) return path;
    return {};
}

QString TransferQueue::format(const QString &id) const {
    const auto path=destination(id);
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile() || info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink())
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes=file.read(192);
    if (bytes.startsWith("SQLite format 3")) return "SQLite • unsupported import";
    if (bytes.startsWith("PK\x03\x04") || bytes.startsWith("7z\xbc\xaf\x27\x1c") ||
        info.suffix().compare("tar",Qt::CaseInsensitive)==0) return "Archive • extraction unavailable";
    if (bytes.startsWith("%PDF-")) return "PDF • Study reference";
    if (info.suffix().compare("tpack",Qt::CaseInsensitive)==0 && bytes.trimmed().startsWith('{'))
        return "Testament text pack";
    if (bytes.startsWith("\x89PNG\r\n\x1a\n") || bytes.startsWith("\xff\xd8\xff")) return "Gallery image";
    if (bytes.startsWith("fLaC") || bytes.startsWith("OggS") || bytes.startsWith("ID3") ||
        bytes.mid(4,4)=="ftyp" || bytes.startsWith("\x1a\x45\xdf\xa3") ||
        (bytes.startsWith("RIFF") && (bytes.mid(8,4)=="WAVE" || bytes.mid(8,4)=="AVI ")))
        return "Media recording";
    if (info.suffix().compare("txt",Qt::CaseInsensitive)==0) return "Text • Study reference";
    return "Unrecognized • review before use";
}

QString TransferQueue::addUrl(const QUrl &url,const QString &expectedDigest,bool remember,qint64 expectedBytes) {
    static const QRegularExpression sha("^[a-f0-9]{64}$");
    if (expectedBytes< -1 || expectedBytes==0 || expectedBytes>byteLimit ||
        !validAcquisitionUrl(url) || (!expectedDigest.isEmpty() && !sha.match(expectedDigest).hasMatch()) ||
        !queueLocked() || !prepareRoot()) return {};
    if (validUrl(url)) {
        for (const auto &entry : entries) {
            if (entry.expectedDigest != expectedDigest || entry.expectedBytes != expectedBytes ||
                sources.value(entry.id) != url) continue;
            if (entry.state == "Queued" || entry.state == "Connecting" || entry.state == "Transferring" ||
                entry.state == "Paused" || entry.state == "Interrupted") return entry.id;
        }
    }
    if (entries.size()>=jobLimit) return {};
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    entries.append({id,safeName(url.fileName()),url.scheme().toUpper(),origin(url),"Queued",{},{expectedDigest},{},
                    QDateTime::currentDateTimeUtc()});
    entries.last().expectedBytes=expectedBytes;
    if (remember && mayRememberUrl(url)) rememberedSources.insert(id,url);
    if (!save()) { entries.removeLast(); rememberedSources.remove(id); return {}; }
    sources.insert(id,url);
    emit changed();
    return id;
}

QString TransferQueue::requestXdcc(const QString &bot,const QString &networkName,int pack,const QString &expectedName) {
    static const QRegularExpression nickname("^[A-Za-z0-9_][A-Za-z0-9_.-]{0,31}$");
    if (!nickname.match(bot).hasMatch() || networkName.isEmpty() || networkName.size()>180 ||
        expectedName.size()>100 || pack<1 || pack>999999 || entries.size()>=jobLimit ||
        !queueLocked()) return {};
    cancelXdcc(bot,networkName);
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    entries.append({id,QString("XDCC pack %1").arg(pack),"XDCC",bot+" • "+networkName,
                    "Awaiting remote offer",{},{},{},QDateTime::currentDateTimeUtc()});
    if (!save()) { entries.removeLast(); return {}; }
    xdcc.insert(id,{bot,networkName,expectedName.trimmed(),pack});
    QTimer::singleShot(30*60*1000,this,[this,id] {
        if (!xdcc.remove(id)) return;
        if (auto *entry=job(id)) {
            entry->state="Failed";
            entry->error="XDCC request expired.";
            entry->finished=QDateTime::currentDateTimeUtc();
            save(); emit changed();
        }
    });
    emit changed();
    return id;
}

bool TransferQueue::noteXdccQueue(const QString &bot,const QString &networkName,const QString &message) {
    static const QRegularExpression syntax(
        R"(^Queued pack #([1-9][0-9]{0,5}) at position ([1-9][0-9]{0,5})\.?$)",
        QRegularExpression::CaseInsensitiveOption);
    if (message.size()>96) return false;
    auto match=syntax.match(message);
    if (!match.hasMatch()) {
        static const QRegularExpression alternate(
            R"(^Pack #([1-9][0-9]{0,5}) queued \(position ([1-9][0-9]{0,5})\)\.?\z)",
            QRegularExpression::CaseInsensitiveOption);
        match=alternate.match(message);
    }
    if (!match.hasMatch()) return false;
    for (auto it=xdcc.cbegin();it!=xdcc.cend();++it) {
        const auto &request=it.value();
        if (request.network!=networkName || request.bot.compare(bot,Qt::CaseInsensitive)!=0 ||
            request.pack!=match.captured(1).toInt()) continue;
        auto *entry=job(it.key());
        if (!entry) return false;
        entry->note="Bot reports queue position "+match.captured(2)+".";
        save();
        emit changed();
        return true;
    }
    return false;
}

void TransferQueue::cancelXdcc(const QString &bot,const QString &networkName) {
    for (const auto &id:xdcc.keys()) {
        const auto request=xdcc.value(id);
        if (request.bot.compare(bot,Qt::CaseInsensitive)==0 && request.network==networkName) cancel(id);
    }
}

QString TransferQueue::addDcc(const DccOffer &offer,bool fixtureLoopback) {
    if (!allowedDccEndpoint(offer.address,fixtureLoopback) || offer.name.isEmpty() ||
        offer.port<1 || offer.port>65535 || offer.size<1 || offer.size>byteLimit ||
        entries.size()>=jobLimit || !queueLocked() || !prepareRoot()) return {};
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString source=offer.address.toString()+":"+QString::number(offer.port);
    if (!offer.sender.isEmpty()) source+=" • "+offer.sender.left(100);
    if (!offer.network.isEmpty()) source+=" • "+offer.network.left(180);
    for (const auto &pending:xdcc.keys()) {
        const auto request=xdcc.value(pending);
        if (request.expectedName.isEmpty() || request.expectedName!=offer.name || request.network!=offer.network ||
            request.bot.compare(offer.sender,Qt::CaseInsensitive)!=0) continue;
        auto *entry=job(pending);
        if (!entry || entry->state!="Awaiting remote offer") continue;
        const auto prior=*entry;
        entry->name=safeName(offer.name);
        entry->source=source;
        entry->protocol="DCC";
        entry->total=offer.size;
        entry->state="Queued";
        if (!save()) { *entry=prior; return {}; }
        xdcc.remove(pending);
        offers.insert(pending,offer);
        emit changed();
        return pending;
    }
    entries.append({id,safeName(offer.name),"DCC",source,
                    "Queued",{},{},{},QDateTime::currentDateTimeUtc()});
    entries.last().total=offer.size;
    if (!save()) { entries.removeLast(); return {}; }
    offers.insert(id,offer);
    emit changed();
    return id;
}

void TransferQueue::connectSftp(const QString &host,int port,const QString &user,const QString &knownHosts) {
    if (sftpOnline || sftpConnecting) return;
    sftpConnecting=true;
    QUrl endpoint;
    endpoint.setScheme("sftp");
    endpoint.setHost(host);
    endpoint.setPort(port);
    sftpOrigin=origin(endpoint);
    sftp.start(host,port,user,knownHosts);
}

QString TransferQueue::addSftp(const QString &path) {
    const auto name=path.section('/',-1);
    if (!sftpOnline || !SftpClient::safePath(path) ||
        !SftpClient::safeLeaf(name) || entries.size()>=jobLimit || !queueLocked() ||
        !prepareRoot()) return {};
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    entries.append({id,safeName(name),"SFTP",sftpOrigin,"Queued",{},{},{},QDateTime::currentDateTimeUtc()});
    if (!save()) { entries.removeLast(); return {}; }
    sftpPaths.insert(id,path);
    emit changed();
    return id;
}

QString TransferQueue::addNewsArticle(const QString &host,int port,const QString &group,const QString &articleId,const QString &subject,int selection) {
    if (selection<0 || selection>=32 || !networkHostValid(host) || port<1 || port>65535 || !NntpClient::validGroup(group) ||
        !NntpClient::validMessageId(articleId) || entries.size()>=jobLimit ||
        !queueLocked() || !prepareRoot()) return {};
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto description=subject.simplified().left(160);
    description.remove(QRegularExpression("[\\p{Cc}\\p{Cf}]"));
    const auto source=QString("%1:%2 • %3 • %4 • %5").arg(host).arg(port).arg(group,articleId,description);
    entries.append({id,"Usenet attachment","NNTP",source,"Queued",{},{},{},QDateTime::currentDateTimeUtc()});
    newsSources.insert(id,{host,articleId,port,selection});
    if (!save()) { entries.removeLast(); newsSources.remove(id); return {}; }
    emit changed();
    return id;
}

qint64 TransferQueue::stagingFreeBytes() const {
    return QStorageInfo(root).bytesAvailable();
}

void TransferQueue::setNewsLimits(qint64 decoded,qint64 encoded) {
    if (!current.isEmpty()) return;
    newsDecodedLimit=qBound<qint64>(1024*1024,decoded,NewsAttachmentDecoder::maximum);
    newsEncodedLimit=qBound<qint64>(1024*1024,encoded,1024LL*1024*1024);
}

bool TransferQueue::setNewsLogin(const QString &id,QByteArray username,QByteArray password) {
    if (!newsSources.contains(id) || id==current || username.size()>512 || password.size()>512 ||
        username.isEmpty()!=password.isEmpty()) return false;
    newsLogins.insert(id,{std::move(username),std::move(password)});
    return true;
}

void TransferQueue::receiveNewsLine(const QByteArray &line) {
    if (!newsDecoder) return;
    // Allow encoded overhead separately from the decoded staging budget.
    newsEncoded+=line.size()+2;
    if (newsEncoded>newsEncodedLimit) { finish("Failed","Encoded Usenet response exceeds its configured limit."); return; }
    QByteArray decoded;
    if (!newsDecoder->line(line,decoded)) {
        finish("Failed","Unsupported or invalid attachment encoding, filename, size or checksum.");
        return;
    }
    if (newsPlans.contains(current)) {
        if (!decoded.isEmpty()) {
            if (newsDecoder->part!=partIndex+1 || (newsDecoder->parts && newsDecoder->parts!=newsPlans.value(current).parts.size()) ||
                partBytes+decoded.size()>diskBudget || partFile->write(decoded)!=decoded.size()) {
                finish("Failed","Usenet segment identity, size or staging write rejected.");
                return;
            }
            partHash.addData(decoded);
            partBytes+=decoded.size();
            if ((partBytes%65536)<decoded.size()) {
                if (QStorageInfo(root).bytesAvailable()<diskReserve) {
                    finish("Failed","Insufficient space for Usenet segment.");
                    return;
                }
                auto *entry=job(current);
                qint64 verified=0;
                for (const auto &part:newsPlans.value(current).parts)
                    if (!part.digest.isEmpty()) verified+=part.end-part.begin+1;
                entry->received=verified+partBytes;
                entry->total=newsDecoder->fileSize;
                entry->state="Transferring";
                emit changed();
            }
        }
        return;
    }
    if (newsDecoder->part) { finish("Failed","Multipart attachments require an explicit segment plan."); return; }
    auto *entry=job(current);
    if (!newsDecoder->filename.isEmpty()) entry->name=newsDecoder->filename;
    entry->total=newsDecoder->size;
    newsBatch+=decoded;
    timeout.start(15000);
    if (newsBatch.size()>=64*1024) flushNews();
}

bool TransferQueue::flushNews() {
    if (newsBatch.isEmpty()) return true;
    QByteArray bytes;
    bytes.swap(newsBatch);
    return write(bytes);
}

void TransferQueue::finishNews() {
    if (!newsDecoder) return;
    if (!newsDecoder->complete()) { finish("Failed","Incomplete Usenet attachment."); return; }
    if (newsPlans.contains(current)) {
        if (!finishNewsSegment()) { finish("Failed","Usenet segment metadata or verified staging rejected."); return; }
        if (!nextNewsSegment()) finish("Failed",missingNewsParts.isEmpty() ? "Could not continue the Usenet segment plan." :
            "Missing Usenet segment; verified segments were retained.");
        return;
    }
    job(current)->note=newsDecoder->encoding+" • "+newsDecoder->integrity;
    const auto id=current;
    if (flushNews() && id==current) finish("Completed");
}

QString TransferQueue::addNewsAttachment(const QString &name,const QString &source,const QString &integrity,const QByteArray &bytes) {
    return addStagedAttachment("NNTP", name, source, integrity, bytes);
}

QString TransferQueue::addXmppAttachment(const QString &name, const QByteArray &bytes) {
    return addStagedAttachment("XMPP", name, "User-accepted XMPP attachment", "Approved XMPP file transfer", bytes);
}

QString TransferQueue::addMailAttachment(const QString &name, const QByteArray &bytes) {
    return addStagedAttachment("Mail", name, "User-accepted mail attachment", "MIME attachment", bytes);
}

QString TransferQueue::addStagedAttachment(const QString &protocol, const QString &name, const QString &source,
                                           const QString &integrity, const QByteArray &bytes) {
    const qsizetype attachmentLimit = protocol == "XMPP" ? 8*1024*1024 : 1536*1024;
    if (!SftpClient::safeLeaf(name) || bytes.isEmpty() || bytes.size()>attachmentLimit ||
        entries.size()>=jobLimit || !queueLocked() || !prepareRoot()) return {};
    qsizetype held=bytes.size();
    for (const auto &item:newsPayloads) held+=item.size();
    if (held>8*1024*1024) return {};
    auto provenance=source.simplified().left(900);
    provenance.remove(QRegularExpression("[\\p{Cc}\\p{Cf}]"));
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    entries.append({id,safeName(name),protocol,provenance,"Queued",{},{},{},QDateTime::currentDateTimeUtc()});
    entries.last().note=integrity.left(100);
    if (!save()) { entries.removeLast(); return {}; }
    newsPayloads.insert(id,bytes);
    emit changed();
    return id;
}

QString TransferQueue::addLocal(const QString &path) {
    const QFileInfo file(path);
    if (!file.isAbsolute() || !file.isFile() || !file.isReadable() || file.isSymLink() ||
        entries.size()>=jobLimit || !queueLocked() || !prepareRoot()) return {};
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    entries.append({id,safeName(file.fileName()),"Local","User-selected file","Queued",{},{},{},QDateTime::currentDateTimeUtc()});
    if (!save()) { entries.removeLast(); return {}; }
    sources.insert(id,QUrl::fromLocalFile(file.absoluteFilePath()));
    emit changed();
    return id;
}

bool TransferQueue::start(const QString &id,const QUrl &replacement) {
    auto *entry=job(id);
    if (!entry || id==current || entry->state=="Completed") return false;
    if (entry->protocol == "Local") {
        const auto source = replacement.isEmpty() ? sources.value(id) : replacement;
        if (!source.isLocalFile() || !source.host().isEmpty()) return false;
        const QFileInfo file(source.toLocalFile());
        if (!file.isAbsolute() || !file.isFile() || !file.isReadable() || file.isSymLink() ||
            safeName(file.fileName()) != entry->name) return false;
        sources.insert(id,source);
    } else if (!replacement.isEmpty()) {
        if (!validAcquisitionUrl(replacement) || origin(replacement)!=entry->source) return false;
        if (rememberedSources.value(id)!=replacement) rememberedSources.remove(id);
        sources.insert(id,replacement);
    }
    if (!sources.contains(id) && !offers.contains(id) && !sftpPaths.contains(id) && !newsPayloads.contains(id) && !newsSources.contains(id)) return false;
    if (!scheduled.contains(id)) scheduled.append(id);
    entry->state="Queued";
    if (current.isEmpty()) advance();
    else { save(); emit changed(); }
    return true;
}

void TransferQueue::markImported(const QString &id) {
    if (auto *entry=job(id); entry && entry->state=="Completed") {
        entry->imported=true;
        save();
        emit changed();
    }
}

bool TransferQueue::moveEarlier(const QString &id) {
    if (id==current) return false;
    const auto priority=scheduled.indexOf(id);
    if (priority>0) scheduled.swapItemsAt(priority,priority-1);
    for (int i=1;i<entries.size();++i) if (entries.at(i).id==id) {
        entries.swapItemsAt(i-1,i);
        save(); emit changed(); return true;
    }
    return priority>0;
}

bool TransferQueue::moveLater(const QString &id) {
    if (id==current) return false;
    const auto priority=scheduled.indexOf(id);
    if (priority>=0 && priority+1<scheduled.size()) scheduled.swapItemsAt(priority,priority+1);
    for (int i=0;i+1<entries.size();++i) if (entries.at(i).id==id) {
        entries.swapItemsAt(i,i+1);
        save();
        emit changed();
        return true;
    }
    return false;
}

qint64 TransferQueue::transferRate(const QString &id) const {
    if (id!=current || !liveElapsed.isValid() || liveElapsed.elapsed()<100 || newsPlans.contains(id)) return 0;
    for (const auto &entry:entries) if (entry.id==id)
        return qMax<qint64>(0,entry.received-liveStartBytes)*1000/liveElapsed.elapsed();
    return 0;
}

QString TransferQueue::stagingSummary() const {
    if (QFileInfo(root).isSymLink() || !QFileInfo(root).isDir()) return "Staging directory is unavailable.";
    qint64 staged=0, partial=0;
    QSet<QString> known;
    for (const auto &entry:entries) {
        known.insert(entry.id);
        const auto path=destination(entry.id);
        const QFileInfo folder(QFileInfo(path).absolutePath());
        if (folder.isSymLink() || !folder.isDir()) continue;
        const QFileInfo final(path);
        if (entry.state=="Completed" && final.isFile() && !final.isSymLink()) staged+=final.size();
        const QDir dir(folder.absoluteFilePath());
        for (const auto &name:dir.entryInfoList({".partial",".segment-*"},QDir::Files|QDir::Hidden|QDir::NoSymLinks))
            partial+=name.size();
    }
    int orphans=0;
    if (!QFileInfo(root).isSymLink())
        for (const auto &folder:QDir(root).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks))
            if (!QUuid(folder.fileName()).isNull() && !known.contains(folder.fileName())) ++orphans;
    return QString("Managed staged files: %1 bytes\nManaged partial files: %2 bytes\n"
                   "Free filesystem space: %3 MiB\nUntracked job directories: %4\n"
                   "Usenet decoded limit: %5 MiB\nFilesystem reserve: 32 MiB")
        .arg(staged).arg(partial).arg(stagingFreeBytes()/(1024*1024)).arg(orphans).arg(newsDecodedLimit/(1024*1024));
}

void TransferQueue::advance() {
    if (!current.isEmpty() || scheduled.isEmpty()) return;
    current=scheduled.takeFirst();
    auto *entry=job(current);
    if (!entry) { current.clear(); return; }
    entry->state="Connecting";
    entry->started=QDateTime::currentDateTimeUtc();
    entry->finished={};
    entry->received=0; entry->total=-1;
    liveElapsed.start();
    liveStartBytes=0;
    entry->error.clear(); entry->digest.clear();
    ++entry->attempts;
    hash.reset();
    redirects=0;
    currentVersion={};
    resuming=partials.contains(current);
    const auto path=destination(current);
    const auto folder=QFileInfo(path).absolutePath();
    if (!prepareRoot() || QFileInfo(folder).isSymLink() || !QDir().mkpath(folder) ||
        !QFile::setPermissions(folder,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner) ||
        QFileInfo::exists(path) || QFileInfo(path).isSymLink()) {
        finish("Failed","Staging destination is unavailable or already exists.");
        return;
    }
    diskBudget=qMin(byteLimit,QStorageInfo(root).bytesAvailable()-diskReserve);
    if (entry->expectedBytes>0) diskBudget=qMin(diskBudget,entry->expectedBytes);
    if (entry->protocol=="NNTP" && newsSources.contains(current)) diskBudget=qMin(diskBudget,newsDecodedLimit);
    if (diskBudget<=0) { finish("Failed","Insufficient free staging space."); return; }
    if (!openStaging()) {
        finish("Failed","Cannot open private staging file.");
        return;
    }
    const auto source=sources.value(current);
    if (resuming) {
        currentVersion=partials.value(current);
        QFile partial(partialPath(current));
        if (currentVersion.originalUrl!=urlFingerprint(source) ||
            currentVersion.total>diskBudget || !partial.open(QIODevice::ReadOnly) || partial.size()!=currentVersion.size) {
            finish("Failed","Partial file or original URL changed. Discard the partial to restart.");
            return;
        }
        const auto prefix=partial.read(32*1024*1024+1);
        if (prefix.size()!=currentVersion.size ||
            QCryptographicHash::hash(prefix,QCryptographicHash::Sha256).toHex()!=currentVersion.digest.toLatin1() ||
            output->write(prefix)!=prefix.size()) {
            finish("Failed","Partial file verification failed. Discard it to restart.");
            return;
        }
        hash.addData(prefix);
        entry->received=prefix.size();
        liveStartBytes=prefix.size();
        entry->total=currentVersion.total;
    }
    if (entry->protocol=="NNTP" && newsSources.contains(current)) {
        missingNewsParts.clear();
        if (newsPlans.contains(current)) {
            bool complete=true;
            for (const auto &part:newsPlans.value(current).parts)
                if (part.digest.isEmpty()) { complete=false; break; }
            if (complete) {
                if (!nextNewsSegment()) finish("Failed","Could not assemble stored Usenet segments.");
                else { timeout.start(15000); save(); emit changed(); }
                return;
            }
        }
        const auto source=newsSources.value(current);
        const auto login=newsLogins.value(current);
        newsDecoder=std::make_unique<NewsAttachmentDecoder>(diskBudget,source.selection);
        newsRequested=false;
        newsEncoded=0;
        if (!news.start(source.host,source.port,true,login.first,login.second)) {
            finish("Failed","Usenet connection settings or session login are invalid."); return;
        }
    } else if (entry->protocol=="NNTP" || entry->protocol=="Mail" || entry->protocol=="XMPP") {
        const auto bytes=newsPayloads.value(current);
        if (bytes.isEmpty() || bytes.size()>diskBudget) {
            finish("Failed","Attachment unavailable or staging space insufficient."); return;
        }
        entry->total=bytes.size();
        newsInput.setData(bytes);
        if (!newsInput.open(QIODevice::ReadOnly)) { finish("Failed","Could not read the attachment."); return; }
        copyTimer.start(1);
    } else if (entry->protocol=="Local") {
        input.setFileName(source.toLocalFile());
        if (!QFileInfo(input).isFile() || QFileInfo(input).isSymLink() || !input.open(QIODevice::ReadOnly)) {
            finish("Failed","Local source is unavailable."); return;
        }
        entry->total=input.size();
        if (entry->total<0 || entry->total>diskBudget) {
            finish("Failed","Size or disk space limit exceeded."); return;
        }
        copyTimer.start(1);
    } else if (entry->protocol=="SFTP") {
        sftpOperation=QUuid::createUuid().toString(QUuid::WithoutBraces);
        sftp.open(sftpOperation,sftpPaths.value(current));
    } else if (entry->protocol=="DCC") {
        startDcc(offers.value(current));
        if (current.isEmpty()) return;
    } else if (entry->protocol=="FTP" || entry->protocol=="FTPS") {
        ftp=std::make_unique<FtpTransfer>();
        if (!ftp->start(source)) { finish("Failed","Could not initialize the passive FTP transfer."); return; }
        ftpTimer.start(15);
    } else request(source);
    timeout.start(15000);
    save();
    emit changed();
}

void TransferQueue::startDcc(const DccOffer &offer) {
    auto *entry=job(current);
    entry->total=offer.size;
    if (offer.size>diskBudget) {
        finish("Failed","Insufficient space for DCC offer."); return;
    }
    dcc=new QTcpSocket(this);
    dcc->setProxy(QNetworkProxy::NoProxy);
    dcc->setReadBufferSize(2*chunk);
    connect(dcc,&QTcpSocket::readyRead,this,[this] {
        while (dcc && dcc->bytesAvailable()) {
            if (!write(dcc->read(chunk)) || !dcc) return;
            if (dcc->bytesToWrite()>65536) { finish("Failed","DCC acknowledgement queue exceeded its limit."); return; }
            const auto ack=qToBigEndian(quint32(job(current)->received));
            if (dcc->write(reinterpret_cast<const char *>(&ack),sizeof ack)!=sizeof ack) {
                finish("Failed","DCC acknowledgement failed."); return;
            }
        }
    });
    connect(dcc,&QTcpSocket::disconnected,this,[this] { finish("Completed"); });
    connect(dcc,&QTcpSocket::errorOccurred,this,[this](QAbstractSocket::SocketError error) {
        if (error==QAbstractSocket::RemoteHostClosedError) return;
        const auto message=error==QAbstractSocket::ConnectionRefusedError ? "The DCC peer refused the connection." :
            error==QAbstractSocket::SocketTimeoutError ? "The DCC peer did not respond before the timeout." :
            "DCC connection failed.";
        finish("Failed",message);
    });
    dcc->connectToHost(offer.address,quint16(offer.port));
}

void TransferQueue::request(const QUrl &url) {
    headers=false;
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setRawHeader("Accept-Encoding","identity");
    rangeRequested=resuming && urlFingerprint(url)==currentVersion.finalUrl;
    if (rangeRequested) {
        req.setRawHeader("Range","bytes="+QByteArray::number(currentVersion.size)+"-");
        req.setRawHeader("If-Range",currentVersion.tag);
    }
    reply=network.get(req);
    reply->setReadBufferSize(2*chunk);
    connect(reply,&QIODevice::readyRead,this,&TransferQueue::readReply);
    connect(reply,&QNetworkReply::finished,this,[this] {
        if (!reply) return;
        auto *completed=reply;
        const auto redirect=reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if (!redirect.isEmpty()) {
            const auto next=reply->url().resolved(redirect);
            if (!validUrl(next) || origin(next)!=origin(reply->url()) || ++redirects>4) {
                finish("Failed","Redirect rejected."); return;
            }
            reply=nullptr;
            completed->deleteLater();
            request(next);
            return;
        }
        if (resuming && rangeRequested &&
            completed->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==416) {
            const auto url=completed->url();
            reply=nullptr;
            completed->deleteLater();
            if (restartHttpStaging()) request(url);
            return;
        }
        if (reply->error()!=QNetworkReply::NoError) {
            finish("Failed",QString("Network or TLS error (%1).").arg(int(reply->error())));
            return;
        }
        readReply();
        if (reply==completed) {
            if (headers) finish("Completed");
            else finish("Failed","No successful HTTP response.");
        }
    });
}

bool TransferQueue::restartHttpStaging() {
    output->cancelWriting();
    output.reset();
    if (!openStaging()) {
        finish("Failed","Unable to restart the HTTP transfer.");
        return false;
    }
    hash.reset();
    auto *entry=job(current);
    entry->received=0;
    entry->total=-1;
    liveStartBytes=0;
    liveElapsed.restart();
    resuming=false;
    return true;
}

void TransferQueue::readReply() {
    if (!reply) return;
    const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!code || (code>=300 && code<400)) return;
    if (resuming && rangeRequested && code==416) {
        reply->readAll();
        return;
    }
    if (code!=200 && !(resuming && rangeRequested && code==206)) {
        finish("Failed",QString("Unexpected HTTP status (%1).").arg(code)); return;
    }
    if (!headers) {
        headers=true;
        auto *entry=job(current);
        bool ok=false;
        const auto declared=reply->rawHeader("Content-Length").toLongLong(&ok);
        if (code==206) {
            static const QRegularExpression range("^bytes ([0-9]+)-([0-9]+)/([0-9]+)$");
            const auto content=range.match(QString::fromLatin1(reply->rawHeader("Content-Range")));
            const auto full=currentVersion.total, offset=currentVersion.size;
            if (!content.hasMatch() || content.captured(1).toLongLong()!=offset ||
                content.captured(2).toLongLong()!=full-1 || content.captured(3).toLongLong()!=full ||
                reply->rawHeader("ETag")!=currentVersion.tag ||
                (!currentVersion.modified.isEmpty() && reply->rawHeader("Last-Modified")!=currentVersion.modified) ||
                (reply->hasRawHeader("Content-Length") && (!ok || declared!=full-offset))) {
                finish("Failed","HTTP resume response did not match the saved file. Discard the partial to restart."); return;
            }
        } else {
            // A full response replaces the old representation.
            if (resuming && !restartHttpStaging()) return;
            if (reply->hasRawHeader("Content-Length") && (!ok || declared<0 || declared>diskBudget)) {
                finish("Failed","Invalid size or insufficient staging space."); return;
            }
            if (ok) entry->total=declared;
            currentVersion={};
            const auto tag=reply->rawHeader("ETag");
            if (strongTag(tag) && entry->total>0) {
                currentVersion.tag=tag;
                currentVersion.modified=reply->rawHeader("Last-Modified").left(128);
                currentVersion.total=entry->total;
                currentVersion.originalUrl=urlFingerprint(sources.value(current));
                currentVersion.finalUrl=urlFingerprint(reply->url());
            }
        }
    }
    while (reply && reply->bytesAvailable()) {
        if (!write(reply->read(chunk))) return;
    }
}

bool TransferQueue::write(const QByteArray &data) {
    auto *entry=job(current);
    if (!entry || data.isEmpty()) { finish("Failed","Source read failed."); return false; }
    if (entry->received+data.size()>diskBudget ||
        (entry->received/(4*1024*1024)!=(entry->received+data.size())/(4*1024*1024) &&
         QStorageInfo(root).bytesAvailable()<diskReserve+data.size()) || (entry->total>=0 && entry->received+data.size()>entry->total) ||
        output->write(data)!=data.size()) {
        finish("Failed","Transfer exceeded the size limit or could not be written."); return false;
    }
    hash.addData(data);
    entry->received+=data.size();
    entry->state="Transferring";
    timeout.start(15000);
    emit changed();
    return true;
}

void TransferQueue::finish(const QString &state,const QString &error) {
    auto *entry=job(current);
    if (!entry) return;
    if (partFile) {
        partFile->cancelWriting();
        partFile.reset();
    }
    partIndex=-1;
    assemblyIndex=-1;
    if (newsDecoder) {
        newsDecoder.reset();
        newsBatch.clear();
        if (!news.isOffline()) news.stop();
        if (error.contains("authentication",Qt::CaseInsensitive)) newsLogins.remove(current);
    }
    timeout.stop(); copyTimer.stop(); ftpTimer.stop(); ftp.reset(); input.close(); newsInput.close(); newsInput.setData({});
    if (!sftpOperation.isEmpty()) {
        if (state!="Completed") sftp.close(sftpOperation);
        sftpOperation.clear();
    }
    if (reply) {
        auto *done=reply;
        reply=nullptr;
        disconnect(done,nullptr,this,nullptr);
        done->abort();
        done->deleteLater();
    }
    if (dcc) {
        auto *done=dcc;
        dcc=nullptr;
        disconnect(done,nullptr,this,nullptr);
        done->abort();
        done->deleteLater();
    }
    entry->state=state;
    entry->error=error;
    if (state=="Paused" && output && !newsPlans.contains(current)) {
        currentVersion.size=entry->received;
        currentVersion.digest=QString::fromLatin1(hash.result().toHex());
        if (QFileInfo(partialPath(entry->id)).isSymLink() || !output->commit()) {
            entry->state="Failed";
            entry->error="Could not retain the partial file.";
        } else partials.insert(entry->id,currentVersion);
    } else if (state=="Completed") {
        entry->digest=QString::fromLatin1(hash.result().toHex());
        if ((entry->total>=0 && entry->received!=entry->total) ||
            (entry->expectedBytes>0 && entry->received!=entry->expectedBytes) ||
            (!entry->expectedDigest.isEmpty() && entry->expectedDigest!=entry->digest) ||
            QFileInfo::exists(destination(entry->id)) || QFileInfo(destination(entry->id)).isSymLink() ||
            QFileInfo(partialPath(entry->id)).isSymLink() || !output->commit() ||
            !QFile::rename(partialPath(entry->id),destination(entry->id))) {
            entry->state="Failed";
            entry->error="Size, checksum or staging finalization failed.";
        } else partials.remove(entry->id);
    }
    if (entry->state!="Completed" && entry->state!="Paused" && output) output->cancelWriting();
    output.reset();
    if (entry->state=="Completed") newsPayloads.remove(current);
    entry->finished=QDateTime::currentDateTimeUtc();
    current.clear();
    save();
    emit changed();
    QTimer::singleShot(0,this,&TransferQueue::advance);
}

bool TransferQueue::canPause(const QString &id) const {
    if (id==current && newsPlans.contains(id) && newsHasParts(id)) return true;
    if (id!=current || !reply || !headers || !strongTag(currentVersion.tag)) return false;
    for (const auto &j:entries) if (j.id==id)
        return j.received>0 && j.received<j.total && j.received<=32*1024*1024;
    return false;
}

bool TransferQueue::pause(const QString &id) {
    if (!canPause(id)) return false;
    finish("Paused");
    for (const auto &j:entries) if (j.id==id) return j.state=="Paused";
    return false;
}

bool TransferQueue::discardPartial(const QString &id) {
    if (newsHasParts(id)) return discardNewsParts(id);
    if (id==current || scheduled.contains(id) || !partials.contains(id) || QFileInfo(root).isSymLink()) return false;
    const QFileInfo file(partialPath(id));
    if (file.isSymLink() || QFileInfo(file.absolutePath()).isSymLink() || (file.exists() && !QFile::remove(file.absoluteFilePath()))) return false;
    partials.remove(id);
    if (auto *entry=job(id)) { entry->state="Queued"; entry->received=0; }
    save();
    emit changed();
    return true;
}

void TransferQueue::cancel(const QString &id) {
    if (id==current) { finish("Cancelled"); return; }
    if (auto *entry=job(id); entry && (entry->state=="Queued" || entry->state=="Awaiting remote offer")) {
        scheduled.removeAll(id);
        xdcc.remove(id);
        entry->state="Cancelled";
        entry->finished=QDateTime::currentDateTimeUtc();
        save(); emit changed();
    }
}

bool TransferQueue::remove(const QString &id) {
    if (id==current || scheduled.contains(id)) return false;
    for (int i=0;i<entries.size();++i) if (entries.at(i).id==id) {
        const auto entry=entries.takeAt(i);
        if (!save()) { entries.insert(i,entry); return false; }
        sources.remove(id);
        rememberedSources.remove(id);
        newsPayloads.remove(id);
        newsSources.remove(id);
        newsPlans.remove(id);
        newsLogins.remove(id);
        sftpPaths.remove(id);
        offers.remove(id);
        xdcc.remove(id);
        partials.remove(id);
        emit changed();
        return true;
    }
    return false;
}
