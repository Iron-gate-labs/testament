#include "transferqueue.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QSet>
#include <algorithm>

bool TransferQueue::containsNewsPlan(const QString &host,int port,const QStringList &ids) const {
    if (ids.isEmpty()) return false;
    for (auto it=newsSources.cbegin();it!=newsSources.cend();++it) {
        if (it->host.compare(host,Qt::CaseInsensitive)!=0 || it->port!=port ||
            it->articleId!=ids.first() || it->selection) continue;
        const auto plan=newsPlans.value(it.key());
        if (plan.parts.isEmpty()) {
            if (ids.size()==1) return true;
            continue;
        }
        QStringList planned;
        for (const auto &part:plan.parts) planned.append(part.id);
        if (planned==ids) return true;
    }
    return false;
}

QString TransferQueue::addNewsMultipart(const QString &host,int port,const QString &group,const QString &subject,const QStringList &ids) {
    if (ids.size()<2 || ids.size()>256 || QSet<QString>(ids.begin(),ids.end()).size()!=ids.size()) return {};
    NewsPlan plan;
    for (const auto &value:ids) {
        if (!NntpClient::validMessageId(value)) return {};
        plan.parts.append({value});
    }
    const auto id=addNewsArticle(host,port,group,ids.first(),subject);
    if (id.isEmpty()) return {};
    newsPlans.insert(id,plan);
    job(id)->note=QString("0 of %1 verified segments").arg(ids.size());
    if (!save()) { newsPlans.remove(id); remove(id); return {}; }
    emit changed();
    return id;
}

QString TransferQueue::segmentPath(const QString &id,int index) const {
    return QDir(QFileInfo(destination(id)).absolutePath()).filePath(QString(".segment-%1").arg(index));
}

QJsonObject TransferQueue::serializePlan(const QString &id) const {
    const auto plan=newsPlans.value(id);
    QJsonArray parts;
    for (const auto &part:plan.parts)
        parts.append(QJsonObject{{"id",part.id},{"digest",part.digest},{"begin",QString::number(part.begin)},{"end",QString::number(part.end)}});
    return {{"items",parts},{"file",plan.filename},{"bytes",QString::number(plan.bytes)},{"crc",plan.finalCrc}};
}

void TransferQueue::restorePlan(const QString &id,const QJsonObject &data) {
    const auto items=data.value("items").toArray();
    if (items.size()<2 || items.size()>256) return;
    static const QRegularExpression sha("^[a-f0-9]{64}$"), crc("^[a-f0-9]{8}$");
    NewsPlan plan;
    plan.filename=data.value("file").toString();
    plan.finalCrc=data.value("crc").toString();
    plan.bytes=data.value("bytes").toString().toLongLong();
    if (plan.bytes<0 || plan.bytes>NewsAttachmentDecoder::maximum ||
        (!plan.filename.isEmpty() && !SftpClient::safeLeaf(plan.filename)) ||
        (!plan.finalCrc.isEmpty() && !crc.match(plan.finalCrc).hasMatch())) return;
    QSet<QString> seen;
    for (const auto &item:items) {
        const auto row=item.toObject();
        NewsPart part{row.value("id").toString(),row.value("digest").toString(),
                      row.value("begin").toString().toLongLong(),row.value("end").toString().toLongLong()};
        if (!NntpClient::validMessageId(part.id) || seen.contains(part.id)) return;
        if (!sha.match(part.digest).hasMatch() || part.begin<1 || part.end<part.begin || part.end>plan.bytes) {
            part.digest.clear();
            part.begin=part.end=0;
        }
        seen.insert(part.id);
        plan.parts.append(part);
    }
    newsPlans.insert(id,plan);
}

bool TransferQueue::newsHasParts(const QString &id) const {
    for (const auto &part:newsPlans.value(id).parts) if (!part.digest.isEmpty()) return true;
    return false;
}

bool TransferQueue::discardNewsParts(const QString &id) {
    if (current==id || scheduled.contains(id) || !newsPlans.contains(id) || QFileInfo(root).isSymLink() ||
        QFileInfo(QFileInfo(destination(id)).absolutePath()).isSymLink())
        return false;
    auto &plan=newsPlans[id];
    for (int i=0;i<plan.parts.size();++i) {
        const auto path=segmentPath(id,i);
        const QFileInfo file(path);
        if (file.isSymLink() || (file.exists() && !QFile::remove(path))) return false;
        plan.parts[i].digest.clear();
        plan.parts[i].begin=plan.parts[i].end=0;
    }
    plan.filename.clear();
    plan.bytes=0;
    plan.finalCrc.clear();
    job(id)->note=QString("0 of %1 verified segments").arg(plan.parts.size());
    save();
    emit changed();
    return true;
}

bool TransferQueue::nextNewsSegment() {
    auto &plan=newsPlans[current];
    int pending=0;
    while (pending<plan.parts.size() &&
           (!plan.parts.at(pending).digest.isEmpty() || missingNewsParts.contains(pending))) ++pending;
    if (pending==plan.parts.size()) {
        if (!missingNewsParts.isEmpty()) return false;
        if (plan.bytes<=0 || plan.bytes>diskBudget || stagingFreeBytes()-stagingReserve()<plan.bytes ||
            !SftpClient::safeLeaf(plan.filename)) return false;
        qint64 next=1;
        for (const auto &part:plan.parts) {
            if (part.begin!=next || part.end<part.begin || part.end>plan.bytes) return false;
            next=part.end+1;
        }
        if (next!=plan.bytes+1) return false;
        auto *entry=job(current);
        entry->name=plan.filename;
        entry->received=0;
        entry->total=plan.bytes;
        entry->note=QString("%1 of %1 verified segments • assembling").arg(plan.parts.size());
        newsDecoder.reset();
        if (!news.isOffline()) news.stop();
        assemblyIndex=0;
        assembledCrc=0xffffffff;
        partHash.reset();
        copyTimer.start(1);
        return true;
    }
    partIndex=pending;
    const auto path=segmentPath(current,partIndex);
    if (QFileInfo(path).isSymLink()) return false;
    partFile=std::make_unique<QSaveFile>(path);
    if (!partFile->open(QIODevice::WriteOnly) || !partFile->setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner))
        return false;
    partBytes=0;
    partHash.reset();
    newsDecoder=std::make_unique<NewsAttachmentDecoder>(diskBudget);
    return news.streamArticle(plan.parts.at(pending).id);
}

bool TransferQueue::finishNewsSegment() {
    auto &plan=newsPlans[current];
    const auto &decoder=*newsDecoder;
    if (!partFile || decoder.part!=partIndex+1 || (decoder.parts && decoder.parts!=plan.parts.size()) ||
        decoder.fileSize>diskBudget || decoder.size!=partBytes ||
        (!plan.filename.isEmpty() && (plan.filename!=decoder.filename || plan.bytes!=decoder.fileSize)) ||
        (!plan.finalCrc.isEmpty() && !decoder.finalCrc.isEmpty() && plan.finalCrc!=decoder.finalCrc)) return false;
    const auto begin=decoder.begin, end=decoder.end;
    for (const auto &part:plan.parts) {
        if (!part.digest.isEmpty() && begin<=part.end && part.begin<=end) return false;
    }
    if (QFileInfo(segmentPath(current,partIndex)).isSymLink() || !partFile->commit()) return false;
    partFile.reset();
    if (plan.filename.isEmpty()) plan.filename=decoder.filename;
    plan.bytes=decoder.fileSize;
    if (!decoder.finalCrc.isEmpty()) plan.finalCrc=decoder.finalCrc;
    auto &part=plan.parts[partIndex];
    part.begin=begin;
    part.end=end;
    part.digest=QString::fromLatin1(partHash.result().toHex());
    const auto count=std::count_if(plan.parts.cbegin(),plan.parts.cend(),[](const auto &item) { return !item.digest.isEmpty(); });
    job(current)->note=QString("%1 of %2 verified segments").arg(count).arg(plan.parts.size());
    return save();
}

void TransferQueue::assembleNews() {
    const auto plan=newsPlans.value(current);
    if (assemblyIndex>=plan.parts.size()) {
        if (!plan.finalCrc.isEmpty() && (assembledCrc^0xffffffff)!=plan.finalCrc.toUInt(nullptr,16)) {
            finish("Failed","Assembled Usenet file CRC32 did not match.");
            return;
        }
        auto *entry=job(current);
        entry->note=plan.finalCrc.isEmpty() ? "Multipart yEnc • part checksums and total size matched" :
                                            "Multipart yEnc • part and final checksums matched";
        const auto id=current;
        finish("Completed");
        if (job(id) && job(id)->state=="Completed") {
            for (int i=0;i<plan.parts.size();++i) QFile::remove(segmentPath(id,i));
            auto &saved=newsPlans[id];
            for (auto &part:saved.parts) part.digest.clear();
            save();
        }
        return;
    }
    const auto part=plan.parts.at(assemblyIndex);
    if (!input.isOpen()) {
        const auto path=segmentPath(current,assemblyIndex);
        input.setFileName(path);
        if (QFileInfo(path).isSymLink() || !QFileInfo(path).isFile() ||
            !input.open(QIODevice::ReadOnly) || input.size()!=part.end-part.begin+1) {
            newsPlans[current].parts[assemblyIndex].digest.clear();
            finish("Failed","A verified Usenet segment is missing or changed. Retry to retrieve it again.");
            return;
        }
        partHash.reset();
    }
    const auto bytes=input.read(128*1024);
    if (!bytes.isEmpty()) {
        partHash.addData(bytes);
        assembledCrc=NewsAttachmentDecoder::updateCrc(assembledCrc,bytes);
        write(bytes);
        return;
    }
    if (input.error()!=QFileDevice::NoError || partHash.result().toHex()!=part.digest.toLatin1()) {
        newsPlans[current].parts[assemblyIndex].digest.clear();
        finish("Failed","A stored Usenet segment failed SHA-256 verification. Retry to retrieve it again.");
        return;
    }
    input.close();
    ++assemblyIndex;
}
