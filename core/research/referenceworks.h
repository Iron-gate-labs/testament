#pragma once
#include <QList>
#include <QString>

struct ArticleSummary {
    QString id, title;
};
struct ReferenceArticle {
    QString module, id, title, body, book, refs, author, edition, license, url;
    int chapter = 0;
};

QList<ArticleSummary> listArticles(const QString &db, const QString &module, const QString &text = {},
                                  const QString &book = {}, int chapter = 0, int page = 0);
ReferenceArticle readArticle(const QString &db, const QString &module, const QString &id);
