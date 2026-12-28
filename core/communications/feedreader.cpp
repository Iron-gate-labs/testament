#include "feedreader.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSet>
#include <QTimer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <memory>

namespace {
constexpr int maxResponse = 2 * 1024 * 1024;
constexpr int maxArticles = 150;
const QString atomNamespace = QStringLiteral("http://www.w3.org/2005/Atom");

QUrl webUrl(const QUrl &url) {
    return (url.scheme() == "https" || url.scheme() == "http") && url.isValid() &&
        !url.host().isEmpty() && url.userInfo().isEmpty() && url.toEncoded().size() <= 2048 ? url : QUrl{};
}
}

bool feedUrlAllowed(const QUrl &url) {
    if (webUrl(url).isEmpty()) return false;
    return url.scheme() == "https" || QHostAddress(url.host()).isLoopback();
}

bool parseFeed(const QByteArray &data, const QUrl &base, QList<FeedArticle> &articles) {
    if (data.isEmpty() || data.size() > maxResponse) return false;
    QXmlStreamReader xml(data);
    QStringList path;
    QList<QUrl> bases;
    QUrl linkBase;
    QList<FeedArticle> staged;
    QSet<QString> ids;
    FeedArticle article;
    QString author, date, published, link, summary, fallbackSummary;
    bool atom = false, root = false, channel = false, inEntry = false;
    bool summaryHtml = false, fallbackHtml = false;
    int entryDepth = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) return false;
        if (xml.isStartElement()) {
            path.append(xml.name().toString());
            if (path.size() > 40) return false;
            const QUrl parentBase = bases.isEmpty() ? base : bases.constLast();
            const auto relativeBase = xml.attributes().value("http://www.w3.org/XML/1998/namespace","base");
            bases.append(relativeBase.isEmpty() ? parentBase : parentBase.resolved(QUrl(relativeBase.toString(),QUrl::StrictMode)));
            if (path.size() == 1) {
                atom = xml.name() == u"feed" && xml.namespaceUri() == atomNamespace;
                root = atom || (xml.name() == u"rss" && xml.attributes().value("version") == u"2.0");
                if (!root) return false;
            }
            if (!atom && path.size() == 2 && path.last() == "channel") channel = true;
            const bool entry = atom ? path.size() == 2 && xml.name() == u"entry" && xml.namespaceUri() == atomNamespace
                                     : path.size() == 3 && path.at(1) == "channel" && xml.name() == u"item";
            if (entry) {
                entryDepth = path.size();
                inEntry = true;
                article = {};
                article.titleHtml = !atom;
                summaryHtml = fallbackHtml = !atom;
                author.clear(); date.clear(); published.clear(); link.clear(); summary.clear(); fallbackSummary.clear();
            }
            if (!inEntry || path.size() != entryDepth + 1) continue;
            const auto attributes = xml.attributes();
            const auto rel = attributes.value("rel");
            const auto type = attributes.value("type");
            if (atom && xml.name() == u"title") article.titleHtml = type == u"html";
            if (atom && xml.name() == u"summary") summaryHtml = type == u"html";
            if (atom && xml.name() == u"content") fallbackHtml = type == u"html" || type == u"text/html";
            if (!atom && xml.name() == u"link") linkBase = bases.constLast();
            const auto href = attributes.value("href");
            if (atom && xml.name() == u"link" && !href.isEmpty() &&
                (rel.isEmpty() || rel == u"alternate") && article.link.isEmpty())
                article.link = webUrl(bases.constLast().resolved(QUrl(href.toString(), QUrl::StrictMode)));
            if ((!atom && xml.name() == u"enclosure") || (atom && xml.name() == u"link" && rel == u"enclosure")) {
                if (!article.enclosure.isEmpty()) continue;
                const auto address = attributes.value(atom ? "href" : "url").toString();
                if (!address.isEmpty()) article.enclosure = webUrl(bases.constLast().resolved(QUrl(address, QUrl::StrictMode)));
                article.enclosureType = attributes.value("type").toString().left(128);
                bool ok = false;
                const auto length = attributes.value("length").toLongLong(&ok);
                article.enclosureLength = ok && length >= 0 ? length : -1;
            }
        } else if (xml.isCharacters() && inEntry && path.size() > entryDepth) {
            const auto key = path.at(entryDepth);
            if (path.contains("script") || path.contains("style")) continue;
            QString *target = nullptr;
            if (key == "title") target = &article.title;
            else if (key == (atom ? "id" : "guid")) target = &article.id;
            else if (key == "author" && (!atom || path.value(entryDepth+1) == "name")) target = &author;
            else if ((!atom && key == "creator") || (atom && key == "author" && path.size() == entryDepth+1))
                target = &author;
            else if (atom && key == "published") target = &published;
            else if (key == (atom ? "updated" : "pubDate"))
                target = &date;
            else if (!atom && key == "link") target = &link;
            else if (key == (atom ? "summary" : "description")) target = &summary;
            else if (key == (atom ? "content" : "encoded")) target = &fallbackSummary;
            if (target && target->size() < 4096) *target += xml.text().left(4096-target->size());
        } else if (xml.isEndElement()) {
            if (inEntry && path.size() == entryDepth) {
                article.title = article.title.trimmed().left(512);
                article.author = author.trimmed().left(256);
                const bool fallback = summary.trimmed().isEmpty();
                article.summary = fallback ? fallbackSummary.trimmed() : summary.trimmed();
                article.summaryHtml = fallback ? fallbackHtml : summaryHtml;
                article.date = QDateTime::fromString(date.trimmed().isEmpty() ? published.trimmed() : date.trimmed(), atom ? Qt::ISODate : Qt::RFC2822Date);
                if (!atom && !article.date.isValid())
                    article.date = QLocale::c().toDateTime(date.trimmed(), "ddd, d MMM yyyy hh:mm:ss t");
                if (!atom && !link.trimmed().isEmpty()) article.link = webUrl(linkBase.resolved(QUrl(link.trimmed(), QUrl::StrictMode)));
                article.id = article.id.trimmed();
                if (article.id.isEmpty()) article.id = article.link.toString();
                if (article.id.isEmpty()) article.id = article.title + '\n' + date.trimmed() + '\n' + article.summary.left(240);
                if (!article.title.isEmpty() && !ids.contains(article.id) && staged.size() < maxArticles) {
                    ids.insert(article.id);
                    staged.append(article);
                }
                inEntry = false;
            }
            path.removeLast();
            bases.removeLast();
        }
    }
    if (!root || (!atom && !channel) || xml.hasError()) return false;
    articles = std::move(staged);
    return true;
}

QList<FeedArticle> mergeFeedArticles(const QList<FeedArticle> &fresh, const QList<FeedArticle> &cached) {
    QHash<QString, FeedArticle> old;
    for (const auto &article : cached) old.insert(article.id, article);
    QList<FeedArticle> result;
    // Reserve favorites before inserting ordinary entries into the bounded cache.
    for (auto article : fresh) {
        const auto previous = old.take(article.id);
        article.read = previous.read;
        article.favorite = previous.favorite;
        result.append(article);
    }
    for (const auto &article : cached)
        if (old.contains(article.id)) result.append(article);
    for (int i = result.size()-1; result.size() > maxArticles && i >= 0; --i)
        if (!result.at(i).favorite) result.removeAt(i);
    return result;
}

QByteArray encodeFeedCache(const QList<FeedArticle> &articles) {
    QJsonArray array;
    for (const auto &a : articles)
        array.append(QJsonObject{{"id",a.id},{"title",a.title},{"author",a.author},{"summary",a.summary},
            {"date",a.date.toString(Qt::ISODate)},{"link",a.link.toString()},{"enclosure",a.enclosure.toString()},
            {"mime",a.enclosureType},{"length",QString::number(a.enclosureLength)},{"read",a.read},{"favorite",a.favorite}});
    return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

QList<FeedArticle> decodeFeedCache(const QByteArray &bytes) {
    QList<FeedArticle> articles;
    if (bytes.size() > 6 * maxResponse) return articles;
    for (const auto &item : QJsonDocument::fromJson(bytes).array()) {
        if (articles.size() >= maxArticles) break;
        const auto obj = item.toObject();
        const auto field = [&obj](const char *name, int size) { return obj.value(name).toString().left(size); };
        const auto id = field("id",4096);
        if (id.isEmpty()) continue;
        bool validLength = false;
        const auto length = field("length",24).toLongLong(&validLength);
        articles.append({id,field("title",512),field("author",256),field("summary",4096),
            QDateTime::fromString(field("date",48),Qt::ISODate),webUrl(QUrl(field("link",2048))),
            webUrl(QUrl(field("enclosure",2048))),field("mime",128),validLength ? length : -1,
            obj.value("read").toBool(),obj.value("favorite").toBool()});
    }
    return articles;
}

FeedReader::FeedReader(QObject *parent) : QObject(parent) {
    network.setProxy(QNetworkProxy::NoProxy);
}

bool FeedReader::refresh(const QUrl &url) {
    if (active || !feedUrlAllowed(url)) return false;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setMaximumRedirectsAllowed(4);
    auto *reply = network.get(request);
    active = reply;
    reply->setReadBufferSize(64 * 1024);
    auto *deadline = new QTimer(reply);
    deadline->setSingleShot(true);
    deadline->start(15000);
    auto data = std::make_shared<QByteArray>();
    auto failure = std::make_shared<QString>();
    const auto collect = [reply,data,failure] {
        if (!failure->isEmpty()) return;
        if (reply->bytesAvailable() > maxResponse - data->size()) {
            *failure = "Feed exceeds 2 MiB.";
            reply->abort();
            return;
        }
        *data += reply->readAll();
    };
    connect(reply, &QIODevice::readyRead, this, collect);
    connect(deadline, &QTimer::timeout, this, [reply,failure] { *failure = "Feed refresh timed out."; reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this,reply,data,failure,collect,deadline] {
        deadline->stop();
        QList<FeedArticle> articles;
        collect();
        if (failure->isEmpty() && reply->error() != QNetworkReply::NoError) *failure = QString("Network or TLS error (%1).").arg(int(reply->error()));
        if (failure->isEmpty() && !parseFeed(*data,reply->url(),articles)) *failure = "Invalid or unsupported feed XML.";
        active = nullptr;
        reply->deleteLater();
        emit finished(articles,*failure);
    });
    return true;
}

bool parsePodcastOpml(const QByteArray &data,QList<QPair<QString,QUrl>> &feeds)
{
    if (data.isEmpty() || data.size()>256*1024) return false;
    QXmlStreamReader xml(data);
    QList<QPair<QString,QUrl>> parsed;
    QSet<QUrl> seen;
    int depth=0;
    bool root=false, body=false;
    while (!xml.atEnd()) {
        const auto token=xml.readNext();
        if (token==QXmlStreamReader::DTD || token==QXmlStreamReader::EntityReference) return false;
        if (xml.isEndElement()) {
            if (depth==2 && xml.name()==u"body") body=false;
            --depth;
        }
        if (!xml.isStartElement()) continue;
        if (++depth>24) return false;
        if (depth==1) {
            if (xml.name()!=u"opml") return false;
            root=true;
        }
        if (depth==2 && xml.name()==u"body") body=true;
        if (!body || depth<3 || xml.name()!=u"outline") continue;
        const auto address=xml.attributes().value("xmlUrl");
        if (address.isEmpty()) continue;
        const QUrl url(address.toString(),QUrl::StrictMode);
        if (!feedUrlAllowed(url) || url.hasFragment() || url.hasQuery()) return false;
        if (seen.contains(url)) continue;
        if (parsed.size()>=24) return false;
        auto name=xml.attributes().value("text").toString().trimmed().left(120);
        if (name.isEmpty()) name=url.host();
        parsed.append({name,url});
        seen.insert(url);
    }
    if (xml.hasError() || !root) return false;
    feeds=parsed;
    return true;
}

QByteArray encodePodcastOpml(const QList<QPair<QString,QUrl>> &feeds)
{
    QByteArray data;
    QXmlStreamWriter xml(&data);
    xml.writeStartDocument();
    xml.writeStartElement("opml");
    xml.writeAttribute("version","2.0");
    xml.writeStartElement("body");
    for (const auto &[name,url] : feeds) {
        if (!feedUrlAllowed(url) || url.hasQuery() || url.hasFragment()) continue;
        xml.writeEmptyElement("outline");
        xml.writeAttribute("type","rss");
        xml.writeAttribute("text",name.left(120));
        xml.writeAttribute("xmlUrl",url.toString());
    }
    xml.writeEndDocument();
    return data;
}
