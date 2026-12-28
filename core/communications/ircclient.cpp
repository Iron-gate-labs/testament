#include "ircclient.h"
#include <QHostInfo>
#include <QNetworkProxy>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSslCipher>
#include <QSslSocket>
#include <QStringDecoder>
#include <QTcpSocket>
#include <QTimer>

namespace {
constexpr int maxMessage = 510;
constexpr int maxTags = 8191;
constexpr int logLimit = 600;
QString unescapeTag(const QString &value) {
    QString result;
    for (qsizetype i = 0; i < value.size(); ++i) {
        const auto ch = value.at(i);
        if (ch != '\\') { result += ch; continue; }
        if (++i == value.size()) break;
        switch (value.at(i).unicode()) {
        case ':': result += ';'; break;
        case 's': result += ' '; break;
        case 'r': result += '\r'; break;
        case 'n': result += '\n'; break;
        default: result += value.at(i); break;
        }
    }
    return result;
}
bool clean(const QString &value) {
    return !value.contains(u'\r') && !value.contains(u'\n') && !value.contains(QChar::Null);
}
bool token(const QString &value) {
    return !value.isEmpty() && value.size() <= 100 && clean(value) &&
           !value.contains(QRegularExpression("[\\s:,\\x00-\\x1f]"));
}
// IRC has no negotiated character set. Modern networks use UTF-8; older channels still carry
// Latin-1 text, which is shown rather than dropped or turned into replacement characters.
QString decodeLine(const QByteArray &line) {
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = utf8(line);
    return utf8.hasError() ? QString::fromLatin1(line) : text;
}
QString describeAddress(const QHostAddress &address) {
    return (address.protocol() == QAbstractSocket::IPv6Protocol ? "IPv6 " : "IPv4 ") + address.toString();
}
bool banReason(const QString &text) {
    static const QRegularExpression ban(R"(\b(?:[kgzd]-?lined?|banned|ban\b|akill|autokill))",
                                        QRegularExpression::CaseInsensitiveOption);
    return ban.match(text).hasMatch();
}
QString printable(QString text) {
    text.replace(QRegularExpression("[\\x00-\\x1f\\x7f]"), " ");
    return text.left(300);
}
}

bool networkHostValid(const QString &host) {
    static const QRegularExpression hostname("^[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?$");
    QHostAddress ip;
    return !host.isEmpty() && host.size() <= 253 && (ip.setAddress(host) || hostname.match(host).hasMatch());
}

IrcPacket parseIrc(const QByteArray &line) {
    if (line.isEmpty() || line.size() > maxMessage+maxTags) return {};
    const auto prefixLength = line.startsWith('@') ? line.indexOf(' ')+1 : 0;
    if ((line.startsWith('@') && !prefixLength) || prefixLength>maxTags || line.size()-prefixLength>maxMessage) return {};
    auto remaining = decodeLine(line);
    if (!clean(remaining)) return {};
    IrcPacket result;
    auto take = [&] {
        const int space = remaining.indexOf(' ');
        const auto word = space < 0 ? remaining : remaining.left(space);
        remaining = space < 0 ? QString{} : remaining.mid(space+1);
        while (remaining.startsWith(' ')) remaining.remove(0,1);
        return word;
    };
    if (remaining.startsWith('@')) {
        for (const auto &tag : take().mid(1).split(';')) {
            const auto key = tag.section('=',0,0);
            if (!key.isEmpty()) result.tags.insert(key,unescapeTag(tag.mid(key.size()+1)));
        }
    }
    if (remaining.startsWith(':')) result.prefix = take().mid(1);
    result.verb = take().toUpper();
    static const QRegularExpression verb("^(?:[A-Z]+|[0-9]{3})$");
    if (!verb.match(result.verb).hasMatch()) return {};
    while (!remaining.isEmpty() && result.args.size() < 15) {
        if (remaining.startsWith(':')) { result.args.append(remaining.mid(1)); break; }
        result.args.append(take());
    }
    return result;
}

QString IrcClient::stateName(State state) {
    switch (state) {
    case State::Offline: return "Offline";
    case State::Resolving: return "Looking up server";
    case State::Connecting: return "Connecting";
    case State::Securing: return "Verifying TLS";
    case State::Registering: return "Registering";
    case State::Authenticating: return "Authenticating";
    case State::Online: return "Connected";
    }
    return {};
}

QString IrcClient::validateNickname(const QString &nickname) {
    static const QRegularExpression valid(R"(^[A-Za-z\[\]\\`_^{|}][A-Za-z0-9\[\]\\`_^{|}-]{0,29}$)");
    if (nickname.isEmpty()) return "Enter a nickname.";
    if (nickname.size() > 30) return "Nicknames can be at most 30 characters; many networks allow fewer.";
    if (!valid.match(nickname).hasMatch())
        return "Nicknames must start with a letter or one of [ ] \\ ` _ ^ { | } and may contain only letters, "
               "digits, hyphens and those symbols.";
    return {};
}

QString IrcClient::safeUsername(const QString &username, const QString &nickname) {
    QString result;
    for (const QChar ch : username.isEmpty() ? nickname : username)
        if ((ch.isLetterOrNumber() && ch.unicode() < 128) || ch == '_' || ch == '-') result += ch.toLower();
    result = result.left(10);
    return result.isEmpty() ? QStringLiteral("testament") : result;
}

// Redacts a protocol line for the copyable connection log. Credentials, service authentication
// and SASL payloads are always removed; ordinary message text is replaced by its length so that a
// shared log never discloses private conversation.
QString IrcClient::redact(const QString &input, bool outgoing) {
    QString line = input;
    if (line.startsWith('@')) line = line.section(' ', 1);
    QString prefix;
    if (line.startsWith(':')) { prefix = line.section(' ', 0, 0) + ' '; line = line.section(' ', 1); }
    const auto verb = line.section(' ', 0, 0).toUpper();
    const auto rest = line.section(' ', 1);
    const auto sender = prefix.mid(1).section('!', 0, 0).trimmed();
    QString result;
    if (verb == "PASS" || verb == "OPER") result = verb + " [redacted]";
    else if (verb == "AUTHENTICATE") {
        const auto argument = rest.trimmed();
        result = "AUTHENTICATE " + (QStringList{"PLAIN","EXTERNAL","+","*"}.contains(argument) ? argument : "[redacted]");
    } else if (verb == "PRIVMSG" || verb == "NOTICE") {
        const auto target = rest.section(' ', 0, 0);
        const int colon = rest.indexOf(" :");
        const auto body = colon < 0 ? rest.section(' ', 1) : rest.mid(colon + 2);
        static const QRegularExpression authWords(
            R"(^\s*(?:IDENTIFY|ID|LOGIN|AUTH|REGISTER|GHOST|RECOVER|REGAIN|RELEASE|SETPASS|SET\s+PASS\w*|CERT|VERIFY)\b)",
            QRegularExpression::CaseInsensitiveOption);
        const auto service = [](const QString &name) {
            return name.endsWith("serv", Qt::CaseInsensitive) || name.contains('@') ||
                   name.compare("Q", Qt::CaseInsensitive) == 0 || name.compare("X", Qt::CaseInsensitive) == 0;
        };
        QString shown;
        if (authWords.match(body).hasMatch() || (outgoing && service(target)))
            shown = "[service authentication redacted]";
        else if (!outgoing && service(sender))
            shown = body.contains("pass", Qt::CaseInsensitive) ? "[service notice redacted]" : body;
        else if (outgoing || prefix.contains('!'))
            shown = QString("[message, %1 bytes]").arg(body.toUtf8().size());
        else shown = body;
        result = verb + ' ' + target + " :" + shown;
    } else result = line;
    return printable(prefix + result).left(logLimit);
}

IrcClient::IrcClient(QObject *parent) : QObject(parent),
    stagger(new QTimer(this)), phaseTimer(new QTimer(this)), keepalive(new QTimer(this)) {
    stagger->setSingleShot(true);
    phaseTimer->setSingleShot(true);
    connect(stagger, &QTimer::timeout, this, &IrcClient::launchAttempt);
    connect(keepalive, &QTimer::timeout, this, &IrcClient::tick);
    connect(phaseTimer, &QTimer::timeout, this, [this] {
        switch (phase) {
        case State::Resolving:
            if (lookupId >= 0) QHostInfo::abortHostLookup(lookupId);
            lookupId = -1;
            lastConnectError = "DNS lookup for " + currentHost + " timed out";
            note(lastConnectError);
            nextServer();
            break;
        case State::Connecting:
            dropAttempts();
            addresses.clear();
            lastConnectError = "no address of " + currentHost + " accepted a connection in time";
            note(lastConnectError);
            nextServer();
            break;
        case State::Securing:
            fail("TLS handshake with " + currentHost + " timed out.", true);
            break;
        case State::Registering:
        case State::Authenticating:
            if (auth != Auth::None && auth != Auth::Success) fail("IRC SASL authentication timed out.", false);
            else fail("IRC registration timed out: the server did not send its welcome message.", true);
            break;
        default: break;
        }
    });
}

IrcClient::~IrcClient() {
    if (lookupId >= 0) QHostInfo::abortHostLookup(lookupId);
    forgetPayload();
}

void IrcClient::note(const QString &text) {
    const auto line = QDateTime::currentDateTimeUtc().toString("HH:mm:ss.zzz") + "Z " + printable(text).left(logLimit);
    log.append(line);
    while (log.size() > 800) log.removeFirst();
    emit diagnostic(line);
}

void IrcClient::wire(const QString &line, bool outgoing) {
    QString verb;
    for (const auto &word : line.split(' ', Qt::SkipEmptyParts))
        if (!word.startsWith('@') && !word.startsWith(':')) { verb = word; break; }
    // Channel listings and message-of-the-day bodies can be tens of thousands of lines.
    if (verb == "322" || verb == "372") return;
    note((outgoing ? "→ " : "← ") + redact(line, outgoing));
}

void IrcClient::setPhase(State next) {
    if (phase == next) return;
    phase = next;
    note("State: " + stateName(next));
    emit stateChanged(next);
}

QString IrcClient::diagnosticReport() const {
    QStringList lines{
        "Testament IRC connection log",
        "Server: " + (currentHost.isEmpty() ? QString("none") : currentHost + ":" + QString::number(currentPort)) +
            (secure ? " (TLS required, certificate verified by the system trust store)" : " (unencrypted)"),
        "State: " + stateName(phase) + (failure.isEmpty() ? QString{} : " • last error: " + failure),
        "Nickname: " + (nick.isEmpty() ? QString("not set") : nick),
        "Redacted: passwords, SASL payloads, service authentication and message text.",
        "Times are UTC. Server notices may include your network address.",
        ""};
    return (lines + log).join('\n') + '\n';
}

bool IrcClient::start(const QString &host, int port, bool tls, const QString &nickname,
                      const QString &username, const QString &realName,
                      const QString &saslAccount, const QString &saslPassword) {
    IrcConnectOptions options;
    options.host = host; options.port = port; options.tls = tls;
    options.nickname = nickname; options.username = username; options.realName = realName;
    if (!saslAccount.isEmpty() || !saslPassword.isEmpty()) {
        options.auth = IrcConnectOptions::Auth::SaslPlain;
        options.account = saslAccount;
        options.password = saslPassword;
    }
    return start(options);
}

QString IrcClient::caseFold(const QString &value) const {
    QString folded;
    folded.reserve(value.size());
    for (const QChar ch : value) {
        const ushort code = ch.unicode();
        if (code >= 'A' && code <= 'Z') folded.append(QChar(code + 32));
        else if (caseMapping != "ascii" && code == '[') folded.append('{');
        else if (caseMapping != "ascii" && code == '\\') folded.append('|');
        else if (caseMapping != "ascii" && code == ']') folded.append('}');
        else if (caseMapping == "rfc1459" && code == '^') folded.append('~');
        else folded.append(ch);
    }
    return folded;
}

bool IrcClient::start(const IrcConnectOptions &options) {
    failure.clear();
    caseMapping = QStringLiteral("rfc1459");
    const auto reject = [this](const QString &why) { failure = why; return false; };
    if (active()) return reject("A connection is already in progress.");
    if (!networkHostValid(options.host) || options.port < 1 || options.port > 65535)
        return reject("Enter a valid server hostname and port.");
    if (const auto problem = validateNickname(options.nickname); !problem.isEmpty()) return reject(problem);
    if (!options.username.isEmpty() && !token(options.username)) return reject("The username contains unsupported characters.");
    const auto realName = options.realName.trimmed().isEmpty() ? options.nickname : options.realName.trimmed();
    if (!clean(realName) || realName.toUtf8().size() > 150) return reject("The real name is too long or contains line breaks.");
    const bool authenticating = options.auth != IrcConnectOptions::Auth::None;
    if (authenticating && (options.password.isEmpty() || !clean(options.password) || !clean(options.account) ||
        (options.auth == IrcConnectOptions::Auth::SaslPlain && options.account.isEmpty()) ||
        options.account.toUtf8().size() + options.password.toUtf8().size() > 600))
        return reject("Enter an account and password of reasonable length.");
    if (options.auth == IrcConnectOptions::Auth::NickServ && !token(options.nickServ))
        return reject("The services nickname is not valid.");
    if (!options.serverPassword.isEmpty() && (!clean(options.serverPassword) || options.serverPassword.toUtf8().size() > 400))
        return reject("The server password is too long or contains line breaks.");
    if ((authenticating || !options.serverPassword.isEmpty()) && !options.tls)
        return reject("Passwords are only sent over verified TLS. Enable TLS for this network.");
    if (options.tls && !QSslSocket::supportsSsl()) {
        failure = "TLS unavailable. No connection was made.";
        emit status(failure, false);
        return false;
    }
    transientFailure = false; userStopped = false;
    secure = options.tls;
    nick = options.nickname;
    user = safeUsername(options.username, options.nickname);
    real = realName;
    pending.clear(); discarding = false;
    capEnded = false; welcomed = false; registered = false;
    offered.clear(); requested.clear(); acknowledged.clear();
    serverError.clear(); lastConnectError.clear(); sslProblems.clear();
    forgetPayload();
    method = options.auth;
    auth = options.auth == IrcConnectOptions::Auth::SaslPlain ? Auth::Cap : Auth::None;
    if (options.auth == IrcConnectOptions::Auth::SaslPlain) {
        payload = QByteArray(1,'\0');
        payload += options.account.toUtf8();
        payload += '\0';
        payload += options.password.toUtf8();
    } else if (options.auth == IrcConnectOptions::Auth::NickServ) {
        servicePayload = "IDENTIFY " + (options.account.isEmpty() ? QByteArray{} : options.account.toUtf8() + ' ') +
                         options.password.toUtf8();
    }
    nickServTarget = options.nickServ;
    serverSecret = options.serverPassword.toUtf8();
    nickCandidates = QStringList{nick};
    for (const auto &alternate : options.alternateNicknames)
        if (validateNickname(alternate).isEmpty() && !nickCandidates.contains(alternate, Qt::CaseInsensitive))
            nickCandidates.append(alternate);
    for (const auto &suffix : {QStringLiteral("_"), QStringLiteral("__")})
        if (nick.size() + suffix.size() <= 30) nickCandidates.append(nick + suffix);
    nickCandidates.append(nick.left(12) + QString::number(QRandomGenerator::global()->bounded(100, 1000)));
    nickAttempt = 0;
    servers = {{options.host, options.port}};
    for (const auto &alternate : options.alternateServers)
        if (networkHostValid(alternate.first) && alternate.second > 0 && alternate.second < 65536 &&
            !servers.contains(alternate) && servers.size() < 8)
            servers.append(alternate);
    serverIndex = -1;
    note(QString("Connection requested: %1:%2 %3, nickname %4, %5 alternate server(s), authentication: %6")
             .arg(options.host).arg(options.port).arg(options.tls ? "TLS" : "plaintext").arg(nick)
             .arg(servers.size() - 1)
             .arg(options.auth == IrcConnectOptions::Auth::SaslPlain ? "SASL PLAIN" :
                  options.auth == IrcConnectOptions::Auth::NickServ ? "NickServ IDENTIFY" : "none") +
         (serverSecret.isEmpty() ? QString{} : ", server password set"));
    setPhase(State::Resolving);
    QTimer::singleShot(0, this, [this] { if (phase == State::Resolving && serverIndex < 0) nextServer(); });
    emit status(options.tls ? "Connecting with verified TLS…" : "Connecting without encryption…", false);
    return true;
}

void IrcClient::nextServer() {
    dropAttempts();
    addresses.clear();
    if (++serverIndex >= servers.size()) {
        fail(lastConnectError.isEmpty() ? QString("Unable to connect.")
                                        : "Unable to connect: " + lastConnectError + ".", true);
        return;
    }
    currentHost = servers.at(serverIndex).first;
    currentPort = servers.at(serverIndex).second;
    if (serverIndex > 0) note("Trying alternate server " + currentHost + ":" + QString::number(currentPort));
    QHostAddress literal;
    if (literal.setAddress(currentHost)) { resolved({literal}, {}); return; }
    setPhase(State::Resolving);
    emit status("Connecting: looking up " + currentHost + "…", false);
    phaseTimer->start(timing.resolveMs);
    lookupId = QHostInfo::lookupHost(currentHost, this, [this](const QHostInfo &info) {
        if (info.lookupId() != lookupId) return;
        resolved(info.addresses(), info.error() == QHostInfo::NoError ? QString{} : info.errorString());
    });
}

void IrcClient::resolved(const QList<QHostAddress> &found, const QString &error) {
    lookupId = -1;
    phaseTimer->stop();
    QList<QHostAddress> six, four;
    for (const auto &address : found) {
        if (address.isNull()) continue;
        (address.protocol() == QAbstractSocket::IPv6Protocol ? six : four).append(address);
    }
    if (six.isEmpty() && four.isEmpty()) {
        lastConnectError = "could not resolve " + currentHost + (error.isEmpty() ? QString{} : " (" + error + ")");
        note(lastConnectError);
        nextServer();
        return;
    }
    // Interleave address families (RFC 8305) so a broken IPv6 or IPv4 path cannot stall the attempt.
    const bool sixFirst = !found.isEmpty() && found.first().protocol() == QAbstractSocket::IPv6Protocol;
    auto &first = sixFirst ? six : four;
    auto &second = sixFirst ? four : six;
    addresses.clear();
    while ((!first.isEmpty() || !second.isEmpty()) && addresses.size() < 12) {
        if (!first.isEmpty()) addresses.append(first.takeFirst());
        if (!second.isEmpty() && addresses.size() < 12) addresses.append(second.takeFirst());
    }
    int v6 = 0;
    for (const auto &address : addresses) v6 += address.protocol() == QAbstractSocket::IPv6Protocol;
    note(QString("Resolved %1: %2 IPv6, %3 IPv4 address(es)").arg(currentHost).arg(v6).arg(addresses.size() - v6));
    setPhase(State::Connecting);
    emit status(QString("Connecting to %1 port %2…").arg(currentHost).arg(currentPort), false);
    phaseTimer->start(timing.connectMs);
    launchAttempt();
}

void IrcClient::launchAttempt() {
    if (addresses.isEmpty() || phase != State::Connecting) return;
    const auto address = addresses.takeFirst();
    QAbstractSocket *attempt = secure ? static_cast<QAbstractSocket *>(new QSslSocket(this)) : new QTcpSocket(this);
    attempt->setProxy(QNetworkProxy::NoProxy);
    attempt->setProperty("ircAddress", describeAddress(address));
    racing.append(attempt);
    connect(attempt, &QAbstractSocket::connected, this, [this, attempt] { attemptConnected(attempt); });
    connect(attempt, &QAbstractSocket::errorOccurred, this, [this, attempt](QAbstractSocket::SocketError) {
        if (attempt == socket) sessionError(attempt);
        else if (racing.contains(attempt)) attemptFailed(attempt, attempt->errorString());
    });
    note("Trying " + describeAddress(address) + " port " + QString::number(currentPort));
    if (secure) {
        auto *ssl = static_cast<QSslSocket *>(attempt);
        ssl->setPeerVerifyMode(QSslSocket::VerifyPeer);
        connect(ssl, &QSslSocket::sslErrors, this, [this, ssl](const QList<QSslError> &errors) {
            if (ssl != socket) return;
            for (const auto &error : errors) sslProblems.append(error.errorString());
        });
        connect(ssl, &QSslSocket::encrypted, this, [this, ssl] { if (ssl == socket) connected(); });
        // Connect to the resolved address while verifying the certificate (and sending SNI) for the hostname.
        ssl->connectToHostEncrypted(address.toString(), quint16(currentPort), currentHost);
    } else attempt->connectToHost(address, quint16(currentPort));
    if (!addresses.isEmpty() && racing.contains(attempt)) stagger->start(timing.attemptStaggerMs);
}

void IrcClient::attemptFailed(QAbstractSocket *attempt, const QString &error) {
    racing.removeAll(attempt);
    disconnect(attempt, nullptr, this, nullptr);
    note("Attempt to " + attempt->property("ircAddress").toString() + " failed: " + error);
    lastConnectError = error;
    attempt->abort();
    attempt->deleteLater();
    if (!racing.isEmpty() || phase != State::Connecting) return;
    if (!addresses.isEmpty()) { stagger->stop(); launchAttempt(); return; }
    phaseTimer->stop();
    nextServer();
}

void IrcClient::dropAttempts() {
    stagger->stop();
    for (auto *attempt : std::as_const(racing)) {
        disconnect(attempt, nullptr, this, nullptr);
        attempt->abort();
        attempt->deleteLater();
    }
    racing.clear();
}

void IrcClient::attemptConnected(QAbstractSocket *attempt) {
    if (!racing.contains(attempt)) return;
    racing.removeAll(attempt);
    dropAttempts();
    addresses.clear();
    socket = attempt;
    socket->setReadBufferSize(32768);
    connect(socket, &QIODevice::readyRead, this, &IrcClient::read);
    connect(socket, &QAbstractSocket::disconnected, this, [this, attempt] { if (attempt == socket) sessionClosed(attempt); });
    note("TCP connected to " + attempt->property("ircAddress").toString() + " port " + QString::number(currentPort));
    if (secure) {
        setPhase(State::Securing);
        emit status("Connecting: verifying the TLS certificate for " + currentHost + "…", false);
        phaseTimer->start(timing.tlsMs);
    } else connected();
}

void IrcClient::connected() {
    if (auto *ssl = qobject_cast<QSslSocket *>(socket)) {
        const auto certificate = ssl->peerCertificate();
        note(QString("TLS established: %1, cipher %2; certificate for %3 issued by %4, valid until %5")
                 .arg(ssl->sessionCipher().protocolString(), ssl->sessionCipher().name(),
                      certificate.subjectInfo(QSslCertificate::CommonName).join(", "),
                      certificate.issuerInfo(QSslCertificate::Organization).join(", ") +
                          (certificate.issuerInfo(QSslCertificate::CommonName).isEmpty() ? QString{} :
                           " / " + certificate.issuerInfo(QSslCertificate::CommonName).join(", ")),
                      certificate.expiryDate().toUTC().toString(Qt::ISODate)));
    }
    setPhase(State::Registering);
    emit status("Connecting: registering as " + nick + " on " + currentHost + "…", false);
    phaseTimer->start(timing.registrationMs);
    lastActivity.start();
    // Registration order: capability discovery first, then PASS, NICK and USER.
    writeLine("CAP LS 302");
    if (!serverSecret.isEmpty()) {
        writeLine("PASS " + QString::fromUtf8(serverSecret));
        serverSecret.fill('\0');
        serverSecret.clear();
    }
    writeLine("NICK "+nick);
    writeLine("USER "+user+" 0 * :"+real);
}

bool IrcClient::writeLine(const QString &line) {
    const auto bytes=line.toUtf8();
    if (!socket || socket->state()!=QAbstractSocket::ConnectedState || !clean(line) ||
        bytes.isEmpty() || bytes.size()>510 || socket->bytesToWrite()>65536) return false;
    wire(line, true);
    if (socket->write(bytes+"\r\n") == bytes.size()+2) return true;
    socket->abort();
    return false;
}

void IrcClient::stop() {
    forgetPayload();
    userStopped = true;
    if (phase == State::Offline) return;
    if (!registered) {
        fail(phase == State::Registering || phase == State::Authenticating || phase == State::Securing ||
             phase == State::Connecting || phase == State::Resolving ? "Connection cancelled." : "Disconnected", false);
        return;
    }
    auto *active=socket;
    note("Disconnect requested");
    writeLine("QUIT :Leaving Testament");
    if (socket != active) return;
    registered = false;
    keepalive->stop();
    if (active->state()==QAbstractSocket::ConnectedState) {
        active->disconnectFromHost();
        QTimer::singleShot(2000,active,[active] { active->abort(); });
    } else fail("Disconnected", false);
}

bool IrcClient::submit(const QString &destination, const QString &input) {
    if (!registered || !clean(input) || input.trimmed().isEmpty()) return false;
    auto target=destination, body=input;
    bool action=false;
    if (input.startsWith('/')) {
        const auto command=input.section(' ',0,0).toLower();
        const auto tail=input.mid(command.size()).trimmed();
        if (command=="/quit") { stop(); return true; }
        if (command=="/list") return tail.isEmpty() && writeLine("LIST");
        if (command=="/me") { action=true; body=tail; }
        else if (command=="/msg") { target=tail.section(' ',0,0); body=tail.mid(target.size()).trimmed(); }
        else if (command=="/join") {
            const auto channel=tail.section(' ',0,0);
            const auto key=tail.section(' ',1).trimmed();
            if (!token(channel) || (!key.isEmpty() && !token(key))) return false;
            if (!channel.startsWith('#') && !channel.startsWith('&')) return false;
            return writeLine(key.isEmpty() ? "JOIN "+channel : "JOIN "+channel+" "+key);
        } else if (command=="/part" || command=="/nick" ||
                 command=="/names" || command=="/whois" || command=="/topic") {
            auto argument=tail;
            if (argument.isEmpty() && (command=="/part" || command=="/topic" || command=="/names"))
                argument=target;
            if (!token(argument)) return false;
            if (command=="/part" && !argument.startsWith('#') && !argument.startsWith('&'))
                return false;
            return writeLine(command.mid(1).toUpper()+" "+argument);
        } else return false;
    }
    if (!token(target) || body.isEmpty() || body.contains(QChar(1))) return false;
    if (!writeLine("PRIVMSG "+target+" :"+(action ? QString(QChar(1))+"ACTION "+body+QChar(1) : body)))
        return false;
    emit message(target,nick,body,action);
    return true;
}

void IrcClient::read() {
    auto *active=socket;
    if (!active) return;
    lastActivity.start();
    pingOutstanding = false;
    const auto bytes=active->read(32768);
    for (const char byte : bytes) {
        if (active!=socket) break;
        if (byte=='\n') {
            if (pending.endsWith('\r')) pending.chop(1);
            if (!pending.isEmpty()) wire(QString::fromUtf8(pending), false);
            const auto packet=parseIrc(pending);
            pending.clear();
            if (!packet.verb.isEmpty()) handle(packet);
        } else {
            pending.append(byte);
            const int limit = pending.startsWith('@') ? maxTags+maxMessage+1 : maxMessage+1;
            if (pending.size()>limit) {
                pending.clear();
                fail("IRC line exceeded the supported limit.", false);
                break;
            }
        }
    }
}

bool IrcClient::tryNextNickname(const QString &reason) {
    const auto rejected = nick;
    if (++nickAttempt >= nickCandidates.size() || nickAttempt > 4) {
        abortRegistration("The nickname “" + rejected + "” is unavailable (" + printable(reason) +
                          "). Choose another nickname.");
        return false;
    }
    nick = nickCandidates.at(nickAttempt);
    note("Nickname " + rejected + " unavailable; trying " + nick);
    emit status("Connecting: nickname " + rejected + " is in use, trying " + nick + "…", false);
    if (!writeLine("NICK " + nick)) { abortRegistration("Unable to send an alternate nickname."); return false; }
    return true;
}

void IrcClient::handle(const IrcPacket &packet) {
    const auto &verb=packet.verb;
    const auto &args=packet.args;
    const auto sender=packet.prefix.section('!',0,0);
    if (verb=="PING" && !args.isEmpty()) {
        writeLine("PONG :"+args.first());
        return;
    }
    if (verb=="PONG") return;
    if (verb=="ERROR") serverError = printable(args.value(0));
    if (verb=="CAP") { negotiate(args); return; }
    if (verb=="005") {
        for (const auto &arg : args) {
            if (!arg.startsWith("CASEMAPPING=")) continue;
            const auto value = arg.mid(12).toLower();
            if (value=="ascii" || value=="rfc1459" || value=="rfc1459-strict") caseMapping = value;
        }
    }
    if (verb=="421" && args.value(1)=="CAP" && !capEnded) {
        if (auth != Auth::None) abortRegistration("Server does not support SASL.");
        else { capEnded=true; completeRegistration(); }
        return;
    }
    if (verb=="AUTHENTICATE") {
        if (auth != Auth::Challenge || args.value(0)!="+") {
            if (auth != Auth::None && auth != Auth::Success) abortRegistration("Unsupported IRC SASL challenge.");
            return;
        }
        const auto *tls = qobject_cast<QSslSocket *>(socket);
        if (!tls || !tls->isEncrypted()) { abortRegistration("IRC SASL requires verified TLS."); return; }
        auto encoded = payload.toBase64();
        forgetPayload();
        auth=Auth::Result;
        bool sent=true;
        for (qsizetype i=0; i<encoded.size() && sent; i+=400)
            sent=writeLine("AUTHENTICATE " + QString::fromLatin1(encoded.mid(i,400)));
        if (sent && encoded.size()%400==0) sent=writeLine("AUTHENTICATE +");
        encoded.fill('\0');
        if (!sent) abortRegistration("Unable to send IRC SASL authentication.");
        return;
    }
    if (verb.size()==3 && verb >= "900" && verb <= "908") {
        if (verb=="903" && auth==Auth::Result) {
            auth=Auth::Success;
            note("SASL authentication succeeded");
            endCapabilities();
        } else if (verb=="902" && auth != Auth::None && auth != Auth::Success)
            abortRegistration("IRC SASL authentication failed: this nickname is locked by services.");
        else if (verb >= "904" && verb <= "907" && auth != Auth::None && auth != Auth::Success)
            abortRegistration(verb=="906" ? "IRC SASL authentication was aborted." : "IRC SASL authentication failed.");
        return;
    }
    if (!registered) {
        if (verb=="433" || verb=="436" || (verb=="437" && !args.value(1).startsWith('#'))) {
            tryNextNickname(args.value(2, "in use"));
            return;
        }
        if (verb=="431" || verb=="432") {
            abortRegistration("The server rejected the nickname “" + nick + "”: " + printable(args.value(2, args.value(1))));
            return;
        }
        if (verb=="464") { abortRegistration("The server password was rejected."); return; }
        if (verb=="465" || verb=="463" || verb=="466") {
            abortRegistration("The server refused this connection: " + printable(args.value(args.size()-1)));
            return;
        }
    }
    if (verb=="001") {
        if (!args.isEmpty()) nick=args.first();
        welcomed=true;
        if (!capEnded && auth != Auth::None && auth != Auth::Success) {
            abortRegistration("The server completed registration before SASL authentication; the connection was closed.");
            return;
        }
        if (!capEnded && requested.isEmpty() && offered.isEmpty()) {
            capEnded = true;   // the server ignored CAP; nothing to end
            note("Server registered without capability negotiation");
        } else if (!capEnded && auth==Auth::None) {
            requested.clear();
            endCapabilities();
        }
        completeRegistration();
    }
    if (verb=="NICK" && caseFold(sender)==caseFold(nick) && !args.isEmpty()) nick=args.first();
    if ((verb=="PRIVMSG" || verb=="NOTICE") && args.size()>=2) {
        const auto room=caseFold(args.first())==caseFold(nick) ? sender : args.first();
        auto body=args.at(1);
        if (registered && verb=="PRIVMSG" && caseFold(args.first())==caseFold(nick) &&
            body.startsWith(QString(QChar(1))+"DCC SEND ") && body.endsWith(QChar(1))) {
            emit dccOffer(sender,body.mid(1,body.size()-2));
            return;
        }
        const bool action=body.startsWith(QString(QChar(1))+"ACTION ") && body.endsWith(QChar(1));
        if (action) body=body.mid(8,body.size()-9);
        else if (body.contains(QChar(1))) return;
        const auto timestamp = acknowledged.contains("server-time")
            ? QDateTime::fromString(packet.tags.value("time"),Qt::ISODate) : QDateTime{};
        if (registered && verb=="NOTICE" && !action && caseFold(args.first())==caseFold(nick))
            emit privateNotice(sender,body);
        emit message(room, sender, body, action, timestamp);
        return;
    }
    emit event(verb,sender,args);
}

void IrcClient::forgetPayload() {
    payload.fill('\0');
    payload.clear();
    serverSecret.fill('\0');
    serverSecret.clear();
    servicePayload.fill('\0');
    servicePayload.clear();
}

void IrcClient::fail(const QString &message, bool transient) {
    if (lookupId >= 0) QHostInfo::abortHostLookup(lookupId);
    lookupId = -1;
    dropAttempts();
    addresses.clear();
    phaseTimer->stop();
    keepalive->stop();
    forgetPayload();
    if (auto *active = socket) {
        socket = nullptr;
        disconnect(active, nullptr, this, nullptr);
        active->abort();
        active->deleteLater();
    }
    registered = false;
    transientFailure = transient && !userStopped;
    failure = message;
    note((transient ? "Ended (retry possible): " : "Ended: ") + message);
    setPhase(State::Offline);
    emit status(message, false);
}

void IrcClient::abortRegistration(const QString &message) {
    fail(message, false);
}

void IrcClient::sessionError(QAbstractSocket *active) {
    const auto reason = active->error();
    if (reason == QAbstractSocket::RemoteHostClosedError) { sessionClosed(active); return; }
    if (reason == QAbstractSocket::SslHandshakeFailedError || reason == QAbstractSocket::SslInternalError ||
        reason == QAbstractSocket::SslInvalidUserDataError) {
        sslProblems.removeDuplicates();
        fail("TLS verification failed for " + currentHost + ": " +
             (sslProblems.isEmpty() ? active->errorString() : sslProblems.join("; ")) +
             ". No IRC data was sent and Testament will not connect without verification.", false);
        return;
    }
    const bool transient = reason == QAbstractSocket::NetworkError || reason == QAbstractSocket::SocketTimeoutError ||
                           reason == QAbstractSocket::ConnectionRefusedError;
    fail(active->errorString(), transient);
}

void IrcClient::sessionClosed(QAbstractSocket *) {
    if (userStopped) { fail("Disconnected", false); return; }
    const bool banned = banReason(serverError);
    QString message;
    if (phase == State::Securing)
        message = "The server closed the connection during the TLS handshake.";
    else if (!registered)
        message = "The server closed the connection during registration" +
                  (serverError.isEmpty() ? QString(".") : ": " + serverError);
    else message = serverError.isEmpty() ? QString("Disconnected") : "Disconnected by the server: " + serverError;
    fail(message, !banned);
}

void IrcClient::completeRegistration() {
    if (!welcomed || !capEnded || registered || (auth != Auth::None && auth != Auth::Success)) return;
    registered=true;
    phaseTimer->stop();
    setPhase(State::Online);
    lastActivity.start();
    pingOutstanding = false;
    keepalive->start(qBound(50, timing.idlePingMs / 4, 10000));
    QString identified;
    if (method == IrcConnectOptions::Auth::NickServ && !servicePayload.isEmpty()) {
        const bool sent = writeLine("PRIVMSG " + nickServTarget + " :" + QString::fromUtf8(servicePayload));
        forgetPayload();
        identified = sent ? " • identification sent to " + nickServTarget : " • identification could not be sent";
    }
    emit status((secure ? (auth==Auth::Success ? QString("Connected • verified TLS and SASL") : QString("Connected • verified TLS"))
                        : QString("Connected • unencrypted IRC")) + identified, true);
}

void IrcClient::tick() {
    if (!registered || !socket) return;
    const auto idle = lastActivity.elapsed();
    if (pingOutstanding && idle >= timing.idlePingMs + timing.pingTimeoutMs) {
        fail("Connection lost: the server stopped responding (ping timeout).", true);
    } else if (!pingOutstanding && idle >= timing.idlePingMs) {
        pingOutstanding = writeLine("PING :testament");
    }
}

void IrcClient::endCapabilities() {
    if (capEnded) return;
    capEnded=true;
    if (!writeLine("CAP END")) { abortRegistration("Unable to finish IRC capability negotiation."); return; }
    if (phase == State::Authenticating) setPhase(State::Registering);
    completeRegistration();
}

void IrcClient::negotiate(const QStringList &args) {
    const auto operation=args.value(1);
    if (capEnded) {
        if (operation=="DEL")
            for (const auto &name : args.value(2).split(' ',Qt::SkipEmptyParts)) acknowledged.remove(name);
        return;
    }
    if (operation=="LS" && requested.isEmpty() && acknowledged.isEmpty()) {
        const bool continued=args.value(2)=="*";
        for (const auto &value : args.value(continued ? 3 : 2).split(' ',Qt::SkipEmptyParts)) {
            const auto name=value.section('=',0,0);
            if (name=="message-tags" || name=="server-time" || name=="multi-prefix" || name=="sasl")
                offered.insert(name,value.section('=',1));
        }
        if (offered.isEmpty()) offered.insert(QStringLiteral("*"), {});   // CAP is supported, even if nothing is useful
        if (continued) return;
        QStringList support;
        for (const QString &name : {QString("message-tags"),QString("server-time"),QString("multi-prefix")})
            if (offered.contains(name)) support.append(name);
        if (auth==Auth::Cap) {
            const auto methods=offered.value("sasl");
            if (!offered.contains("sasl") || (!methods.isEmpty() && !methods.split(',').contains("PLAIN"))) {
                abortRegistration("IRC server does not offer SASL PLAIN."); return;
            }
            support.append("sasl");
        }
        if (support.isEmpty()) { endCapabilities(); return; }
        requested=QSet<QString>(support.begin(),support.end());
        if (!writeLine("CAP REQ :" + support.join(' '))) abortRegistration("Unable to request IRC capabilities.");
        return;
    }
    if (operation=="NAK" && !requested.isEmpty()) {
        if (auth!=Auth::None) abortRegistration("IRC server declined SASL capabilities.");
        else { requested.clear(); endCapabilities(); }
        return;
    }
    if (operation!="ACK" || requested.isEmpty()) return;
    for (const auto &name : args.value(2).split(' ',Qt::SkipEmptyParts))
        if (requested.remove(name)) acknowledged.insert(name);
    if (!requested.isEmpty()) return;
    if (auth==Auth::Cap) {
        auth=Auth::Challenge;
        setPhase(State::Authenticating);
        emit status("Authenticating with IRC SASL…",false);
        if (!writeLine("AUTHENTICATE PLAIN")) abortRegistration("Unable to start IRC SASL authentication.");
    } else endCapabilities();
}
