#include "resourcecatalog.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QDir>
#include <QSaveFile>
#include <QVersionNumber>
#include <cmath>

namespace {
bool https(const QUrl &url) {
    return url.isValid() && url.scheme()=="https" && !url.host().isEmpty() &&
        url.userInfo().isEmpty() && !url.hasFragment() && !url.hasQuery() && url.toEncoded().size()<=2048;
}
}

QByteArray ResourceCatalog::read(const QString &path) {
    const QFileInfo info(path);
    QFile file(path);
    if (!info.isFile() || info.isSymLink() || info.size()>maximumBytes || !file.open(QIODevice::ReadOnly)) return {};
    return file.read(maximumBytes+1);
}

ResourceCatalog ResourceCatalog::parse(const QByteArray &bytes,QString &error) {
    error="Invalid or unsupported resource catalog.";
    if (bytes.isEmpty() || bytes.size()>maximumBytes) return {};
    const auto doc=QJsonDocument::fromJson(bytes).object();
    if (doc.value("format")!="testament-catalog" || doc.value("version").toDouble()!=1 ||
        !doc.value("resources").isArray()) return {};
    ResourceCatalog result;
    result.title=doc.value("title").toString().trimmed();
    const auto entries=doc.value("resources").toArray();
    if (result.title.isEmpty() || result.title.size()>120 || entries.size()>10000) return {};
    static const QRegularExpression id(R"(^[a-z0-9][a-z0-9_-]{0,63}\z)"),
        digest(R"(^[a-f0-9]{64}\z)"), controls(R"([\p{Cc}\p{Cf}])");
    if (result.title.contains(controls)) return {};
    QSet<QString> used;
    result.resources.reserve(entries.size());
    for (const auto &entry:entries) {
        const auto object=entry.toObject();
        bool valid=true;
        auto text=[&](const char *key,int cap=256) {
            const auto raw=object.value(key);
            const auto value=raw.toString().trimmed();
            if ((!raw.isUndefined() && !raw.isString()) || value.size()>cap || value.contains(controls)) valid=false;
            return value;
        };
        CatalogResource row{text("id",64),text("title"),text("category"),text("version",64),text("format",64),text("license"),
            text("author"),text("publisher"),text("language"),text("source",2048),text("attribution",1000),
            text("description",2048),text("redistribution"),text("sha256",64),QUrl(text("download",2048),QUrl::StrictMode)};
        const auto size=object.value("bytes").toDouble(0);
        if (!valid || !id.match(row.id).hasMatch() || used.contains(row.id) || row.title.isEmpty() ||
            row.category.isEmpty() || row.version.isEmpty() || row.format.isEmpty() || row.license.isEmpty() ||
            !https(QUrl(row.source,QUrl::StrictMode)) || size<0 || size>512*1024*1024 || std::floor(size)!=size ||
            (object.contains("bytes") && !object.value("bytes").isDouble()) ||
            (!row.sha256.isEmpty() && !digest.match(row.sha256).hasMatch()) ||
            (!row.download.isEmpty() && (!https(row.download) || row.sha256.isEmpty() || size<1))) return {};
        row.bytes=qint64(size);
        used.insert(row.id);
        result.resources.append(row);
    }
    error.clear();
    return result;
}

QList<int> ResourceCatalog::search(const QString &query,int offset,int count) const {
    QList<int> result;
    offset=qMax(0,offset);
    count=qBound(0,count,100);
    for (int i=0;i<resources.size() && result.size()<count;++i) {
        const auto &r=resources.at(i);
        if (!query.isEmpty() && !(r.title+' '+r.category+' '+r.author+' '+r.publisher+' '+r.language+' '+r.license)
            .contains(query,Qt::CaseInsensitive)) continue;
        if (offset) --offset;
        else result.append(i);
    }
    return result;
}

bool ResourceCatalog::replaceCache(const QString &path,const QByteArray &bytes,ResourceCatalog &catalog,QString &error) {
    auto next=parse(bytes,error);
    if (!error.isEmpty()) return false;
    if (QFileInfo(path).isSymLink() || !QDir().mkpath(QFileInfo(path).absolutePath())) {
        error="Catalog cache location is unavailable.";
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner) ||
        file.write(bytes)!=bytes.size() || !file.commit()) {
        error="Could not save the offline catalog copy.";
        return false;
    }
    catalog=std::move(next);
    return true;
}

bool ResourceCatalog::newer(const QString &candidate,const QString &installed) {
    static const QRegularExpression numeric(R"(^(?:[0-9]{1,8}\.){0,3}[0-9]{1,8}\z)");
    if (!numeric.match(candidate).hasMatch() || !numeric.match(installed).hasMatch()) return false;
    return QVersionNumber::compare(QVersionNumber::fromString(candidate).normalized(),
                                  QVersionNumber::fromString(installed).normalized())>0;
}
