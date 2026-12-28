#pragma once

#include <QDateTime>
#include <QList>
#include <QNetworkAccessManager>
#include <QUrl>

struct FeedArticle {
    QString id, title, author, summary;
    QDateTime date;
    QUrl link, enclosure;
    QString enclosureType;
    qint64 enclosureLength = -1;
    bool read = false, favorite = false;
    bool titleHtml = false, summaryHtml = false;
};

bool feedUrlAllowed(const QUrl &url);
bool parseFeed(const QByteArray &data, const QUrl &base, QList<FeedArticle> &articles);
QList<FeedArticle> mergeFeedArticles(const QList<FeedArticle> &fresh, const QList<FeedArticle> &cached);
QByteArray encodeFeedCache(const QList<FeedArticle> &articles);
QList<FeedArticle> decodeFeedCache(const QByteArray &bytes);

class FeedReader : public QObject {
    Q_OBJECT
public:
    explicit FeedReader(QObject *parent = nullptr);
    bool refresh(const QUrl &url);
signals:
    void finished(const QList<FeedArticle> &articles, const QString &error);
private:
    QNetworkAccessManager network;
    QNetworkReply *active = nullptr;
};

// Subscription settings use name and url. Imported subscriptions never refresh automatically.
bool parsePodcastOpml(const QByteArray &data,QList<QPair<QString,QUrl>> &feeds);
QByteArray encodePodcastOpml(const QList<QPair<QString,QUrl>> &feeds);
