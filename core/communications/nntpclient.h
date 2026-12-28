#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>

class QSslSocket;

struct NewsHeader {
    quint64 number = 0;
    QString subject, author, date, id;
    QStringList references;
};

class NntpClient : public QObject {
    Q_OBJECT
public:
    explicit NntpClient(QObject *parent = nullptr);
    bool start(const QString &host, int port, bool tls, QByteArray username = {}, QByteArray password = {});
    void stop();
    bool canPost() const;
    static bool validPost(const QString &group,const QString &author,const QString &subject,
                          const QString &body,const QString &reference = {});
    bool post(const QString &group,const QString &author,const QString &subject,
              const QString &body,const QString &reference = {});
    QString currentGroup() const { return selectedGroup; }
    bool isIdle() const { return state == State::Idle; }
    bool isOffline() const { return state == State::Offline; }
    bool connected() const { return state >= State::Idle; }
    bool listGroups(const QString &pattern = {});
    bool selectGroup(const QString &name);
    bool requestOverview(quint64 first, quint64 last);
    void setOverviewPageSize(int size);
    int overviewPageSize() const { return pageSize; }
    quint64 groupLow() const { return lowArticle; }
    quint64 groupHigh() const { return highArticle; }
    quint64 groupCount() const { return articleCount; }
    static bool validGroup(const QString &name);
    static bool validMessageId(const QString &id);
    bool streamArticle(const QString &id);
    bool readArticle(quint64 number,const QString &expectedId = {});
signals:
    void status(const QString &message, bool ready);
    void groups(const QStringList &names);
    void headers(const QList<NewsHeader> &entries);
    void groupRange(const QString &group, quint64 low, quint64 high, quint64 count);
    void capabilities(const QStringList &names, bool postingAllowed);
    void postResult(bool accepted);
    void streamedLine(const QByteArray &line);
    void streamComplete();
    void streamMissing();
    void rawArticle(quint64 number,const QByteArray &article);
    void article(quint64 number, const QString &text);
private:
    enum class State { Offline, Greeting, ModeReader, AuthUser, AuthPass, Capabilities, Idle, Groups, Group, Overview, LegacyOverview, Article, StreamArticle, PostReady, PostResult };
    State state = State::Offline;
    QSslSocket *socket;
    QTimer deadline, overall;
    QList<QByteArray> block;
    QByteArray overviewRange, username, password;
    QByteArray postWire;
    bool postingAllowed = false;
    bool loginRequired = false, loggedIn = false, readerSettled = false, groupsTruncated = false;
    void continueAfterReader();
    void clearLogin();
    QString articleId, requestedGroup, selectedGroup;
    quint64 articleNumber = 0;
    quint64 lowArticle = 0, highArticle = 0, articleCount = 0;
    int pageSize = 200;
    qsizetype blockBytes = 0;
    bool multiline = false;
    void send(const QByteArray &command, State next);
    void read();
    void handleStatus(const QByteArray &line);
    void finishBlock();
    void ready(const QString &message = "Connected");
    void fail(const QString &message);
};
