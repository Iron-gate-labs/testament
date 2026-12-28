#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QUrl>

struct CatalogResource {
    QString id, title, category, version, format, license;
    QString author, publisher, language, source, attribution, description, redistribution;
    QString sha256;
    QUrl download;
    qint64 bytes=0;
    bool compatible() const { return format=="tpack"; }
};
struct ResourceCatalog {
    static constexpr qint64 maximumBytes=8*1024*1024;
    QString title;
    QList<CatalogResource> resources;
    static ResourceCatalog parse(const QByteArray &bytes,QString &error);
    static bool replaceCache(const QString &path,const QByteArray &bytes,ResourceCatalog &catalog,QString &error);
    static bool newer(const QString &candidate,const QString &installed);
    static QByteArray read(const QString &path);
    QList<int> search(const QString &query,int offset=0,int count=100) const;
};
