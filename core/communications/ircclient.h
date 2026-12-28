#pragma once
#include <QObject>
#include <QHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QList>
#include <QPair>
#include <QSet>
#include <QStringList>

class QAbstractSocket;
class QTimer;

struct IrcPacket {
    QString prefix, verb;
    QStringList args;
    QHash<QString,QString> tags;
};

IrcPacket parseIrc(const QByteArray &line);
bool networkHostValid(const QString &host);

// Everything needed to open one IRC session. Secrets are copied into the client only for the
// duration of registration and are wiped as soon as they have been sent.
struct IrcConnectOptions {
    enum class Auth { None, SaslPlain, NickServ };
    QString host;
    int port = 6697;
    bool tls = true;
    QString nickname, username, realName;
    QStringList alternateNicknames;
    QList<QPair<QString,int>> alternateServers;   // tried in order after the primary host fails to connect
    QString serverPassword;                          // PASS, sent only over verified TLS
    Auth auth = Auth::None;
    QString account, password;                       // SASL PLAIN or NickServ IDENTIFY
    QString nickServ = QStringLiteral("NickServ");
};

class IrcClient : public QObject {
    Q_OBJECT
public:
    enum class State { Offline, Resolving, Connecting, Securing, Registering, Authenticating, Online };
    Q_ENUM(State)

    explicit IrcClient(QObject *parent = nullptr);
    ~IrcClient() override;
    bool start(const IrcConnectOptions &options);
    bool start(const QString &host, int port, bool tls, const QString &nickname,
               const QString &username, const QString &realName,
               const QString &saslAccount = {}, const QString &saslPassword = {});
    void stop();
    bool submit(const QString &destination, const QString &text);
    QString nickname() const { return nick; }
    QString caseFold(const QString &value) const;
    bool active() const { return phase != State::Offline; }
    bool reconnectable() const { return transientFailure; }
    bool ready() const { return registered; }
    State state() const { return phase; }
    QString lastError() const { return failure; }
    QString connectedServer() const { return currentHost; }
    QStringList diagnostics() const { return log; }
    QString diagnosticReport() const;
    void clearDiagnostics() { log.clear(); }

    static QString stateName(State state);
    static QString redact(const QString &line, bool outgoing);
    static QString validateNickname(const QString &nickname);
    static QString safeUsername(const QString &username, const QString &nickname);

    // Timing, adjustable so loopback fixtures can exercise timeouts quickly.
    struct Timing {
        int resolveMs = 15000, attemptStaggerMs = 300, connectMs = 15000, tlsMs = 20000,
            registrationMs = 90000, idlePingMs = 150000, pingTimeoutMs = 90000;
    };
    void setTiming(const Timing &value) { timing = value; }
signals:
    void status(const QString &text, bool online);
    void stateChanged(IrcClient::State state);
    void diagnostic(const QString &line);
    void privateNotice(const QString &sender,const QString &text);
    void dccOffer(const QString &sender,const QString &body);
    void message(const QString &room, const QString &sender, const QString &body, bool action, const QDateTime &time = {});
    void event(const QString &verb, const QString &sender, const QStringList &args);
private:
    QAbstractSocket *socket = nullptr;            // the established session
    QList<QAbstractSocket *> racing;               // connection attempts still in flight
    QList<QHostAddress> addresses;                 // remaining addresses for the current server
    QList<QPair<QString,int>> servers;
    int serverIndex = -1;
    int lookupId = -1;
    QString currentHost;
    int currentPort = 0;
    QTimer *stagger = nullptr, *phaseTimer = nullptr, *keepalive = nullptr;
    QElapsedTimer lastActivity;
    bool pingOutstanding = false;
    QByteArray pending;
    bool discarding = false;
    QString nick, user, real, nickServTarget;
    QString caseMapping = QStringLiteral("rfc1459");
    QStringList nickCandidates;
    int nickAttempt = 0;
    enum class Auth { None, Cap, Challenge, Result, Success };
    Auth auth = Auth::None;
    IrcConnectOptions::Auth method = IrcConnectOptions::Auth::None;
    QHash<QString,QString> offered;
    QSet<QString> requested, acknowledged;
    QByteArray payload, serverSecret, servicePayload;
    bool transientFailure = false;
    bool registered = false, secure = false, capEnded = false, welcomed = false, userStopped = false;
    QString serverError, failure, lastConnectError;
    QStringList sslProblems;
    State phase = State::Offline;
    Timing timing;
    QStringList log;

    void setPhase(State next);
    void note(const QString &text);
    void wire(const QString &line, bool outgoing);
    void nextServer();
    void resolved(const QList<QHostAddress> &found, const QString &error);
    void launchAttempt();
    void attemptFailed(QAbstractSocket *attempt, const QString &error);
    void attemptConnected(QAbstractSocket *attempt);
    void dropAttempts();
    void sessionError(QAbstractSocket *active);
    void sessionClosed(QAbstractSocket *active);
    void fail(const QString &message, bool transient);
    void tick();
    void negotiate(const QStringList &args);
    void endCapabilities();
    void completeRegistration();
    void forgetPayload();
    void abortRegistration(const QString &message);
    bool writeLine(const QString &text);
    void connected();
    void read();
    void handle(const IrcPacket &packet);
    bool tryNextNickname(const QString &reason);
};
