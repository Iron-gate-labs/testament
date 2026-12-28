#pragma once
#include "nntpclient.h"
#include <QSqlDatabase>
#include <optional>

class NewsCache {
public:
    explicit NewsCache(const QString &path);
    ~NewsCache();
    QList<NewsHeader> headers(const QString &group) const;
    void setHeaders(const QString &group,const QList<NewsHeader> &headers);
    std::optional<QString> body(const QString &id) const;
    QByteArray rawArticle(const QString &id) const;
    void setRawArticle(const QString &id, const QByteArray &raw);
    void setBody(const QString &id,const QString &text);
    QString lastRefresh(const QString &group) const;
private:
    QSqlDatabase db;
};
